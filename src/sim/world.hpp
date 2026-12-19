#pragma once
#include "actor_controls.hpp"
#include "sim/terrain_sight.hpp"
#include "core/spawn_roster.hpp"
#include "modes/arena/match.hpp"
#include "ai/combat_sight.hpp"
#include "ai/autonomous_policy.hpp"
#include "ai/combat_types.hpp"
#include "content/catalog.hpp"
#include "content/combat_content.hpp"
#include "content/combat_lua.hpp"
#include "content/lua_policy.hpp"
#include "sim/actor_pose.hpp"
#include "sim/autonomous_objectives.hpp"
#include "sim/class_abilities.hpp"
#include "sim/entities.hpp"
#include "sim/profiling.hpp"
#include "sim/ragdoll.hpp"
#include "sim/rune.hpp"
#include "sim/route_field.hpp"
#include "sim/team_chat.hpp"
#include "world/objects.hpp"
#include "world/sight_table.hpp"
#include "world/spatial.hpp"
#include "world/structure.hpp"
#include <algorithm>
#include <deque>
#include <functional>
#include <memory>
#include <queue>
#include <span>
#include <string_view>
#include <unordered_map>

namespace curved {
class CombatDrill;
struct CombatDrillOptions;
enum class DrillSetup;
enum class DrillDistractions;
enum class WeaponStyle;
struct NativeBlade;
namespace combat_ai {
class Learner;
struct Choice;
struct Profile;
struct Sample;
}
struct Squad {
    std::uint32_t id;
    int faction;
    std::vector<Handle> members;
    h3::Vec center, objective;
    ActorState state = ActorState::Gathering;
    double ratio = 1, morale = 1;
    unsigned assignment = 0, patrol_visits = 0;
    int patrol_site = -1;
    std::array<int, 5> recent_sites{-1, -1, -1, -1, -1};
    std::size_t next_recent_site = 0;
    double patrol_best = 0;
    std::uint64_t patrol_deadline = 0;
    std::vector<int> patrol_route{};
    std::size_t patrol_waypoint = 0;
    std::vector<int> raid_route{};
    std::size_t raid_waypoint = 0;
    bool seen_frontier = false;
    bool plan_due = true;
    std::uint64_t flank_until = 0;
    h3::Vec flank_point{}, flank_anchor{};
    std::uint64_t rally_until = 0;
    h3::Vec rally_point{};
    int raid_keep = -1;
    Handle engagement{};
    int outpost = -1;
    double outpost_best = 0, outpost_deadline = 0, claim_since = -1, outpost_retry = 0;
    unsigned outpost_orders = 0;
    Handle rally_source{};
};
struct Fortress {
    Handle handle;
    int faction;
    h3::Vec position;
    ActorValues values{2600, 0, 0, 0, 0, 0, 0};
    double rebuild_at = 0;
    bool ruined = false;
    double yaw = 0;
    WorldObject body;
    double attacked_until = 0;
    std::optional<std::size_t> ruin_prop{};
    std::uint64_t health_regen_after = 0;
    ArmorType armor = ArmorType::Fortified;
    bool god = false, immortal = false;

    double health() const { return values.health(); }
    double max_health() const { return values.effective(Value::MaxHealth); }
};
struct GarrisonPost {
    h3::Vec approach;
    RestPose pose;
    int amenity = -1;
};
struct BuildingAmenity {
    const WorldObject *building;
    h3::Vec approach;
    RestPose pose;
    Handle occupant;
};
struct Outpost {
    const WorldObject *building;
    std::string name;
    h3::Vec rally;
    int component;
    double radius;
    unsigned strength;
    std::vector<GarrisonPost> posts;
    std::vector<h3::Vec> patrol;
    int owner = -1;
    std::uint32_t garrison = 0;
    unsigned defenders = 0;
    bool under_attack = false;
    double attacked_until = 0, empty_since = -1;
};
enum class Feedback { Melee, Arrow, Heal, Siege, Impact, Collapse, Hoof, Magic, Block, Scrape, Stone, Ward, Pulse, RuneBurst, Aegis, Radiance, WardBreak, Judgment, Ability };
enum class CombatTextKind { Damage, Healing, Block, Parry, Ward, Aegis };
struct CombatText {
    h3::Vec position;
    CombatTextKind kind;
    double amount, age = 0;
    RefId target = 0;
    std::uint64_t sequence = 0;
};
struct BattleEvent {
    std::string sound;
    h3::Vec position;
    Feedback kind;
    int faction;
    std::string_view cue{};
};
struct WorldSound {
    std::string_view cue;
    h3::Vec position;
    float gain = 1, delay = 0, offset = 0, duration = 0;
};
struct AcousticFooting {
    h3::Vec point;
    AcousticMaterial material;
    const WorldObject *object = nullptr;
    h3::Vec normal{}; // Native tangent at point for an authored support.
    std::size_t surface = 0; // Index within object when the footing is authored.
};
struct VisualEffect {
    h3::Vec position;
    Feedback kind;
    int faction;
    double age = 0, life = .6;
    Handle recipient;
    std::optional<h3::Vec> origin{};
    AbilityKind ability = AbilityKind::None;
    AbilityStage ability_stage = AbilityStage::Cast;
    double ability_radius = 0;
    Handle source{};
    std::string_view presentation_id{};
};
enum class ProjectileOutcome { Launch, Hit, Shield, Miss, Expired };
struct Projectile {
    h3::Vec position, previous, from_base;
    double from_height, to_height, duration, age = 0, arc, damage, splash, building_multiplier;
    int faction;
    RefId source;
    bool siege;
    Handle direct_hit;
    std::string visual = "core:projectile";
    double radius = .045;
    bool magical = false;
    DamageType damage_type = DamageType::Normal;
    std::string impact_sound = "core:impact";
    Trajectory trajectory = Trajectory::Arc;
    h3::Vec launch, flight;
    bool shielded = false;
    AcousticMaterial material = AcousticMaterial::Grass;
    std::uint64_t audio_id = 0;
    struct Stone {
        h3::Vec velocity{}, direction{};
        double age = 0, still = 0, spin = 0, previous_spin = 0;
        bool grounded = false;
        std::vector<Handle> struck;
    };
    std::optional<Stone> stone{};
    combat_ai::Credit learning_credit{};
    const AbilityDef *class_ability = nullptr;
    double charge_fraction = 0;
    bool arrow() const { return !magical && !siege; }
    bool ballistic() const { return arrow() && trajectory == Trajectory::Arc; }
};
struct ProjectilePose {
    h3::Vec position, direction;
    double spin = 0;
};
ProjectilePose projectile_pose(const h3::Space &space, const Projectile &projectile, double alpha);

enum class AimContact { None, Hostile, Guarded, Ally, Neutral };
struct WeaponAim {
    AimContact contact = AimContact::None;
    Handle target;
    std::optional<h3::Vec> lead;
    std::optional<h3::Vec> point{};
};
struct SiegeAim {
    std::vector<h3::Vec> arc;
    h3::Vec end;
    Handle obstacle;
    double range = 0;
    bool contact = false, too_close = false, held = false;
};
struct ProjectileRemnant {
    // For arrows, the position is the contact point at the head of the shaft.
    h3::Vec position, direction;
    bool siege;
    double age = 0, life = 9;
    std::string visual = "core:projectile";
    bool magical = false;
    struct Attachment {
        struct Anchor {
            ArrowPart part;
            LocalPoint tip, tail;
        };
        Handle owner;
        ArrowPart part;
        LocalPoint tip, tail;
        RagdollBone corpse_bone = RagdollBone::Torso;
        std::optional<Anchor> living_anchor{};
    };
    std::optional<Attachment> attachment;
    std::optional<double> fall_speed;
    h3::Vec previous;
    double radius = .045;
};
ProjectilePose attached_arrow_pose(const h3::Space &space, const ProjectileRemnant::Attachment &attachment,
                                    const PartPose &part);
struct HealingLink {
    h3::Vec from, to;
    double age = 0, life = .65;
    std::uint64_t audio_id = 0;
    Handle caster, recipient;
};
struct QueryStats {
    std::uint64_t structure_candidates = 0, structure_narrow = 0, projectile_structure_narrow = 0,
                  projectile_actor_narrow = 0;
};
struct FactionStats {
    unsigned alive = 0, kills = 0, losses = 0, spawned = 0;
    double healing = 0;
};
struct ActorDamage {
    Handle victim;
    RefId attacker;
    int source_faction;
    double applied;
    bool lethal;
    // A lethal hit has already made the handle invalid for live lookup.
    int victim_faction = -1;
    ActorRole victim_role = ActorRole::Field;
};
struct PropDamage {
    Handle victim;
    RefId attacker;
    int source_faction;
    double applied;
    bool destroyed;
    combat_ai::Credit credit;
};
struct WorldStats {
    mutable NativeCpuProfile cpu;
    std::uint64_t ticks = 0, melee = 0, shots = 0, hits = 0, heals = 0, ruins = 0, rebuilds = 0, retreats = 0,
                  paths = 0, path_failures = 0, lua_calls = 0, lua_errors = 0;
    std::uint64_t actor_overflow = 0, projectile_overflow = 0, effect_overflow = 0, event_overflow = 0;
    std::uint64_t lua_budget_skips = 0;
    std::uint64_t route_slices = 0, route_yields = 0, route_completions = 0;
    std::uint64_t scouting_orders = 0, scouting_arrivals = 0, frontier_arrivals = 0, flank_orders = 0,
                  sorties = 0, traffic_detours = 0, stair_recoveries = 0, abandoned_pursuits = 0;
    std::uint64_t blade_contacts = 0, shield_blocks = 0, bows_drawn = 0, siege_loads = 0;
    // Delivery counters survive the death or replacement of a pilot.
    std::uint64_t field_sweeps=0, field_openings=0, field_stale_releases=0;
    double field_sector_cost=0;
    std::uint64_t timed_blocks = 0, guard_breaks = 0, thrusts = 0, wards = 0, pulses = 0, charged_shots = 0;
    std::uint64_t runes_placed = 0, runes_triggered = 0;
    std::uint64_t radiance_shots = 0, aegis_raises = 0, sneak_alerts = 0, sneak_openings = 0, sneak_vanishes = 0;
    std::uint64_t judgments = 0;
    std::uint64_t projectile_arrows_missed = 0, projectile_arrows_shielded = 0;
    std::uint64_t projectile_magic_missed = 0, projectile_magic_expired = 0;
    double aegis_absorbed = 0, healing_absorbed = 0;
    double objective_progress_metres = 0, mount_time_saved = 0;
    double travel_reward = 0, mount_reward = 0, travel_cost = 0;
    struct {
        std::uint64_t starts = 0, completions = 0, cancellations = 0, dismounts = 0;
        std::uint64_t unnecessary_cancellations = 0, unnecessary_dismounts = 0;
        double cancellation_cost = 0, dismount_cost = 0;
    } neural_mounts;
    std::uint64_t rolling_stones = 0, stone_pushes = 0, stone_contacts = 0;
    unsigned peak_route_queue = 0, peak_route_edges = 0, peak_route_sweep_work = 0;
    std::size_t peak_actors = 0, peak_projectiles = 0, peak_effects = 0;
    double last_tick_ms = 0;
};
struct NavigationSearchDetail {
    std::size_t graph_nodes = 0, reached_nodes = 0;
    std::vector<h3::Vec> starts, finishes, closest_reached;
};
struct PathFailureDetail {
    std::uint64_t tick;
    RefId actor;
    h3::Vec from, requested, admitted;
    double radius;
    int component;
    std::string reason;
    NavigationSearchDetail search;
};
struct PlayerIntent {
    double east = 0, north = 0;
    bool primary = false, ability = false;
    Handle target;
    double facing_yaw = 0;
    bool facing = false;
    double facing_pitch = 0; // Physical look elevation: positive is upward.
    bool sprint = false;
    bool secondary = false, cancelled = false;
    bool controller_aim = false;
    unsigned extra_ability_taps = 0;
    double swim_vertical = 0; // Semantic held ascend / dive, validated like the horizontal axes.
    double blade_parallax = 0; // Signed angle between the eye and orbit rays at the blade tip.
};
class World {
  public:
    World(const Catalog &catalog, const Terrain &terrain, bool populate = true, unsigned initial_limit = 160,
          std::optional<std::span<const PropPlacement>> placements = std::nullopt, bool enable_outposts = true,
          SpawnRosters rosters = {}, std::optional<unsigned> per_team_limit = {},
          std::optional<ArenaRules> arena = {}, SpawnPauses spawn_pauses = {},
          std::optional<std::uint32_t> arena_spawn_seed = {});
    ~World();
    // The spatial index borrows the addresses of the embedded fortresses.
    World(const World &) = delete;
    World &operator=(const World &) = delete;
    std::uint32_t epoch() const { return entities_.epoch(); }
    std::uint64_t geometry_revision() const { return geometry_revision_; }
    void step();
    void set_actor_control_source(std::shared_ptr<ActorControlSource> source);
    bool externally_controlled(Handle handle) const;
    bool learned_controls(Handle handle) const;
    const ActorControls *actor_controls(Handle handle) const;
    std::vector<ControllerObject> controller_objects(Handle handle) const;
    bool use_controller_object(Handle handle, std::uint64_t id);
    bool controller_ability_available(Handle handle, unsigned slot) const;
    ActorControlMatch controller_match(Handle handle) const;
    std::optional<ActorControlReport> actor_control_report(Handle handle) const;
    void set_fast_forward(bool enabled);
    bool fast_forward() const { return fast_forward_; }
    void start_combat_drill(CombatDrillOptions options);
    void set_combat_drill_setup(DrillSetup setup);
    void set_combat_drill_distractions(DrillDistractions distractions);
    const CombatDrill *combat_drill() const { return combat_drill_.get(); }
    const ArenaMatch *arena_match() const { return arena_match_.get(); }
    void refresh_arena_lineup();
    void attach_combat_ai(combat_ai::Learner *learner, const std::optional<combat_ai::FactionModes> &modes = {});
    using FactionLearners = std::array<combat_ai::Learner *, max_factions>;
    void attach_combat_ai(const FactionLearners &learners, const combat_ai::FactionModes &modes);
    void forget_combat_ai(combat_ai::Learner *learner);
    void suspend_combat_ai(Handle actor, bool suspended);
    combat_ai::Learner *combat_ai_controller() const { return combat_ai_; }
    combat_ai::Learner *combat_ai_controller(int faction) const;
    combat_ai::Learner *combat_ai_controller(Handle actor) const;
    combat_ai::Learner *combat_credit_controller(combat_ai::Credit credit) const;
    CombatControlBody combat_control_body(Handle actor) const;
    MovementPropulsion movement_propulsion(Handle actor) const;
    std::span<combat_ai::Learner *const> combat_ai_controllers() const { return combat_active_learners_; }
    bool adaptive_combat() const;
    bool adaptive_combat(int faction) const;
    void set_combat_battlefield(std::string_view mode);
    // Read-only surface trace of the recorded route query; never starts a search.
    CombatRouteDrawing combat_route_drawing(Handle actor) const;
    // The first unconsumed node of the body's actual movement route.
    // A direct segment, pending search or exhausted route has no node.
    std::optional<h3::Vec> route_waypoint(Handle actor) const;
    combat_ai::Mode combat_mode(int faction) const;
    void set_combat_objective(Handle actor, CombatObjective objective);
    using AutonomousObserve = std::function<void(Handle, Handle, std::vector<AutonomousObject> &)>;
    using AutonomousUse = std::function<bool(Handle, Handle, std::uint64_t, combat_ai::Credit)>;
    using AutonomousContext = std::function<AutonomousMatchContext(Handle)>;
    void set_autonomous_object_handlers(AutonomousObserve observe, AutonomousUse use = {}, AutonomousContext context = {});
    // Installed only by explicit training episodes; ordinary play has no teacher.
    using AutonomousTeacher = std::function<combat_ai::AutonomousTeaching(const Actor &, const combat_ai::Sample &)>;
    void set_autonomous_teacher(AutonomousTeacher teacher) { autonomous_teacher_ = std::move(teacher); }
    bool autonomous_policy(Handle actor) const;
    const AutonomousScene *autonomous_scene(Handle pilot) const;
    const AutonomousObjectiveStats &autonomous_objective_stats() const { return autonomous_objective_stats_; }
    std::uint64_t autonomous_goal(Handle pilot) const;
    std::optional<h3::Vec> autonomous_route_goal(Handle pilot) const;
    combat_ai::Credit autonomous_goal_credit(Handle pilot) const;
    void autonomous_objectives(combat_ai::Sample &sample, Handle pilot, Handle body);
    void apply_autonomous_objective(Handle pilot, Handle body, const combat_ai::Choice &choice);
    void set_combat_rotation(Handle actor, CombatRotation rotation);
    std::optional<combat_ai::Credit> take_combat_rotation(Handle actor, unsigned site);
    void record_combat_rotation(Handle actor);
    combat_ai::Credit objective_credit(Handle actor) const;
    combat_ai::Credit retain_objective_credit(combat_ai::Credit credit,
        combat_ai::ObjectiveRetention kind = combat_ai::ObjectiveRetention::Outcome);
    void release_objective_credit(combat_ai::Credit credit,
        combat_ai::ObjectiveRetention kind = combat_ai::ObjectiveRetention::Outcome);
    combat_ai::Credit damage_combat_credit(Handle victim, RefId *source = nullptr) const;
    combat_ai::Credit healing_combat_credit(Handle recipient, RefId *source = nullptr) const;
    combat_ai::Credit lethal_combat_credit(Handle victim) const;
    void reward_objective(combat_ai::Credit credit, float value);
    void reward_objective_pool(std::span<const combat_ai::Credit> contributors, float value,
                               std::span<const Actor *const> present = {});
    void manage_combat_relief(bool enabled) { combat_relief_managed_ = enabled; }
    void enable_battleground_stealth() { battleground_stealth_ = true; }
    Handle spawn(const std::string &base, int faction, std::optional<h3::Vec> near = {},
                 std::optional<double> yaw = {}, ActorRole role = ActorRole::Field);
    bool add_animal(const std::string &base, h3::Vec home, double yaw, int faction = -1);
    void set_spawn_rosters(SpawnRosters rosters);
    bool spawn_class_allowed(int faction, std::string_view base) const;
    const SpawnPauses &spawn_pauses() const;
    bool team_spawn_paused(int faction) const { return valid_faction(faction) && spawn_pauses_[faction]; }
    void set_team_spawn_paused(int faction, bool paused);
    std::optional<std::size_t> allowed_spawn_role(int faction, std::span<const char *const> roles,
                                                  std::size_t preferred, std::size_t slot) const;
    Handle spawn_reinforcement(const std::string &base, int faction);
    unsigned reinforcement_quota(unsigned faction) const;
    std::vector<Handle> spawn_detachment(const std::string &base, int faction, unsigned count);
    bool set_relation(int from, int to, int value, bool mirrored = false);
    bool set_preset(const std::string &id);
    int relation(int from, int to) const;
    bool possess(Handle handle);
    void release();
    Handle possessed() const {
        return possessed_;
    }
    void player_intent(PlayerIntent intent);
    bool queue_player_mount(Handle actor);
    bool use_mount(Handle actor);
    void set_mount_admission(std::function<bool(Handle)> admission) { mount_admission_ = std::move(admission); }
    bool indoors(h3::Vec point) const;
    // Queue a player HUD request for the same fixed-step command path as a key tap.
    bool queue_player_ability(Handle actor, AbilitySlot slot);
    // Unconditional, currently active damage absorption on this actor.
    double damage_absorb(Handle actor) const;
    const BuildingAmenity *nearby_amenity(Handle actor) const;
    bool interact_amenity(Handle actor);
    bool set_player_noclip(bool enabled);
    bool player_noclip() const { return player_noclip_start_.has_value(); }
    bool move_to(Handle handle, h3::Vec target);
    bool set_tactical_order(Handle handle, h3::Vec destination, double leash = 0, double contact_range = 0,
                            bool hold_position = false, TacticalOrder::Combat combat = TacticalOrder::Combat::Native,
                            std::optional<h3::Vec> look_at = {}, bool limit_contact_at_goal = false);
    bool set_battleground_order(Handle handle, const TacticalOrder &order, ChatDuty duty);
    bool set_prop_enabled(Handle handle, bool enabled);
    bool set_prop_faction(Handle handle, int faction);
    bool set_prop_pose(Handle handle, h3::Vec point, double yaw);
    bool configure_prop_health(Handle handle, double maximum);
    bool damage_prop(Handle handle, double amount, int source_faction, combat_ai::Credit credit = {}, RefId source = 0);
    bool configure_vehicle(Handle handle, bool launcher = false);
    bool board_vehicle(Handle passenger, Handle vehicle);
    bool leave_vehicle(Handle passenger);
    bool launch_vehicle_passenger(Handle vehicle);
    bool attach_actor(Handle child, Handle parent, std::array<double,3> offset, double yaw = 0);
    bool launch_actor(Handle actor, h3::Vec velocity, bool landing_harness = false);
    void sync_vehicle_passengers();
    bool use_primary(Handle source, Handle target = {});
    bool use_secondary(Handle source, Handle target = {});
    bool use_ability(Handle source, AbilitySlot slot, Handle target = {});
    bool break_concealment(Handle source);
    bool apply_combat_effect(Handle target, bool beneficial, CombatEffect effect);
    bool apply_content_status(Handle target, std::string_view status_id, Handle source = {});
    std::string_view combat_content_error() const { return combat_content_error_; }
    bool mark_summoned(Handle target, Handle summoner = {});
    bool apply_healing_absorb(Handle target, CombatEffect effect);
    bool clear_combat_effect(Handle target, CombatEffectId id, std::uint64_t source = 0);
    bool jump(Handle handle);
    bool add_modifier(Handle handle, Modifier modifier);
    bool remove_modifier(Handle handle, const std::string &source);
    bool set_value(Handle handle, Value value, double number);
    bool damage_actor(Handle target, double damage, int source_faction = -1,
                      std::optional<h3::Vec> impact = std::nullopt);
    // Bounded rules consumers receive committed damage, independent of presentation budgets.
    void observe_actor_damage(std::function<void(const ActorDamage &)> observer) {
        actor_damage_observer_ = std::move(observer);
    }
    // Receive every rejection without keeping a growing event log. Observers
    // may count or copy the event, never mutate the world or retain its actors.
    void observe_path_failure(std::function<void(const Actor &,const PathFailureDetail &)> observer) {
        path_failure_observer_ = std::move(observer);
    }
    // Live, non-siege combat only. A disabled world or a cleared drill
    // can discard in-flight shots. Observers must not mutate the World.
    void observe_flight(std::function<void(const Projectile &, ProjectileOutcome)> observer) {
        flight_observer_ = std::move(observer);
    }
    // Match rules and a training recorder may be active at the same time.
    // The committed actor is valid only for the duration of this callback.
    void set_match_death_handler(std::function<void(const Actor &, int)> handler) {
        match_death_handler_ = std::move(handler);
    }
    void observe_prop_damage(std::function<void(const PropDamage &)> observer) {
        prop_damage_observer_ = std::move(observer);
    }
    bool damage_fortress(Handle target, double damage, int source_faction);
    std::optional<ObjectInfo> object(Handle handle) const;
    const ActorValues *object_values(Handle handle) const;
    Handle resolve_object(RefId ref) const;
    const std::vector<WorldObject> &objects() const {
        return objects_;
    }
    const std::vector<Corpse> &corpses() const {
        return corpses_;
    }
    const std::vector<ProjectileRemnant> &remnants() const {
        return remnants_;
    }
    const std::vector<HealingLink> &healing_links() const {
        return healing_links_;
    }
    const std::vector<GroundRune> &runes() const { return runes_; }
    const std::optional<RunePreview> &rune_aim() const { return rune_aim_; }
    std::optional<h3::Vec> rune_footing(const RuneSite &site, h3::Vec base) const;
    const QueryStats &queries() const {
        return queries_;
    }
    const combat_ai::SightStats &combat_sight_stats() const { return sight_stats_; }
    std::optional<h3::Vec> walking_surface(h3::Vec desired, h3::Vec previous, double radius,
                                           bool *static_verified = nullptr,
                                           const std::vector<const WorldObject *> *candidates = nullptr,
                                           bool allow_steep_descent = false) const;
    bool supported(h3::Vec position, double radius) const;
    water::Column water_column(h3::Vec point) const;
    void refresh_water(Actor &actor);
    // Administrative lesson start, before the first tick; native water and
    // full-column clearance must admit the submerged body. No ongoing assist.
    bool prepare_water_lesson(Handle actor, h3::Vec feet, double breath);
    double camera_clearance(h3::Vec from, h3::Vec to) const;
    bool set_actor_value(Handle handle, Value value, double number);
    std::optional<ArmorType> armor(Handle handle) const;
    bool set_armor(Handle handle, ArmorType armor);
    bool restore_value(Handle handle, Value value, double amount);
    bool damage_value(Handle handle, Value value, double amount);
    bool kill(Handle handle);
    enum class PunishResult { Invalid, Killed, Penalized };
    PunishResult punish(Handle handle, float penalty);
    bool withdraw_actor(Handle handle);
    unsigned kill_all(Handle anchor = {});
    bool set_ai(Handle handle, bool enabled);
    bool ai_enabled(Handle handle) const;
    bool set_god(Handle handle, bool enabled);
    bool god(Handle handle) const;
    bool set_immortal(Handle handle, bool enabled);
    bool immortal(Handle handle) const;
    bool teleport(Handle handle, h3::Vec position);
    bool relocate_actor(Handle handle, h3::Vec position); // Console coordinates; no physical admission.
    Handle start_player(const std::string &base, int faction, Handle deployment = {});
    bool can_deploy(int faction, Handle deployment) const;
    bool shares_deployment(int faction, int owner) const;
    Handle player_deployment() const;
    const std::vector<Outpost> &outposts() const { return outposts_; }
    const std::vector<BuildingAmenity> &amenities() const { return amenities_; }
    void end_player_session();
    // Optional objective-session policy. Native World owns the player body,
    // legal deployment and retry admission; the match supplies its wave clock.
    bool set_match_respawn_wave(std::uint64_t period, std::uint64_t anchor, bool enabled = true) {
        if (!period || period > 108000 || anchor > stats_.ticks + 108000) return false;
        match_respawn_wave_ = std::array{period, anchor};
        match_respawn_enabled_ = enabled;
        return true;
    }
    bool player_respawning() const {
        return player_session_ && !possessed_ && (!arena_match_ || respawn_at_ > 0);
    }
    double respawn_remaining() const {
        return player_respawning() ? std::max(0.0, respawn_at_ - time()) : 0;
    }
    bool ai = true;
    bool position_clear(h3::Vec position, double radius, Handle except = {}) const;
    const Actor *inspect(Handle handle) const {
        return entities_.get(handle);
    }
    Handle resolve(RefId ref) const {
        return entities_.resolve(ref);
    }
    std::vector<Handle> actors() const {
        return entities_.live();
    }
    const std::vector<Squad> &squads() const {
        return squads_;
    }
    std::size_t faction_count() const { return faction_stats_.size(); }
    std::size_t population() const { return entities_.population(); }
    unsigned max_population_per_team() const { return static_cast<unsigned>(limits::actors / faction_count()); }
    std::optional<unsigned> population_per_team() const;
    void set_population_per_team(unsigned limit);
    bool valid_faction(int faction) const { return faction >= 0 && static_cast<std::size_t>(faction) < faction_count(); }
    int deployment_node(int faction) const { return terrain_.homes()[deployment_site(faction)]; }
    h3::Vec deployment_position(int faction) const { return fortresses_[deployment_site(faction)].position; }
    const std::vector<Fortress> &fortresses() const {
        return fortresses_;
    }
    const std::vector<Projectile> &projectiles() const {
        return projectiles_;
    }
    const std::vector<VisualEffect> &effects() const {
        return effects_;
    }
    const std::vector<BattleEvent> &events() const {
        return events_;
    }
    const std::vector<WorldSound> &sounds() const { return sounds_; }
    void clear_sounds() { sounds_.clear(); }
    AcousticMaterial ground_material(h3::Vec position) const;
    std::optional<AcousticFooting> authored_footing(h3::Vec position) const;
    AcousticFooting acoustic_footing(h3::Vec position) const;
    const std::vector<CombatText> &combat_texts() const { return combat_texts_; }
    const std::optional<SiegeAim> &siege_aim() const { return siege_aim_; }
    const WeaponAim &weapon_aim() const { return weapon_aim_; }
    Handle mend_aim() const { return mend_aim_; }
    Handle ward_aim() const { return ward_aim_; }
    const std::optional<h3::Vec> &judgment_aim() const { return judgment_aim_; }
    Awareness awareness(Handle observer, Handle target) const;
    DetectionThreat detection_threat(Handle target) const;
    bool sees_actor(const Actor &observer, const Actor &target) const;
    void prepare_actor_sight(std::span<const RefId> observers, std::span<const Handle> candidates,
                             double reach) const;
    bool spots_actor(const Actor &observer, const Actor &target, double range) const;
    int player_view_faction() const;
    bool visible_to_player(const Actor &target, int viewer_team = -1, Handle spectator = {}) const;
    bool send_team_chat(Handle speaker, std::string_view text);
    ChatSendResult submit_team_chat(Handle speaker, std::string_view text);
    std::span<const TeamMessage> team_chat(int faction) const;
    void observe_team_chat(std::function<void(int, const TeamMessage &)> observer);
    void set_team_chat_map(std::string_view map, std::vector<ChatSite> sites);
    std::string_view team_chat_map() const { return chat_map_; }
    std::span<const ChatSite> chat_sites() const { return chat_sites_; }
    std::string chat_speaker(const Actor &actor) const;
    std::string chat_speaker(const TeamMessage &message) const;
    void enable_chat_model(bool enabled);
    bool chat_model_enabled() const { return chat_model_enabled_; }
    std::span<const ChatSignal> chat_signals(int team) const;
    const ChatReading *chat_reading(int team) const;
    void record_chat_reading(int team, const TeamMessage &message, std::string text);
    std::string chat_description(int team, const ChatProposal &proposal) const;
    std::string_view accept_chat_proposal(int team, const TeamMessage &message, std::size_t clause,
                                         const ChatProposal &proposal);
    const ChatAgent *chat_assignment(Handle handle) const;
    bool visible_at(h3::Vec from, h3::Vec to, Handle ignore = {}) const { return line_of_sight(from, to, ignore); }
    bool precipitation_blocked(h3::Vec point, double ceiling) const;
    const std::vector<FactionStats> &factions() const {
        return faction_stats_;
    }
    const WorldStats &stats() const {
        return stats_;
    }
    // Immutable optimistic distance estimates for a set of public map goals.
    // The compute device is only borrowed during preparation.
    void prepare_route_fields(std::span<const h3::Vec> goals, std::span<const double> radii,
                              route_field::Compute *compute = nullptr, bool verify = false);
    const route_field::Stats &route_field_stats() const { return route_fields_; }
    // Slice clocks are opt-in observers; call and query counters stay active.
    void enable_native_timing(bool enabled) {
        stats_.cpu.set_enabled(enabled);
    }
    const std::vector<PathFailureDetail> &path_failure_details() const {
        return path_failure_details_;
    }
    const std::vector<std::string> &errors() const {
        return errors_;
    }
    const Terrain &terrain() const {
        return terrain_;
    }
    const Catalog &catalog() const {
        return catalog_;
    }
    double time() const {
        return stats_.ticks * limits::step;
    }
    unsigned population_limit = 160; // Combined budget across the active factions.
    double reinforce_rate = 1;
    bool combat = true;
    bool combat_miss_penalty = true;
    std::uint64_t digest() const;
    void replan();

  private:
    friend class CombatDrill;
    friend class ArenaMatch;
    int deployment_site(int faction) const;
    void apply_spawn_rosters(SpawnRosters rosters);
    std::array<bool, max_factions> deploy_opening_armies(std::optional<unsigned> fixed_quota = {});
    struct PatrolSite {
        h3::Vec point;
        int component;
        bool interior;
        bool passage = false;
    };
    Handle spawn_actor(const std::string &base, int faction, std::optional<h3::Vec> near, bool reinforce,
                       const Outpost *deployment = nullptr, std::uint32_t company = 0, bool castle_exterior = false,
                       ActorRole role = ActorRole::Field);
    Handle spawn_at_castle(const std::string &base, int faction, bool reinforce, std::uint32_t company = 0,
                           ActorRole role = ActorRole::Field);
    unsigned team_population(int faction) const;
    bool has_population_capacity(int faction, unsigned count = 1) const;
    bool outside_castle(int faction, h3::Vec point, double radius) const;
    bool castle_attacked(int faction) const;
    const Outpost *forward_deployment(int faction) const;
    Handle spawn_player_body(const std::string &base, int faction, Handle deployment, ActorRole role = ActorRole::Field);
    void create_outposts(bool occupiable);
    void update_outposts();
    const Outpost *outpost(Handle building) const;
    bool outpost_attacked(const Outpost &site, int faction) const;
    bool plan_outpost(Squad &squad);
    void plan_garrison(Actor &actor, const Squad &company, const Outpost &site);
    std::optional<h3::Vec> nearby_lookout(const Actor &actor, const Squad &company, const Actor *enemy) const;
    void alert_garrison(Actor &guard);
    bool amenity_available(int index, Handle actor) const;
    bool start_activity(Actor &actor, int index, bool player_route);
    void enter_activity(Actor &actor);
    void leave_activity(Actor &actor);
    void clear_activity(Actor &actor);
    void update_activity(Actor &actor);
    const Actor *amenity_threat(const Actor &actor) const;
    void step_reinforcements();
    void plan_squad(Squad &squad);
    void create_patrol_sites();
    bool plan_patrol(Squad &squad);
    void follow_company_route(Squad &squad, const PatrolSite &site, bool raid = false);
    std::optional<h3::Vec> flank_objective(const Squad &squad, h3::Vec threat) const;
    void plan_actor(Actor &actor);
    bool apply_tactical_order(Handle handle, const TacticalOrder &order);
    void plan_team_chat(std::span<const Handle> actors);
    bool chat_engaged(const Actor &actor, const UnitDef &unit) const;
    const ChatSite *chat_site(std::string_view id) const;
    void route(Actor &actor, h3::Vec goal, bool defer_search = false, Handle pursuit = {});
    void queue_route(Actor &actor, h3::Vec goal, Handle pursuit = {});
    void cancel_route(Actor &actor);
    void service_routes();
    void prepare_navigation();
    void move(Actor &actor, bool local_policy_step = false);
    void move_noclip(Actor &actor);
    void carry_player_intent(Actor &actor, h3::Vec previous);
    void commit_relocation(Actor &actor, h3::Vec position, bool placed);
    bool advance_airborne(Actor &actor);
    bool advance_swimming(Actor &actor);
    void step_breath(Actor &actor);
    bool catch_water_entry(Actor &actor, h3::Vec from, h3::Vec to, double downward_speed,
                           const std::vector<const WorldObject *> &objects, const std::vector<Handle> &actors);
    bool air_solid(h3::Vec position, double radius, double height,
                   const std::vector<const WorldObject *> &objects, double foot_clearance = 0) const;
    struct AirContact {
        const Actor *actor = nullptr;
        bool solid = false;
        explicit operator bool() const { return solid || actor; }
    };
    AirContact air_contact(h3::Vec position, const Actor &actor, double radius,
                           const std::vector<const WorldObject *> &objects, const std::vector<Handle> &actors,
                           double foot_clearance = 0) const;
    bool contact_supported(const Actor &actor, double radius) const;
    bool actor_supported(Actor &actor);
    void remember_support(Actor &actor, bool supported);
    bool static_clear(h3::Vec position, double radius, double height = -1, Handle ignore = {},
                      const std::vector<const WorldObject *> *candidates = nullptr, bool allow_step = true) const;
    bool static_segment(h3::Vec from, h3::Vec to, double radius) const;
    bool trace_static_segment(h3::Vec from, h3::Vec to, double radius) const;
    bool line_of_sight(h3::Vec from, h3::Vec to, Handle ignore = {}) const;
    bool structure_line_of_sight(h3::Vec from, h3::Vec to, Handle ignore = {}) const;
    const WorldObject *static_object(Handle handle) const;
    void create_objects(std::optional<std::span<const PropPlacement>> placements, bool populate);
    Fortress *find_fortress(Handle handle);
    const Fortress *find_fortress(Handle handle) const;
    ActorValues *editable_values(Handle handle);
    void step_fortresses();
    void set_fortress_ruined(Fortress &fortress, bool ruined);
    std::vector<h3::Vec> support_points(h3::Vec desired, bool include_terrain = true,
                                        const SupportRiseRange *admission = nullptr,
                                        const std::vector<const WorldObject *> *candidates = nullptr) const;
    SurfaceMove advance_surface(h3::Vec from, h3::Vec goal, double metres, double radius,
                                bool allow_steep_descent = false) const;
    std::optional<h3::Vec> ledge_step(h3::Vec from, h3::Vec goal, double metres) const;
    void invalidate_navigation();
    h3::Vec nav_point(const Actor &actor, int index) const;
    void record_path_failure(const Actor &actor, h3::Vec requested, h3::Vec admitted,
                             const std::string &reason, NavigationSearchDetail detail = {});
    bool attack(Actor &actor, Handle target = {}, bool player_trigger = false, bool planned_ai = false,
                combat_ai::Intent intent = combat_ai::Intent::Route, bool policy_aimed = false);
    bool fire_attack(Actor &actor, Handle target, bool aimed, bool planned_ai, double power, bool keep_only = false,
                     bool policy_aimed = false);
    const AttackDef *extra_ability(const UnitDef &unit, unsigned slot) const;
    bool extra_ability_ready(const Actor &actor, unsigned slot, const AttackDef &attack) const;
    bool cast_extra_ability(Actor &actor, unsigned slot, Handle target = {}, bool planned = false);
    const AbilityDef *class_ability(const UnitDef &unit, unsigned slot) const;
    const AbilityDef *class_ability(const Actor &actor, AbilityKind kind) const;
    bool class_ability_ready(const Actor &actor, unsigned slot, const AbilityDef &ability) const;
    bool cast_class_ability(Actor &actor, unsigned slot, const AbilityDef &ability, Handle target, bool planned);
    bool plan_class_ability(Actor &actor, unsigned slot, const AbilityDef &ability);
    bool class_ability_context(const Actor &actor, const AbilityDef &ability, Handle enemy) const;
    Handle ability_target(const Actor &actor, const AbilityDef &ability, Handle requested, bool planned) const;
    std::optional<h3::Vec> ability_step(const Actor &actor, h3::Vec destination, double range) const;
    void commit_ability_step(Actor &actor, h3::Vec destination);
    void ability_effect(AbilityKind kind, AbilityStage stage, Handle source, int faction, h3::Vec point,
                        Handle recipient = {}, std::optional<h3::Vec> origin = {}, double radius = 0, double life = .62,
                        std::string_view presentation_id = {});
    void begin_ability_gesture(Actor &actor, AbilityKind kind, double duration = .55, std::string_view presentation_id = {});
    bool execute_combat_plan(Actor &actor, const AbilityDef &ability, const CombatAbility &program,
                             Handle target, unsigned slot, bool planned, bool contact = false);
    CombatEffect make_content_effect(const CombatStatus &, Handle source, const CombatOperation *operation = nullptr,
                                     std::string_view ability_id = {}) const;
    bool stage_content_status(ActorValues &, std::vector<CombatEffect> &, std::vector<CombatEffect> &,
                               const CombatStatus &, CombatEffect &) const;
    void commit_content_status(Actor &, const CombatStatus &, CombatEffect);
    void remove_content_status(Actor &, const CombatEffect &);
    void break_content_statuses(Actor &);
    void melee_class_contact(Actor &source, Handle target, double before);
    void projectile_class_contact(const Projectile &shot);
    void step_ability_status(Actor &actor);
    void step_ability_fields();
    double sacrifice_damage(Actor &recipient, double damage, int faction, RefId attacker, std::optional<h3::Vec> origin);
    bool damage_actor_internal(Handle target, double damage, int faction, std::optional<h3::Vec> impact, bool redirect,
                               RefId attacker = 0);
    void trigger_mending(Actor &recipient);
    bool ability_heal(Actor &recipient, double amount, AbilityKind kind, Handle source,
                      std::optional<h3::Vec> origin = {}, std::string_view presentation_id = {});
    bool purify_ability(Actor &recipient);
    bool can_purify(const Actor &recipient) const;
    void apply_ability_effect(Actor &actor, bool beneficial, CombatEffect effect);
    bool can_detonate_rune(const Actor &actor, double range, bool planned, Handle target) const;
    void burst_rune(const GroundRune &rune, Handle trigger = {});
    bool launch_combat_projectile(Actor &actor, const AttackDef &attack, Projectile shot, bool support, bool siege,
                                  double power, combat_ai::Credit credit);
    WeaponAim radiance_aim(const Actor &actor, std::optional<Projectile> *shot = nullptr) const;
    std::optional<Projectile> hostile_radiance(const Actor &caster, const Actor &target,
                                              h3::Vec *impact = nullptr) const;
    bool advance_weapon(Actor &actor);
    void sweep_blade(Actor &actor, double before, h3::Vec old_position, double old_yaw, double old_pitch);
    void update_guard(Actor &actor);
    void orient_actor(Actor &actor);
    struct CombatProjectile {
        h3::Vec point{};
        double time = 0, miss = 0;
        RefId source = 0;
        int faction = -1;
    };
    void plan_combat_ai(std::span<const Handle> handles);
    void observe_autonomous_body(Actor &pilot, Actor &body, combat_ai::Sample &sample);
    void observe_typed_body(Actor &pilot, Actor &body, combat_ai::Sample &sample);
    void apply_autonomous_action(Actor &body, const combat_ai::Choice &choice);
    void record_autonomous_motion(Actor &body, h3::Vec previous, double yaw, double pitch);
    double ground_propulsion(const Actor &actor, double signed_forward, bool sprint, double magnitude = 1.) const;
    double water_propulsion(const Actor &actor, double forward = 1.) const;
    void observe_combat_terrain(Actor &actor, const Actor *enemy, combat_ai::SenseRequest request, combat_ai::Sample &sample);
    void request_combat_terrain(Actor &actor, combat_ai::SenseRequest request);
    void finish_combat_terrain_route(Actor &actor, h3::Vec start, std::span<const int> nodes);
    void prepare_combat_sight(std::span<const Handle> handles);
    bool gpu_combat_sight_available() const;
    bool combat_contact_visible(const Actor &observer, const Actor &target, bool refresh = true);
    bool confirm_combat_focus(const Actor &observer, const Actor &target);
    struct CombatCandidate {
        const Actor *actor;
        double distance;
    };
    using CombatNeighbors = std::array<std::vector<CombatCandidate>, combat_ai::contact_group_size.size()>;
    double actor_observation_range(const Actor &observer, double reach) const;
    float observe_combat_duration(const Actor &actor) const;
    void collect_combat_contacts(Actor &observer, double reach, CombatNeighbors &neighbors);
    void submit_combat_sight();
    void resolve_combat_sight();
    struct CombatSightContact;
    bool same_combat_sight_geometry(const CombatSightContact &, const Actor &, const Actor &) const;
    bool combat_sight_priority(const Actor &observer, const Actor &target) const;
    void remember_combat_sight(const Actor &observer, const Actor &target);
    const CombatSightContact *combat_sight_memory(const Actor &observer, RefId target) const;
    void observe_combat_contacts(Actor &actor, const CombatNeighbors &neighbors, double reach, std::uint64_t prior,
                                 combat_ai::Observation &observation, std::span<RefId, combat_ai::observed_contact_count> identities,
                                 std::span<const TerrainRay> friendly);
    void observe_combat_environment(Actor &actor, combat_ai::Observation &observation,
                                    const std::optional<CombatProjectile> &threat, const Actor *enemy);
    void observe_combat_aim(const Actor &actor, const Actor &enemy, const AttackDef &attack, WeaponStyle style,
                            bool learning, combat_ai::Sample &sample) const;
    void observe_combat_sense(Actor &observer, combat_ai::SenseRequest request, double reach,
                              std::span<const RefId, combat_ai::observed_contact_count> identities, combat_ai::Observation &out);
    CombatGroundEffects observe_combat_ground_effects(const Actor &observer);
    enum class CombatProbe : unsigned { Cover, Incoming, Requested, GroundEffect, Count };
    std::optional<bool> combat_cover_clear(h3::Vec from, h3::Vec to, CombatProbe probe);
    std::optional<float> combat_cover_amount(h3::Vec from, h3::Vec point, bool crouched, CombatProbe probe);
    void update_combat_look(Actor &actor);
    std::optional<h3::Vec> combat_step(const Actor &actor, double side, double forward) const;
    const combat_ai::Profile *combat_profile(const Actor &actor, unsigned &model) const;
    bool combat_policy_owns(const Actor &actor) const;
    const combat_ai::Choice *combat_choice(const Actor &actor) const;
    combat_ai::Credit combat_credit(const Actor &actor) const;
    bool combat_reward(combat_ai::Credit credit, float amount);
    void penalize_combat_miss(combat_ai::Credit credit, float cost);
    void reward_combat_pressure(const Actor &actor, const combat_ai::Choice &choice, h3::Vec previous);
    void reward_combat_travel(Actor &actor, h3::Vec previous);
    void record_combat_damage(Handle victim, int faction, double health, double amount, bool lethal, combat_ai::Credit credit);
    void record_combat_heal(Handle recipient, double health, double amount, double absorbed, combat_ai::Credit credit);
    std::optional<h3::Vec> combat_move_goal(Actor &actor, bool &follow_route);
    bool combat_holds_position(const Actor &actor) const;
    void apply_combat_action(Actor &actor);
    void update_aegis(Actor &actor, bool holding);
    void refresh_aegis(const std::vector<Handle> &handles);
    void lower_aegis(Actor &actor);
    double absorb_aegis(const Actor &target, double damage, int faction, h3::Vec from, bool shield_contact);
    void expire_combat_effects(Actor &actor);
    double healing_absorb(const Actor &actor) const;
    double consume_healing_absorb(Actor &actor, double amount);
    double heal_actor(Actor &actor, double amount, double *absorbed = nullptr, RefId healer = 0);
    void observe_combat_effects(const Actor &actor, combat_ai::Observation &out, bool requested = false) const;
    bool aegis_eligible(const Actor &keeper, const Actor &ally) const;
    bool set_sneak(Actor &actor, bool enabled);
    void vanish(Actor &actor);
    void record_sneak_strike(Actor &actor, Handle target, bool opening, double health_before);
    void sneak_noise(Actor &actor, double range);
    void reveal_sneak(Actor &actor, Handle witness);
    void update_awareness(const std::vector<Handle> &handles);
    void warn_allies(const Actor &observer, const Actor &target);
    bool uses_pvp_stealth(const Actor &observer, const Actor &target) const;
    StealthExposure pvp_stealth_proximity(const Actor &observer, const Actor &target, double distance,
                                        bool check_warning = false) const;
    bool sneak_sightline(const Actor &observer, const Actor &target) const;
    bool tracks_hostile(const Actor &observer, const Actor &target) const;
    std::optional<h3::Vec> investigation(const Actor &observer) const;
    bool catch_shield(Handle target, h3::Vec point, double damage, DamageType type, int faction, RefId source,
                      h3::Vec from, Actor *attacker = nullptr);
    void react_to_hit(Actor &actor, h3::Vec from);
    bool can_receive_healing(const Actor &actor) const;
    Handle aimed_ally(const Actor &actor, bool ward) const;
    bool ward_ready(const Actor &caster, const AttackDef &attack) const;
    bool ward_eligible(const Actor &caster, const Actor &ally) const;
    bool ward_in_reach(const Actor &caster, const Actor &ally, double reach) const;
    Handle aimed_ward(const Actor &caster) const;
    Handle planned_ward(const Actor &caster, const AttackDef &attack) const;
    struct JudgmentHit {
        Handle target;
        h3::Vec from, point;
    };
    enum class JudgmentResult { Rejected, Miss, Hit };
    bool judgment_ready(const Actor &caster) const;
    std::optional<JudgmentHit> trace_judgment(const Actor &caster, Handle requested, bool aimed) const;
    JudgmentResult cast_judgment(Actor &caster, Handle requested, bool aimed, bool planned_ai);
    bool secondary(Actor &actor, Handle target, bool aimed, bool planned_ai = false);
    std::optional<RuneSite> trace_rune(h3::Vec from, h3::Vec direction, double reach) const;
    RunePreview trace_rune_surface(h3::Vec from, h3::Vec direction, double reach, bool check_footprint = true) const;
    RunePreview preview_rune(const Actor &actor, bool check_footprint = true) const;
    std::optional<RuneSite> aimed_rune(const Actor &actor) const;
    bool rune_fits(const RuneSite &site) const;
    bool rune_active(const GroundRune &rune) const;
    bool rune_ready(const Actor &actor) const;
    bool combat_rune_ready(const Actor &actor) const;
    bool place_rune(Actor &actor, Handle target, bool aimed, bool planned_ai);
    void step_runes();
    void spend_cast(Actor &actor, double cost);
    void update_weapon_aim();
    WeaponAim blade_aim(const Actor &actor, const AttackDef &attack) const;
    WeaponAim trace_blade_sight(const Actor &actor,const AttackDef &attack,const NativeBlade &sight) const;
    double player_blade_elevation(const Actor &actor,double parallax) const;
    void combat_text(h3::Vec point, Handle target, CombatTextKind kind, double amount);
    struct FlightContact {
        h3::Vec position;
        Handle body;
        bool shielded = false;
        AcousticMaterial material = AcousticMaterial::Grass;
        double fraction = 0;
        ArrowPart part = ArrowPart::Body;
    };
    struct PredictedBody {
        Handle handle;
        h3::Vec position;
    };
    Projectile aimed_projectile(const Actor &actor, const AttackDef &attack, bool siege, double power,
                                std::optional<h3::Vec> direction = {}) const;
    std::optional<std::pair<double, double>> projectile_aim_angles(const Actor &actor, const AttackDef &attack,
                                                                  const Actor &target, double delay) const;
    Projectile player_projectile(const Actor &actor, const AttackDef &attack, bool siege, double power,
                                 WeaponAim *aim = nullptr) const;
    std::optional<FlightContact> sweep_projectile(const Projectile &projectile, h3::Vec flight, h3::Vec from,
                                                 h3::Vec destination, double begin, double end, bool count,
                                                 const PredictedBody *predicted = nullptr,
                                                 const Actor *observer = nullptr) const;
    std::optional<FlightContact> trace_projectile(const Projectile &projectile, double end_time,
                                                 const PredictedBody *predicted = nullptr,
                                                 const Actor *observer = nullptr) const;
    AimContact aim_contact(Handle target, int faction, bool shielded) const;
    SiegeAim trace_siege(const Projectile &projectile, double minimum, bool preview,
                         const PredictedBody *predicted = nullptr) const;
    void step_projectiles();
    std::optional<CombatProjectile> incoming_projectile(const Actor &actor, bool confirm_contact = false) const;
    void start_siege_stone(Projectile &projectile, h3::Vec velocity, const FlightContact *contact);
    bool step_siege_stone(Projectile &projectile);
    void retain_projectile(const Projectile &projectile, h3::Vec direction,
                           const FlightContact *contact = nullptr);
    std::optional<ProjectileRemnant::Attachment> arrow_attachment(const FlightContact &contact,
                                                                  h3::Vec direction) const;
    void step_remnants();
    void add_corpse(const Actor &actor, std::optional<h3::Vec> impact);
    void step_corpses();
    void attach_arrows_to_corpse(const Actor &actor, const Corpse &corpse);
    void penalize_projectile(const Projectile &projectile, ProjectileOutcome outcome);
    void impact(const Projectile &projectile, const FlightContact &contact, h3::Vec direction);
    bool can_damage_actor(const Actor &target, int faction) const;
    Actor *combat_source(int faction, RefId source);
    void note_combat_contact(Actor &recipient, Actor *attacker, unsigned duration = limits::combat_grace_ticks);
    void note_combat_commitment(Actor &attacker, Handle target);
    void note_hostile_effect(Actor &recipient, RefId source);
    void note_combat_support(const Actor &recipient, RefId source);
    double damage_after_absorption(Actor &actor, double damage, int faction, std::optional<h3::Vec> from,
                                   bool shield_contact = false);
    bool strike_actor(Handle target, double damage, DamageType type, int faction, RefId source, h3::Vec from,
                      double health_floor = 0, combat_ai::Credit credit = {}, bool projectile = false);
    bool strike_fortress(Handle target, double damage, DamageType type, int faction, RefId source,
                         combat_ai::Credit credit = {});
    void impact_feedback(const std::string &fallback, std::optional<ArmorType> armor, h3::Vec point,
                         Feedback kind, int faction, std::string_view cue = {});
    void feedback(const std::string &sound, h3::Vec p, Feedback kind, int faction, std::string_view cue = {},
                  Handle recipient = {}, std::optional<h3::Vec> origin = {}, std::string_view presentation_id = {});
    void sound(std::string_view cue, h3::Vec position, float gain = 1, float delay = 0,
               float offset = 0, float duration = 0);
    void finish_deaths();
    void clear_player_input();
    void step_mount_intent(Actor &actor, const combat_ai::Choice *movement);
    void step_mount_travel(Actor &actor, h3::Vec previous);
    void dismount(Actor &actor, bool animate = true, const combat_ai::Choice *choice = nullptr);
    bool interrupt_mount_for_action(Actor &actor, const combat_ai::Choice *choice = nullptr);
    bool use_mount(Handle actor, const combat_ai::Choice *choice);
    bool jump(Handle actor, const combat_ai::Choice *choice);
    bool mount_ready(Actor &actor);
    bool combat_mount_ready(Actor &actor);
    bool dismount_to_capture(const Actor &actor) const;
    void record_neural_mount_end(Actor &actor, const combat_ai::Choice *choice);
    void try_daze(Actor &target, const Actor &attacker);
    bool sees_actor(h3::Vec observer, h3::Vec target) const;
    bool melee_lane_busy(const Actor &actor, const Actor &target, double reach) const;
    Handle nearest_target(const Actor &actor, bool support, double range, double minimum = 0,
                          bool adaptive_sight = false);
    double random();
    Squad *squad(std::uint32_t id);
    const Catalog &catalog_;
    const Terrain &terrain_;
    Entities entities_;
    SpatialIndex spatial_;
    std::vector<Squad> squads_;
    std::vector<PatrolSite> patrol_sites_;
    std::vector<unsigned> next_assignment_;
    std::vector<Fortress> fortresses_;
    DiplomacyMatrix relations_;
    std::vector<FactionStats> faction_stats_;
    std::vector<Projectile> projectiles_;
    std::vector<VisualEffect> effects_;
    std::vector<BattleEvent> events_;
    std::vector<WorldSound> sounds_;
    std::uint64_t audio_sequence_ = 0;
    std::vector<CombatText> combat_texts_;
    std::uint64_t text_sequence_ = 0;
    std::vector<Handle> deaths_;
    std::function<void(const ActorDamage &)> actor_damage_observer_;
    std::function<void(const Actor &,const PathFailureDetail &)> path_failure_observer_;
    std::function<void(const Projectile &, ProjectileOutcome)> flight_observer_;
    std::function<void(const Actor &, int)> match_death_handler_;
    std::function<void(const PropDamage &)> prop_damage_observer_;
    struct Habitat {
        const UnitDef *unit;
        h3::Vec home;
        double yaw;
        int faction;
        Handle body{};
        std::optional<std::uint64_t> born{};
        std::uint64_t next_spawn = 0, next_move = 0;
        unsigned post = 0;
    };
    void step_animals();
    bool spawn_animal(Habitat &site);
    void move_small_animal(Actor &actor, const Habitat &site);
    void schedule_animal_respawn(const Actor &actor);
    std::optional<h3::Vec> animal_footing(h3::Vec desired, const UnitDef &unit) const;
    h3::Vec animal_landing(h3::Vec from) const;
    std::vector<Habitat> habitats_;
    std::vector<WorldObject> objects_;
    std::vector<std::size_t> ground_effect_props_;
    GroundEffectId next_ground_effect_id_ = 1;
    std::vector<Outpost> outposts_;
    std::vector<BuildingAmenity> amenities_;
    std::vector<std::array<double, 2>> castle_footprints_;
    std::vector<Corpse> corpses_;
    std::vector<ProjectileRemnant> remnants_;
    std::vector<HealingLink> healing_links_;
    std::vector<std::vector<TeamMessage>> team_chat_;
    std::function<void(int, const TeamMessage &)> chat_observer_;
    std::string_view chat_map_;
    std::vector<ChatSite> chat_sites_;
    std::vector<std::vector<ChatSignal>> chat_signals_;
    std::vector<std::optional<ChatReading>> chat_readings_;
    std::map<RefId, ChatAgent> chat_agents_;
    bool chat_model_enabled_ = false;
    std::uint64_t chat_sequence_ = 0;
    std::vector<GroundRune> runes_;
    struct ConsecratedGround {
        RuneSite site;
        Handle caster;
        GroundEffectId instance;
        double expires, next_pulse, radius, damage;
        combat_ai::Credit credit;
        std::string_view ability_id{};
        DamageType damage_type = DamageType::Arcane;
        double period = 1.;
    };
    std::vector<ConsecratedGround> consecrations_;
    std::map<std::string, std::unique_ptr<CombatScriptVm>, std::less<>> combat_scripts_;
    std::string combat_content_error_;
    std::vector<Handle> active_aegis_;
    std::vector<const WorldObject *> scene_objects_;
    StructureIndex structures_;
    struct IndoorPlacement {
        const WorldObject *object;
        std::span<const VisualRecipe::Interior> volumes;
        double distance_limit;
    };
    std::vector<IndoorPlacement> indoor_placements_;
    std::uint64_t geometry_revision_ = 1;
    mutable QueryStats queries_;
    struct NavMask {
        struct Edge {
            double length, base_length;
            int node;
            // One adjacency record owns each directed pair's admission.
            signed char validity = -1;
            // Both native endpoints are immutable after positive admission.
            bool length_verified = false;
            Edge(int destination, double distance) : length(distance), base_length(distance), node(destination) {}
        };
        struct Connector {
            h3::Vec point;
            int component;
            bool outgoing, broad;
            std::vector<std::pair<double, int>> linked;
        };
        std::vector<signed char> nodes;
        std::vector<h3::Vec> points;
        std::vector<std::vector<Edge>> links;
        route_field::Guide guide;
        route_field::Corridors corridors;
        std::map<std::pair<int, int>, std::vector<int>> buckets;
        std::vector<Connector> advice_connectors;
        std::size_t next_advice_connector = 0;
        std::vector<std::vector<std::uint64_t>> closed_reachable_sets;
        std::size_t next_closed_set = 0;
        bool built_during_ruin = false;
    };
    struct RouteBudget {
        unsigned edges = limits::route_edges_per_tick, sweeps = limits::route_sweep_work_per_tick;
    };
    struct RouteSearch {
        using Entry = std::pair<double, int>;
        struct Frontier {
            double score{};
            int node{}, from = -1;
            unsigned edge{}, order{};
            // Retain the original cost/node tie break. A pending physical
            // check can have several offers for the same node.
            bool operator>(const Frontier &other) const {
                if (score != other.score) return score > other.score;
                if (node != other.node) return node > other.node;
                return order > other.order;
            }
        };
        struct Connector {
            std::vector<Entry> choices, linked;
            std::size_t next = 0;
            unsigned band = 0, directions = 0;
            bool choices_prepared = false;
        };
        Handle actor;
        h3::Vec from, to;
        double radius;
        int component;
        Connector starts, finishes;
        std::vector<double> costs, goal_distances;
        std::vector<unsigned char> expanded;
        std::vector<int> parents;
        std::priority_queue<Frontier, std::vector<Frontier>, std::greater<Frontier>> open;
        unsigned offer_order = 0;
        int expanding = -1;
        std::size_t next_edge = 0;
        std::vector<int> candidate_path;
        std::size_t validation_edge = 1;
        std::size_t joined_edges = 0;
        unsigned rejected_paths = 0;
        bool candidate_blocked = false;
        bool connectors_prepared = false, search_prepared = false, broad_connectors = false;
        bool advisory = false;
        std::string failure;
        Handle pursuit;
        NavigationSearchDetail detail;
        RouteSearch(Handle actor, h3::Vec from, h3::Vec to, double radius, int component)
            : actor(actor), from(from), to(to), radius(radius), component(component) {}
    };
    NavMask &navigation_graph(double radius);
    std::optional<std::vector<int>> object_path(RouteSearch &search, RouteBudget *budget = nullptr);
    unsigned route_sweep_work(double distance) const;
    void finish_route(Actor &actor, RouteSearch &search, std::vector<int> result);
    void service_combat_terrain_routes(RouteBudget &remaining);
    std::map<double, NavMask> navigation_;
    route_field::Stats route_fields_;
    std::deque<Handle> route_queue_;
    std::deque<RouteSearch> search_queue_;
    std::optional<RouteSearch> active_route_;
    struct TerrainRouteJob { RouteSearch search; std::uint64_t request_tick; };
    std::deque<std::pair<Handle, std::uint64_t>> terrain_route_queue_;
    std::optional<TerrainRouteJob> terrain_route_;
    struct TerrainRouteAdvice {
        h3::Vec from;
        double radius;
        int component;
        CombatTerrainReply reply;
    };
    std::vector<TerrainRouteAdvice> terrain_route_advice_;
    std::size_t next_terrain_route_advice_ = 0;
    std::uint64_t combat_map_id_ = 0, combat_mode_id_ = 0;
    AutonomousObserve autonomous_observe_;
    AutonomousTeacher autonomous_teacher_;
    AutonomousUse autonomous_use_;
    std::unordered_map<RefId, AutonomousScene> autonomous_scenes_;
    AutonomousObjectiveStats autonomous_objective_stats_;
    AutonomousContext autonomous_match_context_;
    void refresh_autonomous_scene(Handle pilot, const Actor &body, AutonomousScene &scene);
    void forget_autonomous_scene(RefId pilot);
    unsigned terrain_probes_this_tick_ = 0;
    std::vector<PathFailureDetail> path_failure_details_;
    std::map<std::string, std::unique_ptr<LuaPolicy>> policies_;
    combat_ai::Learner *combat_ai_ = nullptr;
    void attach_combat_ai_impl(const FactionLearners &learners, const combat_ai::FactionModes &modes, bool configure);
    FactionLearners combat_faction_learners_{};
    std::vector<combat_ai::Learner *> combat_active_learners_, combat_learner_history_;
    std::unique_ptr<CombatDrill> combat_drill_;
    mutable TerrainSightBatch terrain_sight_batch_;
    std::vector<TerrainRay> friendly_sight_;
    std::unique_ptr<ArenaMatch> arena_match_;
    SpawnPauses spawn_pauses_{};
    SpawnRosters spawn_rosters_;
    std::array<double, max_factions> reinforcement_weights_{};
    struct CombatRewardReceiver {
        struct Receipt { combat_ai::Credit credit; std::uint64_t tick = 0; double amount = 0; };
        struct Assist { combat_ai::Credit credit; std::uint64_t tick = 0; double damage = 0; int faction = -1; };
        Handle target;
        Receipt damage, healing, lethal;
        std::array<Assist, 4> assists{};
        double damage_budget = 0, heal_budget = 0;
        std::uint64_t damage_tick = 0, heal_tick = 0;
    };
    CombatRewardReceiver &reward_receiver(Handle target);
    const CombatRewardReceiver *reward_receiver(Handle target) const;
    std::unordered_map<RefId, CombatRewardReceiver> combat_rewards_;
    bool combat_relief_managed_ = false;
    bool battleground_stealth_ = false;
    struct CombatSightContact {
        h3::Vec observer_position, target_position;
        h3::Vec last_clear_position;
        std::uint64_t checked = 0, requested = 0, retry = 0, geometry_revision = 0, gpu_tick = 0;
        std::uint64_t last_clear_tick = 0;
        int last_clear_faction = -1;
        combat_ai::SightVerdict sight = combat_ai::SightVerdict::Uncertain;
        combat_ai::SightVerdict gpu_sight = combat_ai::SightVerdict::Uncertain;
        bool observer_sneaking = false, target_sneaking = false;
    };
    struct CombatObserver {
        Actor *actor;
        Handle pilot{};
        unsigned model;
        const combat_ai::Profile *profile;
        double reach;
        bool prepared;
        std::optional<CombatProjectile> threat;
        CombatNeighbors neighbors;
        std::size_t friendly_begin = 0, friendly_count = 0;
    };
    // The first scheduled tick also selects the cache bucket for the pair.
    std::array<std::unordered_map<std::uint64_t, CombatSightContact>, combat_ai::sight_refresh_ticks> combat_sight_;
    std::vector<CombatObserver> combat_observers_;
    std::vector<combat_ai::SightNode> sight_nodes_;
    std::vector<combat_ai::SightRay> sight_rays_;
    std::vector<CombatSightContact *> sight_requests_;
    std::vector<combat_ai::SightVerdict> sight_results_;
    std::array<Handle, limits::actors> sight_chest_actors_{};
    std::array<h3::Vec, limits::actors> sight_chests_{};
    std::uint64_t sight_revision_ = 0;
    std::size_t combat_observer_count_ = 0;
    unsigned sight_refreshes_this_tick_ = 0;
    std::array<unsigned, static_cast<unsigned>(CombatProbe::Count)> cover_rays_this_tick_{};
    unsigned requested_cover_steps_this_tick_ = 0;
    bool sight_scene_fits_ = true, sight_prepared_ = false, sight_pending_ = false;
    SightTable sight_table_;
    combat_ai::SightStats sight_stats_;
    std::vector<std::string> errors_;
    WorldStats stats_;
    Handle possessed_;
    std::optional<h3::Vec> player_noclip_start_;
    PlayerIntent input_;
    bool mount_requested_ = false, mount_primary_latched_ = false, mount_secondary_latched_ = false;
    std::function<bool(Handle)> mount_admission_;
    bool primary_pressed_ = false, secondary_pressed_ = false, primary_released_ = false, secondary_released_ = false;
    bool rune_placing_ = false;
    std::uint64_t attack_buffer_until_ = 0;
    std::optional<SiegeAim> siege_aim_;
    std::optional<RunePreview> rune_aim_;
    WeaponAim weapon_aim_;
    Handle mend_aim_, ward_aim_;
    std::optional<h3::Vec> judgment_aim_;
    std::uint32_t rng_, next_squad_ = 1;
    std::size_t lua_plans_ = 0;
    unsigned patrol_route_budget_ = 2;
    unsigned steering_check_budget_ = 8;
    double reinforce_clock_ = 0;
    bool limit_population_per_team_ = false;
    unsigned reinforcement_slots_ = 0, reinforcement_team_ = 0;
    std::vector<std::uint64_t> reinforcement_retry_;
    bool plans_invalid_ = true;
    bool fast_forward_ = false;
    bool player_session_ = false;
    std::string player_base_;
    Handle player_spawn_{};
    int player_faction_ = 0;
    double respawn_at_ = 0;
    std::optional<std::array<std::uint64_t, 2>> match_respawn_wave_;
    bool match_respawn_enabled_ = true;
    void prepare_actor_controls(Actor &actor);
    void apply_actor_controls(Actor &actor);
    std::shared_ptr<ActorControlSource> control_source_;
    std::unordered_map<RefId, ActorControls> control_inputs_;
};
} // namespace curved
