#include "runtime.hpp"
#include "contact_values.hpp"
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
#include <utility>

namespace curved::bots {
namespace {
constexpr double contact_reach = 60;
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
Handle read_target(const Json &j, const ContactValues &snapshot, const World &world) {
    if (j.is_null()) return {};
    const auto id = unsigned_number(j, "target", static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()));
    if (!id) return {};
    if (std::find(snapshot.admitted.begin(),snapshot.admitted.end(),id)==snapshot.admitted.end())
        throw std::runtime_error("Target is outside the copied observation set");
    return world.resolve(id); // A dead lifetime remains absent; never substitute another body.
}
ActorControls decode(const Json &j, const ContactValues &snapshot, const World &world, const h3::Space &space) {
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
    const double distance_limit = result.movement == ActorControls::Movement::Route ? 8192. : 240.;
    const auto &[t,x,y,z]=snapshot.origin;
    const h3::Vec origin{t,x,y,z};
    if (result.destination && (!space.valid(origin) || space.dist(origin, *result.destination) > distance_limit))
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
        if (std::find(snapshot.usable.begin(),snapshot.usable.end(),token)==snapshot.usable.end())
            throw std::runtime_error("Interaction is outside the observed usable object set");
    }
    return result;
}
void clear_edges(ActorControls &c) {
    c.release = c.secondary = c.jump = c.mount = c.dismount = false;
    c.abilities = 0;
    c.interact = 0;
}
struct JsonObject {
    Json &data;
    template<class T> void operator()(const char *key, const T &value) {
        auto &o=data.get_ref<Json::object_t &>();
        o.emplace_hint(o.end(),key,value);
    }
    JsonObject group(const char *key) { return {data[key]=Json::object()}; }
    JsonObject list(const char *key) { return {data[key]=Json::array()}; }
    JsonObject row() { return {data.emplace_back(Json::object())}; }
    void text(const char *key,std::string value) { data[key]=std::move(value); }
};
ContactValues::Point native_point(h3::Vec p) {return {p.t,p.x,p.y,p.z};}
template<class Writer>
void section(Json &snapshot,ContactValues *compact,const char *name,bool array,const Writer &write) {
    if(compact)compact->copy(name,array,write);
    else write(JsonObject{snapshot.at(name)});
}
template<class Object>
void personal_abilities(Object list,const Actor &actor,const Catalog &catalog,const World &world,const UnitDef &unit) {
    for (unsigned slot=0;slot<extra_ability_slots;++slot) {
        const auto found=catalog.abilities.find(unit.extra_abilities[slot]);
        if(found==catalog.abilities.end())continue;
        const auto &a=found->second;
        const auto *program=combat_ability(catalog,a.id);
        const char *rules[]={"support","windup","ranged","retreat","conceal","close","wounded","area","rune","stamina"};
        const auto pool=program && program->resource?program->resource:actor.values.ability_pool();
        const double resource=pool?actor.values.effective(pool_values[static_cast<unsigned>(*pool)].current):0.;
        auto row=list.row();
        row("amount",a.amount);
        row("available",world.controller_ability_available(actor.handle,slot));
        row("bot_rule",program?rules[static_cast<unsigned>(program->bot)]:"support");
        row("cooldown",std::max(0.,actor.ability_ready_at[slot]-world.time()));
        row("cost",a.cost);
        row("duration",a.duration);
        row("id",a.id);
        row("injured",program && program->target.injured);
        row("minimum_range",program?program->bot_min:0.);
        row("radius",a.radius);
        row("range",a.range);
        row("requires_sneak",program && std::find(program->gates.begin(),program->gates.end(),CombatGate::Sneaking)!=program->gates.end());
        row("resource",resource);
        row("self_allowed",program && program->target.self);
        row("slot",slot+1);
        row("target_relation",program?static_cast<int>(program->target.relation):0);
        row("unaware_target",program && program->target.unaware);
    }
}
template<class Object>
void personal_fields(Object list,const Actor &actor,const World &world) {
    for(const auto &field:world.runes())if(field.caster==actor.handle.ref) {
        auto row=list.row();
        row("armed",world.time()>=field.arms_at);
        row("damage",field.damage);
        row.text("id",std::to_string(field.instance));
        row("position",native_point(field.site.position));
        row("remaining",std::max(0.,field.expires_at-world.time()));
        row("seconds_to_arm",std::max(0.,field.arms_at-world.time()));
    }
}
struct RelativeContact {
    int relation;
    double distance;
    ContactValues::Triple delta, velocity;
};
// Keep the public JSON observation and the fast Lua path on one schema.
// Emit object keys in the same lexicographic order as the JSON wire format.
template<class Object>
void physical_actor(Object put, const Actor &a, const Catalog &catalog, const World &world,
                    const RelativeContact *relative=nullptr) {
    const auto definition = catalog.units.find(a.base);
    if (definition == catalog.units.end()) throw std::out_of_range("Unknown observed unit");
    const auto &unit = definition->second;
    const auto &attack = catalog.attacks.at(unit.attack);
    const std::pair<const char *, Capability> bits[] = {{"aegis", Capability::Aegis}, {"heal", Capability::Heal},
        {"judgment", Capability::Judgment}, {"jump", Capability::Jump}, {"melee", Capability::Melee},
        {"move", Capability::Move}, {"projectile", Capability::Projectile}, {"rune", Capability::Rune},
        {"shield", Capability::Shield}, {"siege", Capability::Siege}, {"sneak", Capability::Sneak}};
    const char *modes[] = {"melee", "projectile", "heal", "none"};
    const char *styles[] = {"blade", "bow", "siege", "staff", "focus"};
    const char *phases[] = {"idle", "blade", "draw", "load", "charge", "recover"};
    const auto phase = static_cast<unsigned>(a.weapon.phase);
    const auto style = weapon_style(unit, attack);
    if(!relative)personal_abilities(put.list("abilities"),a,catalog,world,unit);
    put("airborne", a.airborne);
    auto weapon_attack = put.group("attack");
    weapon_attack("cost", attack.mana_cost);
    weapon_attack("id", attack.id);
    weapon_attack("minimum_range", attack.minimum_range);
    weapon_attack("mode", modes[static_cast<unsigned>(attack.mode)]);
    weapon_attack("range", attack.reach(a.values));
    put("base_speed", a.values.effective(Value::MoveSpeed));
    auto capabilities = put.group("capabilities");
    for (const auto &[name, bit] : bits) capabilities(name, unit.has(bit));
    put("carrying", a.combat_objective.duty == CombatDuty::Carry);
    put("cooldown", a.cooldown);
    put("current_speed", a.values.velocity);
    put("damage_breaks_control", a.sap_until > world.time());
    if (relative) put("delta", relative->delta);
    put("disabled", a.action_disabled(world.time()));
    if (relative) put("distance", relative->distance);
    put("effective_speed", a.movement_speed());
    put("faction", a.faction);
    if(!relative)personal_fields(put.list("fields"),a,world);
    put("guard", a.guard_raise);
    put("health", a.values.health());
    put("in_combat", a.combat_state.active(world.stats().ticks));
    put("indoors", world.indoors(a.position));
    put("mana", a.values.mana());
    put("max_health", a.values.effective(Value::MaxHealth));
    put("max_mana", a.values.effective(Value::MaxMana));
    put("max_stamina", a.values.effective(Value::MaxStamina));
    put("mechanical", unit.mechanical);
    put("mount_available", !unit.mount.empty());
    put("mount_casting", a.mount.casting());
    put("mounted", a.mount.riding());
    put("pitch", a.facing_pitch);
    put("position", ContactValues::Point{a.position.t,a.position.x,a.position.y,a.position.z});
    put("radius", unit.radius);
    put("ref", a.handle.ref);
    if (relative) put("relation", relative->relation);
    put("role", a.role == ActorRole::Field ? "field" : a.role == ActorRole::Npc ? "npc" : "animal");
    put("route_failed", a.path_failed);
    put("secondary_cooldown", std::max(0., a.secondary_ready_at - world.time()));
    put("serial", a.handle.ref & 0xffffffffULL);
    put("sneak_ready_in", std::max(0., a.sneak_ready_at - world.time()));
    put("sneaking", a.sneaking);
    put("squad", a.squad);
    put("stamina", a.values.stamina());
    put("stealth_cover", a.sneak_cover_until > world.stats().ticks ?
        (a.sneak_cover_until - world.stats().ticks) * limits::step : 0.);
    put("swimming", a.water.swimming());
    put("unit", definition->first);
    put("vanish_ready", a.sneak_vanish_ready);
    if (relative) put("velocity", relative->velocity);
    put("ward_health", a.ward_health);
    auto weapon = put.group("weapon");
    weapon("draw_seconds", style == WeaponStyle::Bow ? bow_draw_time : style == WeaponStyle::Siege ? siege_load_time : magic_charge_time);
    weapon("elapsed", a.weapon.elapsed);
    if(!relative)weapon("gravity",style==WeaponStyle::Bow?ballistic_gravity(attack):0.);
    weapon("minimum_charge", attack.minimum_charge);
    weapon("phase", phase < std::size(phases) ? phases[phase] : "unknown");
    weapon("projectile_speed", attack.flight_speed);
    weapon("style", styles[static_cast<unsigned>(style)]);
    put("yaw", a.yaw);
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
    return a && a->controller == Controller::SquadAI && a->role != ActorRole::Animal && !world.learned_controls(handle);
}
Json Runtime::observe(const World &world, Handle handle) const {
    return observe(world, handle, nullptr);
}
Json Runtime::observe(const World &world, Handle handle, ContactValues *compact) const {
    const auto *actor = world.inspect(handle);
    if (!actor) throw std::runtime_error("Cannot observe a retired pilot");
    const auto &space = terrain_.space();
    auto result=Json::object();
    result["tick"]=world.stats().ticks;
    result["seconds"]=world.time();
    result["step_seconds"]=limits::step;
    result["combat_enabled"]=world.combat;
    result["home"]=native_point(world.deployment_position(actor->faction));
    for (auto key:{"contacts","projectiles","objectives","objects","reports","deployments","evidence"})
        result[key]=Json::array();
    result["match"]=Json::object();
    const auto actors=world.actors();
    constexpr std::size_t max_contacts = 96;
    if(compact) compact->items.reserve(224+78*std::min(max_contacts,actors.size()));
    result["self"]=Json::object();
    section(result,compact,"self",false,[&](auto row) {
        ScopedNativeTiming timing(world.stats().cpu.bot_self);
        physical_actor(row,*actor,catalog_,world);
    });
    if(compact) {
        // The native admission check never trusts Lua's mutable copy.
        compact->admitted.reserve(1+std::min(max_contacts,actors.size()));
        compact->admitted.push_back(actor->handle.ref);
        compact->origin=native_point(actor->position);
    }
    section(result,compact,"evidence",true,[&](auto list) {
        unsigned count=0;
        for(const auto &entry:actor->awareness) {
            if(count==32)break;
            if(entry.state==Awareness::Unaware || entry.expires_at<=world.time() || !space.valid(entry.last_known))continue;
            ++count;
            auto row=list.row();
            row("expires_at",entry.expires_at);
            row("known_ref",entry.target.ref);
            row("position",native_point(entry.last_known));
            row("seen_at",entry.seen_at);
            row("state",entry.state==Awareness::Alert?"alert":"suspicious");
            row("stimulated_at",entry.stimulated_at);
            row("suspicion",entry.suspicion);
        }
    });
    section(result,compact,"deployments",true,[&](auto list) {
        for(unsigned team=0;team<world.faction_count();++team) {
            auto row=list.row();
            row("active",!world.arena_match() || world.arena_match()->playing(team));
            row("faction",team);
            row("position",native_point(world.deployment_position(team)));
            row("relation",world.relation(actor->faction,team));
        }
    });
    std::vector<std::pair<double, Handle>> nearby;
    nearby.reserve(actors.size());
    for (const auto h : actors) {
        const auto *other = world.inspect(h);
        if (!other || h == handle) continue;
        const double distance = space.dist(actor->position, other->position);
        if (distance <= contact_reach) nearby.emplace_back(distance, h);
    }
    std::sort(nearby.begin(), nearby.end(), [](const auto &a, const auto &b) {
        return a.first != b.first ? a.first < b.first : a.second.ref < b.second.ref;
    });
    // Visibility is independent for each candidate. Checking in observation
    // order lets a crowded scene stop once the copied contact list is full.
    if(!compact)result["contacts"].get_ref<Json::array_t &>().reserve(std::min(max_contacts,nearby.size()));
    const auto frame=space.frame(actor->position);
    section(result,compact,"contacts",true,[&](auto list) {
        ScopedNativeTiming timing(world.stats().cpu.bot_contacts);
        unsigned count=0;
        for(const auto &[distance,other_handle]:nearby) {
            if(count==max_contacts)break;
            const auto *other=world.inspect(other_handle);
            {
                ScopedNativeTiming visibility(world.stats().cpu.bot_contact_sight);
                if(!world.sees_actor(*actor,*other))continue;
            }
            ++count;
            const auto delta=space.log(actor->position,other->position);
            const auto motion=space.transport(other->position,actor->position,other->velocity_tangent);
            const RelativeContact relative{world.relation(actor->faction,other->faction),distance,
                {space.dot(delta,frame.east),space.dot(delta,frame.up),space.dot(delta,frame.north)},
                {space.dot(motion,frame.east),space.dot(motion,frame.up),space.dot(motion,frame.north)}};
            if(compact)compact->admitted.push_back(other->handle.ref);
            physical_actor(list.row(),*other,catalog_,world,&relative);
        }
    });
    section(result,compact,"projectiles",true,[&](auto list) {
        ScopedNativeTiming timing(world.stats().cpu.bot_projectiles);
        unsigned count=0;
        for(const auto &projectile:world.projectiles()) {
            if(count==24)break;
            if(space.dist(actor->position,projectile.position)>24 ||
               !world.visible_at(space.offset(actor->position,0,1.4,0),projectile.position))continue;
            ++count;
            auto row=list.row();
            row("hostile",world.relation(actor->faction,projectile.faction)==-1);
            row("position",native_point(projectile.position));
            row("previous",native_point(projectile.previous));
            row("radius",projectile.radius);
        }
    });
    for (const auto &post : world.outposts())
        result["objectives"].push_back({{"id", post.name}, {"position", point(post.rally)}, {"owner", post.owner},
            {"active", true}, {"contested", post.under_attack}, {"radius", post.radius}});
    const auto match=world.controller_match(handle);
    if (!match.present)
        for (const auto &keep : world.fortresses())
            if (keep.handle && world.relation(actor->faction, keep.faction) == -1)
                result["objectives"].push_back({{"id", "keep:" + std::to_string(keep.faction)},
                    {"position", point(keep.position)}, {"owner", keep.faction}, {"active", true}, {"radius", 10.}});
    const char *kinds[] = {"site","flag","stand","pickup","gate","commander","vehicle","seat","portal","supply","carrier","cart","exit"};
    section(result,compact,"objects",true,[&](auto list) {
        ScopedNativeTiming timing(world.stats().cpu.bot_objects);
        for (const auto &sighting:world.controller_objects(handle)) {
            const auto &o=sighting.object;
            const bool known=sighting.state_known;
            auto row=list.row();
            if(o.approach && space.valid(*o.approach))row("approach",native_point(*o.approach));
            if(known) {
                row("available",o.available);
                row("breached",o.breached);
                row("carried",o.carried);
                row("contested",o.contested);
                row("dropped",o.dropped);
                row("has_launcher",o.has_launcher);
                row("health",o.health);
            }
            // IDs need the full unsigned range, including the object tag bit.
            // Keep an independent exact decimal token for command validation.
            auto token=std::to_string(o.id);
            if(compact && known && o.interactable)compact->usable.push_back(token);
            row.text("id",std::move(token));
            // An actor-backed objective embeds a World epoch above its
            // spawn serial. Keep the complete token for binding. Provide a
            // separate replay-stable value for seeded policy tie breaks.
            if ((o.id >> 63) && (o.id & 0x0000ffff00000000ULL))
                row.text("variation_id",std::to_string(o.id & 0xffff0000ffffffffULL));
            if(known)row("interactable",o.interactable);
            row("kind",kinds[static_cast<unsigned>(o.kind)]);
            if(known) {
                row("mobile",o.mobile);
                row("move_speed",o.move_speed);
                row("occupied",o.occupied);
                row("owner",o.team);
                row.text("parent",std::to_string(o.parent));
            }
            row("position",native_point(o.point));
            if(known) {
                row("progress",o.progress);
                row("seconds",o.seconds);
            }
            row("state_known",known);
            if(known) {
                row("use_radius",o.use_radius);
                row("variant",o.variant);
            }
            row("visible",sighting.visible);
            if(known)row("weapon_range",o.weapon_range);
        }
    });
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
    section(result,compact,"match",false,[&](auto row) {
        row("active",match.active);
        row("carrying",match.context.carrying);
        row("opposing_score",match.context.opposing_score);
        row("present",match.present);
        row("score_limit",match.context.score_limit);
        row("seconds_left",match.context.seconds_left);
        row("team_score",match.context.team_score);
    });
    if (extra_) {
        const auto extra = extra_(world, handle);
        if (!extra.is_object() || extra.dump().size() > 32 * 1024) throw std::runtime_error("Extra observations exceed contract");
        result["mode"] = extra;
    } else result["mode"] = Json::object();
    return result;
}
ActorControls Runtime::sample(const World &world, Handle handle) {
    ScopedNativeTiming timer(world.stats().cpu.planning);
    if (!owns(world, handle)) return {};
    const auto tick = world.stats().ticks;
    if (budget_tick_ != tick || planning_turn_.empty()) {
        if (budget_tick_ != tick && tick % 180 == 0) prune(world);
        budget_tick_ = tick; plans_this_tick_ = 0; planning_turn_.clear();
        std::vector<std::pair<std::uint64_t, RefId>> due;
        const auto actors = world.actors();
        for (const auto candidate : actors) {
            if (!owns(world, candidate)) continue;
            const auto *body = world.inspect(candidate);
            if (!world.ai || !body->ai) continue;
            if (!package_->select(body->base, catalog_.scenario.factions.at(static_cast<std::size_t>(body->faction)))) continue;
            const auto found = pilots_.find(candidate.ref);
            if (found == pilots_.end() || found->second->next_tick <= tick)
                due.emplace_back(found == pilots_.end() ? 0 : found->second->diagnostics.last_tick, candidate.ref);
        }
        std::sort(due.begin(), due.end());
        std::array<RefId,16> observers{};
        const auto count=std::min(observers.size(),due.size());
        for (std::size_t i = 0; i < count; ++i) {
            observers[i] = due[i].second;
            planning_turn_.insert(observers[i]);
        }
        if (count>1) {
            ScopedNativeTiming preparation(world.stats().cpu.bot_contact_sight);
            world.prepare_actor_sight(std::span(observers).first(count),actors,contact_reach);
        }
    }
    auto &slot = pilots_[handle.ref];
    if (!slot || slot->handle != handle) { slot = std::make_unique<Pilot>(); slot->handle = handle; }
    auto &pilot = *slot;
    const auto *actor = world.inspect(handle);
    const auto &faction = catalog_.scenario.factions.at(static_cast<std::size_t>(actor->faction));
    const auto *policy = package_->select(actor->base, faction);
    auto &d = pilot.diagnostics;
    if (pilot.policy != policy) {
        pilot.policy = policy; pilot.vm.reset(); pilot.held = {}; pilot.next_tick = 0; d.memory = Json::object();
        if (policy) {
            d.policy = policy->id;
            d.label = policy->label;
            d.source_fingerprint.assign(policy->entry.source_fingerprint());
        }
    }
    if (!policy) { d.reason = "No policy selected"; return {}; }
    if (tick < pilot.next_tick) {
        auto command = tick <= pilot.expires ? pilot.held : ActorControls{}; clear_edges(command); return command;
    }
    if (plans_this_tick_ >= 16 || !planning_turn_.contains(handle.ref)) {
        ++d.deferred;
        auto command = tick <= pilot.expires ? pilot.held : ActorControls{}; clear_edges(command); return command;
    }
    ++plans_this_tick_; ++d.plans; d.last_tick = tick;
    try {
        ContactValues contacts;
        const auto snapshot = [&] {
            ScopedNativeTiming timing(world.stats().cpu.bot_observe);
            auto result = observe(world, handle, &contacts);
            result["parameters"] = policy->parameters;
            return result;
        }();
        const auto reply = [&] {
            ScopedNativeTiming timing(world.stats().cpu.bot_invoke);
            if (!pilot.vm) pilot.vm = std::make_unique<PolicyVm>(*package_, *policy);
            return pilot.vm->invoke(snapshot, d.memory, terrain_.space(), &world, &contacts);
        }();
        ScopedNativeTiming validation(world.stats().cpu.bot_validate);
        fields(reply, {"command", "memory", "next_ticks", "reason"}, "policy reply");
        if (!reply.contains("command")) throw std::runtime_error("Policy reply needs a command");
        auto command = decode(reply.at("command"), contacts, world, terrain_.space());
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
std::optional<ActorControlReport> Runtime::report(Handle handle) const {
    const auto *d = diagnostics(handle);
    if (!d) return {};
    return ActorControlReport{d->policy, d->label, d->reason, d->error, d->source_fingerprint,
        d->plans, d->failures, d->deferred, d->last_tick};
}
void Runtime::prune(const World &world) { std::erase_if(pilots_, [&](const auto &p) { return !world.inspect(p.second->handle); }); }
std::size_t Runtime::live_pilots() const { return pilots_.size(); }
} // namespace curved::bots
