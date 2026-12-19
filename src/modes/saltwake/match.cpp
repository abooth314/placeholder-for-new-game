#include "modes/saltwake/match.hpp"
#include "modes/saltwake/vehicle_scale.hpp"
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace curved::saltwake {
Match::Match(const Catalog &c,const Battlefield &f,Rules rules,SpawnRosters rosters)
    :field_(f),rules_(prepared_rules(c, rules)),world_(c,f.terrain,false,teams*(fighters+1+ship_cannons+2+ground_vehicles+3),
        std::span(f.props),false,std::move(rosters),fighters+1+ship_cannons+2+ground_vehicles+3) {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    if(!rules_.preparation||!rules_.opening||!rules_.capture||!rules_.resource_period||!rules_.resurrection_wave||
       rules_.target<=0||rules_.population_cap==0||rules_.population_cap>fighters||rules_.gate_health<=0)throw std::invalid_argument("Invalid Isle of Conquest rules");
    policy_.bind(c, session);policy_.parameter("target", rules_.target);
    world_.reinforce_rate=0;world_.combat=false;world_.enable_battleground_stealth();world_.set_combat_battlefield(session);
    world_.set_autonomous_object_handlers(
        [this](Handle pilot,Handle body,auto &objects){observe_autonomous(pilot,body,objects);},
        [this](Handle pilot,Handle body,auto id,auto credit){return interact_object(pilot,body,id,credit);},
        [this](Handle pilot){
            const auto *actor=world_.inspect(pilot);
            if(!actor||actor->faction<0||actor->faction>=int(teams))return AutonomousMatchContext{};
            return AutonomousMatchContext{.team_score=float(scores_[actor->faction]),.opposing_score=float(scores_[1-actor->faction]),
                .score_limit=float(rules_.target),.carrying=carrying(pilot)};
        });
    world_.observe_actor_damage([this](const ActorDamage &d){
        if(d.applied>0)damage_[d.victim.ref]=now();
        if(training_damage_observer_)training_damage_observer_(d);
    });
    world_.set_mount_admission([this](Handle h){
        if(phase_!=Phase::Battle||carrying(h))return false;
        for(const auto &n:nodes_)if(n.channel&&n.channel->actor==h)return false;
        for(const auto &b:bombs_)if(b.disarming&&b.disarming->actor==h)return false;
        return true;
    });
    std::vector<ChatSite> sites;
    for(unsigned i=0;i<NodeCount;++i)sites.push_back({node_plan[i].role,f.nodes[i].flag,std::string(site_name(i))});
    world_.set_team_chat_map("isleofconquest",std::move(sites));scores_.fill(rules_.target);
    for(unsigned team=0;team<teams;++team) {
        nodes_[WestGrave+team].owner=int(team);
        for(unsigned g=0;g<gate_count;++g) {
            auto &gate=gates_[team][g];gate.body=prop(f.keeps[team].gates[g].art[0]);gate.health=rules_.gate_health;
            if(!world_.configure_prop_health(gate.body,rules_.gate_health))throw std::runtime_error("Gate health admission failed");
        }
        const auto command_point=world_.walking_surface(f.keeps[team].commander,f.keeps[team].commander,
            c.units.at("saltwake:commander").radius).value_or(f.keeps[team].commander);
        commanders_[team]=world_.spawn("saltwake:commander",team,command_point,f.keeps[team].hq_yaw,ActorRole::Npc);
        if(!commanders_[team])throw std::runtime_error("Commander spawn failed");
        world_.set_value(commanders_[team],Value::MaxHealth,rules_.commander_health);
        world_.set_actor_value(commanders_[team],Value::HealthCurrent,rules_.commander_health);
        world_.set_god(commanders_[team],true);
        world_.set_tactical_order(commanders_[team],f.keeps[team].commander,8.,15.,true);
        for(unsigned slot=0;slot<rules_.population_cap;++slot) {
            roster_[team][slot].role=slot%roles.size();
            if(!deploy(team,slot,false))throw std::runtime_error("Roster spawn failed: "+std::to_string(team)+":"+std::to_string(slot));
        }
        for(unsigned station=0;station<ship_cannons+2;++station) {
            const bool deck=station>=2;const auto ship=f.ship_pose(team,0);
            const auto p=deck?f.authored_local(ship.point,ship.yaw,-5.9,ship_deck(team)+.01,station==2?3.5:12.5):f.keeps[team].cannon[station];
            const auto id=std::string("saltwake:")+arsenal[deck?ShipCannon:KeepCannon].asset;
            cannons_[team][station]=world_.spawn(id,team,p,deck?ship.yaw-std::numbers::pi/2:f.keeps[team].yaw,ActorRole::Npc);
            if(cannons_[team][station]) {
                world_.configure_vehicle(cannons_[team][station]);
                if(deck&&!world_.attach_actor(cannons_[team][station],prop(f.ships[team]),
                    {-5.9*world_scale,(ship_deck(team)+.01)*world_scale,(station==2?3.5:12.5)*world_scale},-std::numbers::pi/2))
                    throw std::runtime_error("Gunship cannon attachment failed");
            }
        }
    }
}
Match::~Match() {
    for(auto &node:nodes_) {
        if(node.channel)world_.release_objective_credit(node.channel->credit);
        world_.release_objective_credit(node.claim_credit);
    }
    for(auto &bomb:bombs_) {
        world_.release_objective_credit(bomb.credit);
        if(bomb.disarming)world_.release_objective_credit(bomb.disarming->credit);
    }
}
void Match::show(std::size_t i,bool enabled){world_.set_prop_enabled(prop(i),enabled);}
bool Match::near(Handle body,h3::Vec p,double r)const {
    const auto *a=world_.inspect(body);return a&&field_.terrain.space().dist(a->position,p)<=r;
}
bool Match::deploy(unsigned team,unsigned slot,bool wave) {
    auto &entry=roster_[team][slot];auto role=world_.allowed_spawn_role(team,roles,entry.role,slot);if(!role)return false;
    auto point=field_.start_slot(team,slot);
    if(wave) {
        const int site=respawn_site(team,entry.last);const auto home=site>=0?field_.nodes[site].grave:field_.keeps[team].fallback;
        point=field_.terrain.surface(field_.local(home,0,(int(slot%8)-3.5)*1.7,0,(slot/8)*1.75));
    }
    if(const auto supported=world_.walking_surface(point,point,world_.catalog().units.at(roles[*role]).radius))point=*supported;
    const auto body=world_.spawn(roles[*role],team,point,field_.keeps[team].yaw);
    if(!body)return false;entry.body=body;entry.role=*role;entry.pending=false;entry.last=world_.inspect(body)->position;
    if(wave){++stats_.respawns;if(player_team_==int(team)&&player_slot_==slot)world_.possess(body);}return true;
}
bool Match::possess(Handle h) {
    if(phase_==Phase::Complete)return false;
    for(unsigned t=0;t<teams;++t)for(unsigned i=0;i<rules_.population_cap;++i)
        if(roster_[t][i].body==h&&world_.possess(h)) {player_team_=int(t);player_slot_=i;prepare();return true;}
    return false;
}
bool Match::join(int team,std::size_t role) {
    if(team<0||team>=int(teams)||role>=roles.size())return false;
    for(unsigned i=0;i<rules_.population_cap;++i)if(roster_[team][i].role==role&&possess(roster_[team][i].body))return true;return false;
}
void Match::watch(){world_.end_player_session();player_team_=-1;prepare();}
void Match::prepare(){if(phase_!=Phase::Deployment)return;phase_=Phase::Preparation;start_at_=now()+rules_.preparation;
    for(const auto &team:roster_)for(const auto &r:team)if(const auto *a=world_.inspect(r.body))world_.set_tactical_order(r.body,a->position,0,0,true);}
void Match::open(){phase_=Phase::Battle;world_.combat=true;score_at_=now()+rules_.resource_period;wave_at_=now()+rules_.resurrection_wave;
    for(const auto &k:field_.keeps)show(k.preparation,false);events_.push_back({Cue::Start});order_bots();
    policy_.pump(now(), [this](const auto &event) { policy_event(event); });}
double Match::countdown()const{return phase_==Phase::Preparation?double(start_at_-std::min(start_at_,now()))*limits::step:0.;}
double Match::respawn_remaining()const{return player_team_>=0&&!world_.possessed()?double(wave_at_-std::min(wave_at_,now()))*limits::step:0.;}
int Match::active_owner(unsigned i)const{return nodes_[i].claim<0?nodes_[i].owner:-1;}
int Match::resource_count(int team)const{return (active_owner(Quarry)==team)+(active_owner(Refinery)==team);}
bool Match::keep_open(unsigned t)const{for(const auto &g:gates_[t])if(g.breached)return true;return false;}
std::optional<h3::Vec> Match::waiting_at() const {
    if (player_team_ < 0 || world_.possessed()) return {};
    const int site = respawn_site(player_team_, roster_[player_team_][player_slot_].last);
    return site >= 0 ? field_.nodes[site].grave : field_.keeps[player_team_].fallback;
}

int Match::respawn_site(int team,h3::Vec from)const {
    double best=std::numeric_limits<double>::infinity();int found=-1;
    for(unsigned i=0;i<NodeCount;++i)if(node_plan[i].resurrection&&active_owner(i)==team) {
        const double d=field_.terrain.space().dist(from,field_.nodes[i].grave);if(d<best){best=d;found=int(i);}}
    return found;
}
bool Match::carrying(Handle body)const{return std::ranges::any_of(carried_,[&](const auto &b){return b.actor==body;});}
bool Match::channel_valid(const Channel &ch)const {
    const auto *a=world_.inspect(ch.actor);const auto d=damage_.find(ch.actor.ref);
    return a&&!a->vehicle&&!a->boardable&&!a->airborne&&!a->step_target&&!a->mount.traveling()&&field_.terrain.space().dist(a->position,ch.start)<.65&&
        !a->action_disabled(world_.time())&&(d==damage_.end()||d->second<=ch.damage_stamp);
}
void Match::complete_interaction(unsigned i) {
    auto &n=nodes_[i];const auto h=n.channel->actor;const int team=world_.inspect(h)->faction;
    const auto credit=n.channel->credit;n.channel.reset();
    world_.release_objective_credit(n.claim_credit);n.claim_credit={};
    if(n.owner==team&&n.claim>=0) {n.claim=-1;n.finishes=0;world_.reward_objective(credit,.65f);world_.release_objective_credit(credit);++stats_.defenses_by_team[team];events_.push_back({Cue::Taken,team,int(i)});}
    else {n.claim=team;n.finishes=now()+rules_.capture;n.claim_credit=credit;world_.reward_objective(credit,.25f);++stats_.assaults;++stats_.assaults_by_team[team];events_.push_back({Cue::Assault,team,int(i)});}
    world_.set_prop_faction(prop(field_.nodes[i].mast),team);
}
void Match::update_nodes() {
    for(unsigned i=0;i<NodeCount;++i) {
        auto &n=nodes_[i];
        if(n.channel) {if(!channel_valid(*n.channel)){world_.release_objective_credit(n.channel->credit);n.channel.reset();++stats_.interrupts;}
            else if(now()>=n.channel->finishes)complete_interaction(i);}
        if(n.claim>=0&&now()>=n.finishes) {
            n.owner=n.claim;n.claim=-1;world_.reward_objective(n.claim_credit,1.f);world_.release_objective_credit(n.claim_credit);n.claim_credit={};++stats_.captures;++stats_.captures_by_team[n.owner];world_.set_prop_faction(prop(field_.nodes[i].mast),n.owner);
            if(i==Workshop)workshop_since_[n.owner]=now();events_.push_back({Cue::Taken,n.owner,int(i)});
        }
    }
}
void Match::penalty(int team,int count){if(!policy_event({"penalty",team,-1,unsigned(std::max(0,count))}))scores_[team]=std::max(0,scores_[team]-count);}
void Match::update_gates() {
    for(unsigned t=0;t<teams;++t)for(unsigned g=0;g<3;++g) {
        auto &gate=gates_[t][g];const auto info=world_.object(gate.body);if(!info)continue;gate.health=info->health;
        if(!gate.breached&&gate.health<=0) {
            gate.breached=true;++stats_.gates;penalty(int(t),rules_.gate_penalty);
            // The source Alliance gate loses its center span on destruction.
            // Replace the intact frame and its supports together so there is
            // no invisible wall-walk left hanging over the breach.
            show(field_.keeps[t].gates[g].frame,false);
            show(field_.keeps[t].gates[g].art[2],true);show(field_.keeps[t].barrier,false);
            world_.set_god(commanders_[t],false);events_.push_back({Cue::Gate,int(1-t),int(g)});
        }
    }
}
void Match::update_bombs() {
    std::erase_if(carried_,[&](const auto &b){return !world_.inspect(b.actor);});
    for(auto &b:bombs_) {
        if(b.disarming) {
            if(!channel_valid(*b.disarming)){world_.release_objective_credit(b.disarming->credit);b.disarming.reset();++stats_.interrupts;}
            else if(now()>=b.disarming->finishes){b.explodes=0;world_.reward_objective(b.disarming->credit,.6f);world_.release_objective_credit(b.disarming->credit);b.disarming.reset();++stats_.disarms;events_.push_back({Cue::Bomb,1-b.team});}
        }
        if(b.explodes&&now()>=b.explodes) {
            world_.damage_prop(b.gate,b.heavy?tuning("heavy_bomb_damage",400.):tuning("bomb_damage",180.),b.team,b.credit,b.source);++stats_.bombs;
            for(const auto h:world_.actors())if(const auto *a=world_.inspect(h);a&&world_.relation(b.team,a->faction)==-1&&near(h,b.point,tuning("bomb_radius",3.8)))world_.damage_actor(h,tuning("bomb_actor_damage",90.),b.team,b.point);
            b.explodes=0;events_.push_back({Cue::Bomb,b.team});
        }
    }
    std::erase_if(bombs_,[this](const auto &b){
        if(b.explodes)return false;
        world_.release_objective_credit(b.credit);
        if(b.disarming)world_.release_objective_credit(b.disarming->credit);
        return true;
    });
    for(unsigned i=0;i<supplies_.size();++i)show(field_.supplies[i].prop,now()>=supplies_[i]);
}
void Match::update_vehicles() {
    for(unsigned i=0;i<ground_vehicles;++i) {
        auto &v=vehicles_[i];const int owner=active_owner(i<5?Workshop:Docks);
        if(const auto *a=world_.inspect(v.body)) {
            world_.add_modifier(v.body,{"saltwake:extraction",Value::DamageMultiplier,0.,1.+.15*resource_count(a->faction),0});
            if(a->faction!=owner&&!a->driver){world_.withdraw_actor(v.body);v.body={};v.ready=now();}
            else continue;
        } else if(v.body){v.body={};v.ready=now()+rules_.vehicle_respawn;}
        if(owner<0||now()<v.ready||(i==4&&now()<workshop_since_[owner]+rules_.assembly))continue;
        const auto id=std::string("saltwake:")+arsenal[ground_kind[i]].asset;
        v.body=world_.spawn(id,owner,field_.vehicle_pads[i],i==4?workshop_heading-std::numbers::pi/2:0.,ActorRole::Npc);v.team=owner;
        if(v.body) {
            world_.configure_vehicle(v.body,ground_kind[i]==Catapult);
            if(ground_kind[i]==SiegeEngine) {
                constexpr double s=vehicle_art_scale[SiegeEngine];
                constexpr std::array<std::array<double,3>,3> offsets{{{-1.05*s,1.40*s,-.7*s},{1.05*s,1.40*s,-.7*s},{0,1.68*s,-.35*s}}};
                for(unsigned seat=0;seat<engine_stations_.size();++seat) {
                    const auto p=field_.local(world_.inspect(v.body)->position,0,offsets[seat][0],offsets[seat][1],offsets[seat][2]);
                    const auto h=world_.spawn("saltwake:engine_turret",owner,p,0,ActorRole::Npc);
                    if(h&&world_.configure_vehicle(h)&&world_.attach_actor(h,v.body,offsets[seat]))engine_stations_[seat]=h;
                    else if(h)world_.withdraw_actor(h);
                }
            }
        }
    }
    const double elapsed=ship_time();
    for(unsigned t=0;t<teams;++t) {
        const auto pose=field_.ship_pose(t,elapsed);
        world_.set_prop_pose(prop(field_.ships[t]),pose.point,pose.yaw);
        const auto parts=ship_art_parts(t);
        for(unsigned i=0;i<parts.size();++i) {
            const auto &offset=parts[i].offset;const auto p=field_.authored_local(pose.point,pose.yaw,offset[0],offset[1],offset[2]);
            world_.set_prop_pose(prop(field_.ship_details[t][i]),p,field_.terrain.space().transport_yaw(pose.point,p,pose.yaw+parts[i].yaw));
        }
    }
}
std::string Match::prompt(Handle body)const {
    const auto *a=world_.inspect(body);if(!a||phase_!=Phase::Battle)return {};
    if(a->boardable&&a->driver)return a->vehicle_launcher?"Launch with landing harness":"Exit vehicle";
    for(unsigned i=0;i<NodeCount;++i)if(near(body,field_.nodes[i].flag,3.)&&(i<WestGrave||keep_open(i-WestGrave)))return "Assault or defend banner";
    if(carrying(body))return "Plant Seaforium beside an enemy gate";
    for(const auto &b:bombs_)if(b.team!=a->faction&&near(body,b.point,3.))return "Disarm Seaforium";
    for(const auto &v:vehicles_)if(const auto *r=world_.inspect(v.body);r&&!r->driver&&r->faction==a->faction&&
        near(body,r->position,4.+world_.catalog().units.at(r->base).radius))return "Board siege vehicle";
    return "Interact: supplies, portals, cannons";
}
bool Match::interact(Handle body) {
    const auto *a=world_.inspect(body);if(!a||phase_!=Phase::Battle)return false;const int team=a->faction;
    if(a->boardable&&a->driver) {
        if(a->vehicle_launcher){if(!world_.launch_vehicle_passenger(body))return false;++stats_.launches;return true;}
        return world_.leave_vehicle(a->driver);
    }
    if(a->vehicle||a->boardable)return false;
    for(auto &b:bombs_)if(b.team!=team&&near(body,b.point,3.)) {
        if(b.disarming&&b.disarming->actor!=body)return false;
        if(b.disarming)world_.release_objective_credit(b.disarming->credit);
        if(a->mount.traveling())world_.use_mount(body);
        b.disarming=Channel{body,a->position,now(),now()+rules_.disarm,damage_[body.ref],0,-1,world_.retain_objective_credit(world_.objective_credit(body))};return true;
    }
    for(unsigned i=0;i<NodeCount;++i)if(near(body,field_.nodes[i].flag,3.)&&(i<WestGrave||keep_open(i-WestGrave))) {
        auto &n=nodes_[i];if((n.owner==team&&n.claim<0)||n.claim==team||n.channel)return false;
        if(a->mount.traveling())world_.use_mount(body);
        if(world_.inspect(body)->mount.phase!=MountPhase::Foot)return false;
        n.channel=Channel{body,a->position,now(),now()+rules_.opening,damage_[body.ref],0,int(i),world_.retain_objective_credit(world_.objective_credit(body))};return true;
    }
    if(const auto it=std::ranges::find(carried_,body,&Carried::actor);it!=carried_.end()) {
        for(const auto &gate:gates_[1-team])if(!gate.breached) {
            const auto info=world_.object(gate.body);if(info&&near(body,info->position,5.)) {
                bombs_.push_back({a->position,gate.body,team,it->heavy,now()+rules_.bomb_fuse,{},++next_bomb_id_,world_.retain_objective_credit(world_.objective_credit(body)),body.ref});carried_.erase(it);events_.push_back({Cue::Bomb,team});return true;
            }
        }
    }
    for(unsigned i=0;i<supplies_.size();++i)if(now()>=supplies_[i]&&near(body,field_.supplies[i].point,2.5)&&!carrying(body)) {
        if(field_.supplies[i].keep==team)continue;
        carried_.push_back({body,i>=3});supplies_[i]=now()+rules_.supply_respawn;show(field_.supplies[i].prop,false);
        ++stats_.pickups;++stats_.pickups_by_team[team];events_.push_back({Cue::Supply,team,int(i)});return true;
    }
    for(const auto &v:vehicles_)if(world_.board_vehicle(body,v.body)){++stats_.boardings;++stats_.boardings_by_team[team];events_.push_back({Cue::Board,team});return true;}
    for(const auto &row:cannons_)for(const auto h:row)if(world_.board_vehicle(body,h)){++stats_.boardings;++stats_.boardings_by_team[team];return true;}
    for(const auto h:engine_stations_)if(world_.board_vehicle(body,h)){++stats_.boardings;++stats_.boardings_by_team[team];return true;}
    const auto &keep=field_.keeps[team];
    if(near(body,keep.sally_in,3.))return world_.teleport(body,keep.sally_out);
    if(near(body,keep.sally_out,3.))return world_.teleport(body,keep.sally_in);
    if(active_owner(Hangar)==team&&(near(body,field_.nodes[Hangar].flag,4.)||near(body,field_.boarding_post,4.))) {
        const auto ship=field_.ship_pose(team,ship_time());
        return world_.teleport(body,field_.authored_local(ship.point,ship.yaw,0,ship_deck(team),-1.8));
    }
    for(unsigned t=0;t<teams;++t) {
        const auto ship=field_.ship_pose(t,ship_time());const auto deck=field_.authored_local(ship.point,ship.yaw,0,ship_deck(t),0);
        if(near(body,deck,10.)) {
            const auto frame=field_.terrain.space().frame(a->position,a->yaw);
            return world_.launch_actor(body,frame.north*5.+frame.up*2.,true);
        }
    }
    return false;
}
void Match::finish(int winner){if(phase_==Phase::Complete)return;winner_=winner;phase_=Phase::Complete;world_.combat=false;world_.release();events_.push_back({Cue::Result,winner});}
bool Match::policy_event(const MatchProgramEvent &event) {
    if (policy_.complete())
        return true;
    MatchPolicySnapshot snapshot{{scores_[0], scores_[1]}, {rules_.target, rules_.target}};
    for (unsigned i = 0; i < NodeCount; ++i)
        snapshot.owners.push_back(active_owner(i));
    for (unsigned i = 0; i < teams; ++i)
        snapshot.observed["commander_dead_" + std::to_string(i)] = keep_open(i) && !world_.inspect(commanders_[i]);
    auto plan = policy_.plan(event, now(), snapshot);
    if (!plan)
        return false;
    std::copy(plan->scores.begin(), plan->scores.end(), scores_.begin());
    if (plan->state.complete)
        finish(plan->state.winner);
    policy_.commit(std::move(*plan));
    return true;
}
void Match::step() {
    LandscapeEvaluation landscape_scope(world_.terrain().recipe().layout ? world_.terrain().recipe().layout->landscape_content : nullptr);
    events_.clear();if(phase_==Phase::Deployment||phase_==Phase::Complete)return;
    world_.step();
    if(phase_==Phase::Preparation){if(now()>=start_at_)open();return;}
    policy_.pump(now(), [this](const auto &event) { policy_event(event); });
    if(phase_==Phase::Complete)return;
    update_nodes();update_bombs();update_gates();update_vehicles();
    std::array<bool,teams> lost_commander{};
    for(unsigned t=0;t<teams;++t) {
        lost_commander[t]=keep_open(t)&&!world_.inspect(commanders_[t]);
        for(unsigned i=0;i<rules_.population_cap;++i) {
            auto &r=roster_[t][i];if(const auto *a=world_.inspect(r.body)) {
                r.last=a->position;if(!r.departed&&field_.terrain.space().dist(r.last,field_.keeps[t].anchor)>43.){r.departed=true;++stats_.departed[t];}
            } else if(!r.pending){r.pending=true;penalty(int(t),1);++stats_.deaths[t];damage_.erase(r.body.ref);}
        }
    }
    if(!policy_event({"result"})) {
        if(lost_commander[0]||lost_commander[1]){finish(lost_commander[0]==lost_commander[1]?-1:lost_commander[0]?1:0);return;}
        if(scores_[0]==0||scores_[1]==0){finish(scores_[0]==scores_[1]?-1:scores_[0]?0:1);return;}
    }
    if(phase_==Phase::Complete)return;
    if(now()>=wave_at_){wave_at_+=rules_.resurrection_wave;for(unsigned t=0;t<teams;++t)for(unsigned i=0;i<rules_.population_cap;++i)if(roster_[t][i].pending)deploy(t,i,true);}
    if(now()>=score_at_){score_at_+=rules_.resource_period;++stats_.resource_ticks;
        for(int t=0;t<int(teams);++t){const auto award=unsigned(rules_.resource_award*resource_count(t));
            if(!policy_event({"income",t,-1,award}))scores_[t]=std::min(rules_.target,scores_[t]+int(award));}}
    if(now()%30==0)order_bots();
}
} // namespace curved::saltwake
