#include "runtime.hpp"
#include "lua_vm.hpp"
#include "sim/world.hpp"
#include "sim/weapon.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace curved::bots {
namespace {
Json point(h3::Vec p) { return Json::array({p.t, p.x, p.y, p.z}); }
std::uint64_t unsigned_number(const Json &j, std::string_view name, std::uint64_t maximum) {
    if (!(j.is_number_unsigned() || j.is_number_integer()) || j.get<std::int64_t>() < 0 || j.get<std::uint64_t>() > maximum)
        throw std::runtime_error(std::string(name) + ": bounded integer required");
    return j.get<std::uint64_t>();
}
bool flag(const Json &j, const char *name) {
    if (!j.contains(name)) return false;
    if (!j.at(name).is_boolean()) throw std::runtime_error(std::string(name) + ": boolean required");
    return j.at(name).get<bool>();
}
h3::Vec read_point(const Json &j, const h3::Space &space) {
    if (!j.is_array() || j.size() != 4) throw std::runtime_error("Native point must have four components");
    double values[4];
    for (unsigned i = 0; i < 4; ++i) {
        if (!j[i].is_number() || !std::isfinite(values[i] = j[i].get<double>())) throw std::runtime_error("Invalid native point component");
    }
    const h3::Vec result{values[0], values[1], values[2], values[3]};
    if (!space.valid(result)) throw std::runtime_error("Invalid native point");
    return result;
}
Handle read_target(const Json &j, const Json &snapshot, const World &world) {
    if (j.is_null()) return {};
    const auto id = unsigned_number(j, "target", static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()));
    if (!id) return {};
    bool admitted = snapshot.at("self").at("ref") == id;
    for (const auto &contact : snapshot.at("contacts")) admitted |= contact.at("ref") == id;
    if (!admitted) throw std::runtime_error("Target is outside the copied observation set");
    return world.resolve(id); // A dead lifetime remains absent; never substitute another body.
}
ActorControls decode(const Json &j, const Json &snapshot, const World &world, const h3::Space &space) {
    fields(j, {"movement", "destination", "focus", "look", "primary", "release", "secondary", "secondary_target",
               "guard", "sprint", "jump", "mount", "dismount", "abilities", "use"}, "command");
    ActorControls result;
    if (j.contains("movement")) {
        const auto mode = j.at("movement").get<std::string>();
        if (mode == "route") result.movement = ActorControls::Movement::Route;
        else if (mode == "local") result.movement = ActorControls::Movement::Local;
        else if (mode != "stop") throw std::runtime_error("Unknown movement primitive");
    }
    if (j.contains("destination")) result.destination = read_point(j.at("destination"), space);
    if (result.movement != ActorControls::Movement::Stop && !result.destination) throw std::runtime_error("Movement needs a destination");
    if (result.destination && space.dist(read_point(snapshot.at("self").at("position"), space), *result.destination) > 240)
        throw std::runtime_error("Destination exceeds command distance limit");
    if (j.contains("focus")) result.focus = read_target(j.at("focus"), snapshot, world);
    if (j.contains("look")) {
        const auto &look = j.at("look"); fields(look, {"yaw", "pitch"}, "look");
        result.yaw = look.at("yaw").get<double>(); result.pitch = look.at("pitch").get<double>();
        if (!std::isfinite(result.yaw) || !std::isfinite(result.pitch) || std::abs(result.pitch) > std::numbers::pi / 2)
            throw std::runtime_error("Invalid physical look angles");
        result.yaw = std::remainder(result.yaw, 2 * std::numbers::pi); result.facing = true;
    }
    result.primary = flag(j, "primary"); result.release = flag(j, "release");
    result.secondary = flag(j, "secondary"); result.guard = flag(j, "guard"); result.sprint = flag(j, "sprint");
    result.jump = flag(j, "jump"); result.mount = flag(j, "mount"); result.dismount = flag(j, "dismount");
    if (j.contains("secondary_target")) result.secondary_target = read_target(j.at("secondary_target"), snapshot, world);
    if (j.contains("abilities")) {
        const auto &abilities = j.at("abilities");
        if ((!abilities.is_array() && !abilities.empty()) || abilities.size() > extra_ability_slots) throw std::runtime_error("Invalid ability requests");
        for (const auto &ability : abilities) {
            fields(ability, {"slot", "target"}, "ability request");
            const auto slot = unsigned_number(ability.at("slot"), "ability slot", extra_ability_slots);
            if (!slot || (result.abilities & (1U << (slot - 1)))) throw std::runtime_error("Duplicate/invalid ability slot");
            result.abilities |= 1U << (slot - 1);
            if (ability.contains("target")) result.ability_targets[slot - 1] = read_target(ability.at("target"), snapshot, world);
        }
    }
    if (result.mount && result.dismount) throw std::runtime_error("Conflicting ride requests");
    if (j.contains("use")) {
        if (!j.at("use").is_string()) throw std::runtime_error("Object token must be an exact string");
        const auto token = j.at("use").get<std::string>();
        const auto converted = std::from_chars(token.data(), token.data()+token.size(), result.interact);
        if (converted.ec != std::errc{} || converted.ptr != token.data()+token.size() || !result.interact)
            throw std::runtime_error("Invalid object token");
        bool admitted = false;
        for (const auto &object : snapshot.at("objects"))
            admitted |= object.at("id") == token && object.value("state_known", false) && object.value("interactable", false);
        if (!admitted) throw std::runtime_error("Interaction is outside the observed usable object set");
    }
    return result;
}
void clear_edges(ActorControls &c) {
    c.release = c.secondary = c.jump = c.mount = c.dismount = false;
    c.abilities = 0;
    c.interact = 0;
}
Json physical_actor(const Actor &a, const Catalog &catalog, const World &world) {
    const auto &unit = catalog.units.at(a.base);
    const auto &attack = catalog.attacks.at(unit.attack);
    Json capabilities = Json::object();
    const std::pair<const char *, Capability> bits[] = {{"move", Capability::Move}, {"melee", Capability::Melee},
        {"projectile", Capability::Projectile}, {"heal", Capability::Heal}, {"siege", Capability::Siege},
        {"jump", Capability::Jump}, {"shield", Capability::Shield}, {"rune", Capability::Rune},
        {"aegis", Capability::Aegis}, {"sneak", Capability::Sneak}, {"judgment", Capability::Judgment}};
    for (const auto &[name, bit] : bits) capabilities[name] = unit.has(bit);
    const char *modes[] = {"melee", "projectile", "heal", "none"};
    const char *styles[] = {"blade", "bow", "siege", "staff", "focus"};
    const char *phases[] = {"idle", "blade", "draw", "load", "charge", "recover"};
    const auto phase = static_cast<unsigned>(a.weapon.phase);
    return {{"ref", a.handle.ref}, {"unit", a.base}, {"faction", a.faction}, {"squad", a.squad}, {"position", point(a.position)},
        {"health", a.values.health()}, {"max_health", a.values.effective(Value::MaxHealth)},
        {"base_speed", a.values.effective(Value::MoveSpeed)}, {"effective_speed", a.movement_speed()},
        {"mana", a.values.mana()}, {"max_mana", a.values.effective(Value::MaxMana)},
        {"stamina", a.values.stamina()}, {"max_stamina", a.values.effective(Value::MaxStamina)},
        {"capabilities", capabilities}, {"yaw", a.yaw}, {"pitch", a.facing_pitch}, {"radius", unit.radius},
        {"disabled", a.action_disabled(world.time())}, {"airborne", a.airborne}, {"sneaking", a.sneaking},
        {"in_combat", a.combat_state.active(world.stats().ticks)}, {"indoors", world.indoors(a.position)},
        {"current_speed", a.values.velocity}, {"route_failed", a.path_failed},
        {"mounted", a.mount.riding()}, {"mount_casting", a.mount.casting()}, {"mount_available", !unit.mount.empty()},
        {"swimming", a.water.swimming()}, {"guard", a.guard_raise}, {"ward_health", a.ward_health},
        {"cooldown", a.cooldown}, {"secondary_cooldown", std::max(0., a.secondary_ready_at - world.time())},
        {"weapon", {{"phase", phase < std::size(phases) ? phases[phase] : "unknown"},
            {"elapsed", a.weapon.elapsed}, {"style", styles[static_cast<unsigned>(weapon_style(unit, attack))]},
            {"draw_seconds", weapon_style(unit, attack) == WeaponStyle::Bow ? bow_draw_time :
                weapon_style(unit, attack) == WeaponStyle::Siege ? siege_load_time : magic_charge_time},
            {"minimum_charge", attack.minimum_charge}, {"projectile_speed", attack.flight_speed}}},
        {"attack", {{"id", attack.id}, {"mode", modes[static_cast<unsigned>(attack.mode)]},
            {"range", attack.reach(a.values)}, {"minimum_range", attack.minimum_range}, {"cost", attack.mana_cost}}}};
}
}
struct Runtime::Pilot {
    Handle handle;
    const Policy *policy = nullptr;
    std::unique_ptr<PolicyVm> vm;
    Diagnostics diagnostics;
    ActorControls held;
    std::uint64_t next_tick = 0, expires = 0;
};
Runtime::Runtime(const Catalog &c, const Terrain &t, std::shared_ptr<const Package> p, ExtraObservations extra)
    : catalog_(c), terrain_(t), package_(std::move(p)), extra_(std::move(extra)) {
    if (!package_) throw std::invalid_argument("Policy package required");
}
Runtime::~Runtime() = default;
bool Runtime::owns(const World &world, Handle handle) const noexcept {
    const auto *a = world.inspect(handle);
    return a && a->controller == Controller::SquadAI && a->role != ActorRole::Animal && !world.adaptive_combat(a->faction);
}
Json Runtime::observe(const World &world, Handle handle) const {
    const auto *actor = world.inspect(handle);
    if (!actor) throw std::runtime_error("Cannot observe a retired pilot");
    const auto &space = terrain_.space();
    Json result{{"tick", world.stats().ticks}, {"seconds", world.time()}, {"step_seconds", limits::step},
        {"self", physical_actor(*actor, catalog_, world)}, {"home", point(world.deployment_position(actor->faction))},
        {"contacts", Json::array()}, {"projectiles", Json::array()}, {"objectives", Json::array()},
        {"objects", Json::array()}, {"reports", Json::array()}};
    const auto &attack = catalog_.attacks.at(catalog_.units.at(actor->base).attack);
    result["self"]["weapon"]["gravity"] = weapon_style(catalog_.units.at(actor->base), attack) == WeaponStyle::Bow ? ballistic_gravity(attack) : 0.;
    std::vector<std::pair<double, Handle>> nearby;
    for (const auto h : world.actors()) {
        const auto *other = world.inspect(h);
        if (!other || h == handle) continue;
        const double distance = space.dist(actor->position, other->position);
        if (distance > 60 || !world.sees_actor(*actor, *other)) continue;
        nearby.emplace_back(distance, h);
    }
    std::sort(nearby.begin(), nearby.end(), [](const auto &a, const auto &b) {
        return a.first != b.first ? a.first < b.first : a.second.ref < b.second.ref;
    });
    for (std::size_t i = 0; i < std::min<std::size_t>(96, nearby.size()); ++i) {
        const auto *other = world.inspect(nearby[i].second);
        auto contact = physical_actor(*other, catalog_, world);
        const auto relation = world.relation(actor->faction, other->faction);
        contact["relation"] = relation; contact["distance"] = nearby[i].first;
        const auto frame = space.frame(actor->position);
        const auto delta = space.log(actor->position, other->position);
        contact["delta"] = Json::array({space.dot(delta, frame.east), space.dot(delta, frame.up), space.dot(delta, frame.north)});
        const auto motion = space.transport(other->position, actor->position, other->velocity_tangent);
        contact["velocity"] = Json::array({space.dot(motion, frame.east), space.dot(motion, frame.up), space.dot(motion, frame.north)});
        result["contacts"].push_back(std::move(contact));
    }
    for (const auto &projectile : world.projectiles()) {
        if (result["projectiles"].size() >= 24) break;
        if (space.dist(actor->position, projectile.position) > 24 ||
            !world.visible_at(space.offset(actor->position, 0, 1.4, 0), projectile.position)) continue;
        result["projectiles"].push_back({{"position", point(projectile.position)}, {"previous", point(projectile.previous)},
            {"hostile", world.relation(actor->faction, projectile.faction) == -1}, {"radius", projectile.radius}});
    }
    auto &abilities = result["self"]["abilities"] = Json::array();
    auto &fields = result["self"]["fields"] = Json::array();
    for (const auto &field : world.runes()) if (field.caster == handle.ref)
        fields.push_back({{"id",std::to_string(field.instance)},{"position",point(field.site.position)},
            {"armed",world.time() >= field.arms_at},{"seconds_to_arm",std::max(0.,field.arms_at-world.time())},
            {"remaining",std::max(0.,field.expires_at-world.time())},{"damage",field.damage}});
    const auto &unit = catalog_.units.at(actor->base);
    for (unsigned slot = 0; slot < extra_ability_slots; ++slot) {
        const auto found = catalog_.abilities.find(unit.extra_abilities[slot]);
        if (found == catalog_.abilities.end()) continue;
        const auto &a = found->second;
        const auto *program = combat_ability(catalog_, a.id);
        const char *rules[] = {"support", "windup", "ranged", "retreat", "conceal", "close", "wounded", "area", "rune", "stamina"};
        const auto pool = program && program->resource ? program->resource : actor->values.ability_pool();
        const double resource = pool ? actor->values.effective(pool_values[static_cast<unsigned>(*pool)].current) : 0.;
        Json value{{"slot", slot + 1}, {"id", a.id}, {"cost", a.cost}, {"resource", resource}, {"range", a.range},
            {"available",world.controller_ability_available(handle,slot)},
            {"radius", a.radius}, {"amount", a.amount}, {"cooldown", std::max(0., actor->ability_ready_at[slot] - world.time())},
            {"target_relation", program ? static_cast<int>(program->target.relation) : 0},
            {"self_allowed", program && program->target.self}, {"injured", program && program->target.injured},
            {"bot_rule", program ? rules[static_cast<unsigned>(program->bot)] : "support"}};
        abilities.push_back(std::move(value));
    }
    for (const auto &post : world.outposts())
        result["objectives"].push_back({{"id", post.name}, {"position", point(post.rally)}, {"owner", post.owner},
            {"active", true}, {"contested", post.under_attack}, {"radius", post.radius}});
    const char *kinds[] = {"site","flag","stand","pickup","gate","commander","vehicle","seat","portal","supply","carrier","cart","exit"};
    for (const auto &sighting : world.controller_objects(handle)) {
        const auto &object = sighting.object;
        Json entry{{"id", std::to_string(object.id)}, {"kind", kinds[static_cast<unsigned>(object.kind)]},
            {"position", point(object.point)}, {"visible", sighting.visible}, {"state_known", sighting.state_known}};
        if (sighting.state_known) {
            entry["owner"] = object.team; entry["available"] = object.available; entry["occupied"] = object.occupied;
            entry["contested"] = object.contested; entry["carried"] = object.carried; entry["dropped"] = object.dropped;
            entry["breached"] = object.breached; entry["interactable"] = object.interactable;
            entry["health"] = object.health; entry["progress"] = object.progress; entry["seconds"] = object.seconds;
            entry["use_radius"] = object.use_radius; entry["move_speed"] = object.move_speed; entry["weapon_range"] = object.weapon_range;
            entry["mobile"] = object.mobile; entry["has_launcher"] = object.has_launcher;
        }
        if (object.approach && space.valid(*object.approach)) entry["approach"] = point(*object.approach);
        result["objects"].push_back(std::move(entry));
    }
    const char *chat_kinds[] = {"incoming","threat","clear","support","cover","rotate","move","follow","patch","retract"};
    const char *chat_roles[] = {"any","healer","rogue","archer","soldier","tank","siege","caster"};
    for (const auto &signal : world.chat_signals(actor->faction)) {
        if (result["reports"].size() >= 32) break;
        if (signal.expires <= world.stats().ticks) continue;
        std::optional<h3::Vec> location;
        for (const auto &site : world.chat_sites()) if (site.id == signal.site) location = site.point;
        if (!location) {
            const auto *target = world.inspect(signal.actor);
            if (target && world.sees_actor(*actor, *target)) location = target->position;
        }
        if (!location) continue;
        result["reports"].push_back({{"id",signal.id},{"revision",signal.revision},{"tick",signal.tick},{"expires",signal.expires},
            {"kind",chat_kinds[static_cast<unsigned>(signal.kind)]},{"role",chat_roles[static_cast<unsigned>(signal.role)]},
            {"position",point(*location)},{"human",signal.human}});
    }
    if (extra_) {
        const auto extra = extra_(world, handle);
        if (!extra.is_object() || extra.dump().size() > 32 * 1024) throw std::runtime_error("Extra observations exceed contract");
        result["mode"] = extra;
    } else result["mode"] = Json::object();
    return result;
}
ActorControls Runtime::sample(const World &world, Handle handle) {
    if (!owns(world, handle)) return {};
    const auto tick = world.stats().ticks;
    if (budget_tick_ != tick || planning_turn_.empty()) {
        budget_tick_ = tick; plans_this_tick_ = 0; planning_turn_.clear();
        std::vector<std::pair<std::uint64_t, RefId>> due;
        for (const auto candidate : world.actors()) {
            if (!owns(world, candidate)) continue;
            const auto *body = world.inspect(candidate);
            if (!world.ai || !body->ai) continue;
            if (!package_->select(body->base, catalog_.scenario.factions.at(static_cast<std::size_t>(body->faction)))) continue;
            const auto found = pilots_.find(candidate.ref);
            if (found == pilots_.end() || found->second->next_tick <= tick)
                due.emplace_back(found == pilots_.end() ? 0 : found->second->diagnostics.last_tick, candidate.ref);
        }
        std::sort(due.begin(), due.end());
        for (std::size_t i = 0; i < std::min<std::size_t>(16, due.size()); ++i) planning_turn_.insert(due[i].second);
    }
    auto &slot = pilots_[handle.ref];
    if (!slot || slot->handle != handle) { slot = std::make_unique<Pilot>(); slot->handle = handle; }
    auto &pilot = *slot;
    const auto *actor = world.inspect(handle);
    const auto &faction = catalog_.scenario.factions.at(static_cast<std::size_t>(actor->faction));
    const auto *policy = package_->select(actor->base, faction);
    if (pilot.policy != policy) {
        pilot.policy = policy; pilot.vm.reset(); pilot.held = {}; pilot.next_tick = 0; pilot.diagnostics.memory = Json::object();
    }
    if (!policy) { pilot.diagnostics.reason = "No policy selected"; return {}; }
    auto &d = pilot.diagnostics;
    d.policy = policy->id; d.label = policy->label; d.source_fingerprint = std::string(policy->entry.source_fingerprint());
    if (tick < pilot.next_tick) {
        auto command = tick <= pilot.expires ? pilot.held : ActorControls{}; clear_edges(command); return command;
    }
    if (plans_this_tick_ >= 16 || !planning_turn_.contains(handle.ref)) {
        ++d.deferred;
        auto command = tick <= pilot.expires ? pilot.held : ActorControls{}; clear_edges(command); return command;
    }
    ++plans_this_tick_; ++d.plans; d.last_tick = tick;
    try {
        auto snapshot = observe(world, handle); snapshot["parameters"] = policy->parameters;
        if (!pilot.vm) pilot.vm = std::make_unique<PolicyVm>(*package_, *policy);
        const auto reply = pilot.vm->invoke(snapshot, d.memory, terrain_.space());
        fields(reply, {"command", "memory", "next_ticks", "reason"}, "policy reply");
        if (!reply.contains("command")) throw std::runtime_error("Policy reply needs a command");
        auto command = decode(reply.at("command"), snapshot, world, terrain_.space());
        auto memory = reply.value("memory", Json::object());
        if (!memory.is_object() || memory.dump().size() > 8192 || memory.size() > 64) throw std::runtime_error("Pilot memory exceeds contract");
        const auto cadence = reply.contains("next_ticks") ? unsigned_number(reply.at("next_ticks"), "next_ticks", 90) : 1;
        if (!cadence) throw std::runtime_error("next_ticks must be positive");
        const auto reason = reply.value("reason", std::string{});
        if (reason.size() > 240 || reason.find('\0') != std::string::npos) throw std::runtime_error("Reason exceeds contract");
        // Memory and commands publish together only after the whole result validates.
        d.memory = std::move(memory); d.reason = reason; d.error.clear();
        pilot.held = command; pilot.next_tick = tick + cadence; pilot.expires = tick + std::max<std::uint64_t>(32, cadence + 3);
        return command;
    } catch (const std::exception &e) {
        ++d.failures; d.error = std::string(e.what()).substr(0, 2048); d.reason = "Policy failed; idle";
        pilot.vm.reset(); pilot.held = {}; pilot.expires = 0; pilot.next_tick = tick + 15;
        return {};
    }
}
const Diagnostics *Runtime::diagnostics(Handle handle) const {
    const auto found = pilots_.find(handle.ref);
    return found != pilots_.end() && found->second->handle == handle ? &found->second->diagnostics : nullptr;
}
void Runtime::prune(const World &world) { std::erase_if(pilots_, [&](const auto &p) { return !world.inspect(p.second->handle); }); }
std::size_t Runtime::live_pilots() const { return pilots_.size(); }
} // namespace curved::bots
