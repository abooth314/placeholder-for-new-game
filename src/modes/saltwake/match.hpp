#pragma once
#include "modes/saltwake/battlefield.hpp"
#include "modes/saltwake/arsenal.hpp"
#include "modes/saltwake/rules.hpp"
#include "sim/world.hpp"
#include "modes/policy_bridge.hpp"
namespace curved::saltwake {
inline constexpr auto session_id=session;
inline constexpr std::array roles{"core:swordsman","core:archer","core:cleric","core:oathkeeper","core:arcanist","core:infiltrator"};
enum class Phase { Deployment,Preparation,Battle,Complete };
enum class Cue { Countdown,Start,Assault,Taken,Gate,Bomb,Board,Supply,Result };
struct ModeEvent { Cue cue;int team=-1,site=-1,points=0; };
struct Channel { Handle actor;h3::Vec start;Tick began,finishes,damage_stamp;int action=0,target=-1;combat_ai::Credit credit{}; };
struct Node { int owner=-1,claim=-1;Tick finishes=0;std::optional<Channel> channel;combat_ai::Credit claim_credit{}; };
struct Gate { Handle body;double health=0;bool breached=false; };
struct Bomb { h3::Vec point;Handle gate;int team;bool heavy;Tick explodes;std::optional<Channel> disarming;std::uint64_t serial=0;combat_ai::Credit credit{};RefId source=0; };
struct Vehicle { Handle body;int team=-1;Tick ready=0; };
struct MatchStats {
    unsigned captures=0,assaults=0,interrupts=0,respawns=0,pickups=0,gates=0,bombs=0,disarms=0,boardings=0,launches=0,resource_ticks=0;
    std::array<unsigned,teams> departed{},deaths{};
    std::array<unsigned,teams> captures_by_team{},assaults_by_team{},defenses_by_team{},pickups_by_team{},boardings_by_team{};
};
class Match {
public:
    std::string_view site_name(std::size_t index) const {
        return index < node_plan.size() ? match_label(world_.catalog(), "saltwake:strait", "site_" + std::to_string(index), node_plan[index].name) : "Objective";
    }
    Match(const Catalog &,const Battlefield &,Rules={},SpawnRosters={});
    ~Match();
    bool join(int team,std::size_t role);bool possess(Handle);void watch();void step();bool interact(Handle);
    bool interact_object(Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit decision = {});
    std::string prompt(Handle) const;
    World &world(){return world_;}const World &world()const{return world_;}
    const Rules &rules()const{return rules_;}Phase phase()const{return phase_;}int winner()const{return winner_;}
    const std::string &policy_error() const { return policy_.error(); }
    int player_team()const{return player_team_;}Tick now()const{return world_.stats().ticks;}
    double ship_time()const{return phase_==Phase::Deployment||phase_==Phase::Preparation?0.:double(now()-start_at_)*limits::step;}
    double countdown()const;double respawn_remaining()const;
    std::optional<h3::Vec> waiting_at() const;
    const auto &scores()const{return scores_;}const auto &nodes()const{return nodes_;}
    const auto &gates()const{return gates_;}const auto &bombs()const{return bombs_;}
    const auto &vehicles()const{return vehicles_;}const auto &stats()const{return stats_;}
    const auto &events()const{return events_;}Handle commander(unsigned team)const{return commanders_.at(team);}
    Handle fighter(unsigned team,unsigned slot)const{return roster_.at(team).at(slot).body;}
    int respawn_site(int team,h3::Vec from)const;int resource_count(int team)const;
    bool carrying(Handle body)const;bool keep_open(unsigned team)const;
private:
    friend class TrainingSetup;
    double tuning(std::string_view key, double fallback) const { return match_number(world_.catalog(), session, key, fallback); }
    struct Fighter { Handle body;std::size_t role=0;h3::Vec last{};bool pending=false,departed=false; };
    struct Carried { Handle actor;bool heavy; };
    bool deploy(unsigned team,unsigned slot,bool wave);void prepare();void open();void finish(int);
    void update_nodes();void update_gates();void update_bombs();void update_vehicles();void order_bots();
    bool channel_valid(const Channel &)const;void complete_interaction(unsigned);
    void observe_autonomous(Handle pilot, Handle body, std::vector<AutonomousObject> &) const;
    bool autonomous_touch(Handle, h3::Vec, double, Handle ignore = {}) const;
    void show(std::size_t,bool);Handle prop(std::size_t i)const{return world_.objects().at(i).handle;}
    bool near(Handle,h3::Vec,double)const;void penalty(int,int);int active_owner(unsigned i)const;
    bool policy_event(const MatchProgramEvent &);
    const Battlefield &field_;Rules rules_;World world_;Phase phase_=Phase::Deployment;
    MatchPolicyBridge policy_;
    std::array<std::array<Fighter,fighters>,teams> roster_{};
    std::array<Node,NodeCount> nodes_{};std::array<std::array<Gate,gate_count>,teams> gates_{};
    std::array<Handle,teams> commanders_{};
    std::array<Vehicle,ground_vehicles> vehicles_{};std::array<std::array<Handle,ship_cannons+2>,teams> cannons_{};
    std::array<Handle,3> engine_stations_{};
    std::array<int,teams> scores_{};std::array<Tick,7> supplies_{};std::array<Tick,teams> workshop_since_{};
    std::vector<Carried> carried_;std::vector<Bomb> bombs_;std::vector<ModeEvent> events_;
    std::unordered_map<RefId,Tick> damage_;std::array<Tick,teams> offshore_at_{};
    Tick start_at_=0,score_at_=0,wave_at_=0;int player_team_=-1,winner_=-1;unsigned player_slot_=0;
    std::uint64_t next_bomb_id_=0;
    MatchStats stats_;
    std::function<void(const ActorDamage &)> training_damage_observer_;
};
} // namespace curved::saltwake
