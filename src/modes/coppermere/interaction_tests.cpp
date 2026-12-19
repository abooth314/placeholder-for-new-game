#include "modes/coppermere/match.hpp"
#include "ai/field_policy.hpp"
#include "content/bot_profiles.hpp"
#include <iostream>
#include <numbers>
#include <stdexcept>

using namespace curved;
using namespace curved::coppermere;
namespace {
unsigned checks=0;
void require(bool condition,const char *message) {
    ++checks;
    if(!condition)throw std::runtime_error(message);
}
void advance(Match &match,Tick ticks) {while(ticks--)match.step();}
void stump_contact(const Catalog &catalog,const Battlefield &field) {
    // A measured grounded Cleric from a real match. The stump is a solid
    // collider without an authored walk surface. Its tangent top rises by
    // less than a millimetre across the first lateral substep.
    const h3::Vec rest{1.196519584855014,0.0509846171816652,0.06358196038153377,-0.651933294184685};
    const auto &space=field.terrain.space();
    auto w=std::make_unique<World>(catalog,field.terrain,false,30,std::span(field.props),false);
    w->ai=w->combat=false;
    w->reinforce_rate=0;
    const auto body=w->spawn("core:cleric",0,field.starts[0].muster);
    require(body && w->possess(body),"Expected a controllable Cleric");
    const double radius=catalog.units.at("core:cleric").radius;
    for(unsigned i=0;i<8;++i) {
        require(w->relocate_actor(body,rest),"Cannot place airborne contact regression");
        w->player_intent({});
        for(int tick=0;tick<6;++tick)w->step();
        const auto *a=w->inspect(body);
        require(a && a->contact_support && !a->airborne && space.dist(rest,a->position)<.001,
                "Cleric should stand securely on the stump");
        const double yaw=i*std::numbers::pi/4.;
        PlayerIntent input;
        input.north=std::cos(yaw);input.east=std::sin(yaw);
        input.facing=true;input.facing_yaw=yaw;
        w->player_intent(input);
        const auto before=a->values.health();
        for(int tick=0;tick<18;++tick) {
            const auto from=a->position;
            w->step();a=w->inspect(body);
            require(a && space.dist(from,a->position)<.28 && a->values.health()==before,
                    "Walking off a short stump must be continuous and harmless");
        }
        const auto moved=space.dot(space.log(rest,a->position),space.frame(rest,yaw).north);
        std::cout<<"Stump direction "<<i<<" progress "<<moved<<" m\n";
        require(moved>.45,"Contact on a stump blocked a normal walking direction");
        require(!a->airborne && (a->contact_support || w->supported(a->position,radius)),
                "Leaving the stump lost support");
    }
}
}

int main(int argc,char **argv) try {
    require(argc==2,"Pass repository root");
    const std::filesystem::path root=argv[1];
    const auto catalog=load_catalog(root/"assets",{},root/"src/modes/coppermere/content","coppermere:field");
    LandscapeEvaluation scope(catalog.landscape_content);
    const Battlefield field(catalog);
    const auto &space=field.terrain.space();
    stump_contact(catalog,field);
    {
        // Follow the fieldmere Watch -> join Red path with the actual
        // packaged roster. Switching classes must leave Blue in control.
        namespace ai=curved::combat_ai;
        auto banks=ai::field::load_roster(root/"assets/core/combat-models/field",true);
        ai::Learner pilot(bot_learning_profiles(catalog),std::filesystem::path{},
                          std::make_unique<ai::field::Frozen>(std::move(banks)),ai::field::frozen_options());
        pilot.mode(ai::Mode::Frozen);
        const auto initial=pilot.digest();
        Match match(catalog,field);
        auto &world=match.world();
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        world.attach_combat_ai(&pilot,modes);
        match.watch();
        for(unsigned role=0;role<roles.size();++role) {
            require(match.join(1,role) && match.player_team()==1,"Cannot join Red from Fieldmere");
            const auto *body=world.inspect(world.possessed());
            require(body && body->faction==1 && body->base==roles[role] &&
                    !world.learned_controls(body->handle),"Wrong team or body under player control");
            match.watch();
        }
        require(match.join(1,0),"Could not rejoin Red");
        const auto controlled=world.possessed();
        advance(match,preparation_time+24);
        require(world.possessed()==controlled && world.inspect(controlled) && world.adaptive_combat(0) &&
                !world.adaptive_combat(1) && pilot.settle() && pilot.stats().cpu_inferences &&
                !pilot.stats().missed && !pilot.training_updates() && pilot.digest()==initial,
                "Player handoff disrupted the frozen opposition");
        std::cout<<"Player on Red, all "<<roles.size()<<" classes, Blue Field "<<initial<<", "
                 <<pilot.stats().cpu_inferences<<" inferences, 0 missed or trained\n";
    }
    {
        // The first Blue soldier has an opening order for Stables. With
        // zero output weights it should never begin capturing on its own.
        namespace ai=curved::combat_ai;
        ai::field::Roster banks{};
        for(auto role:ai::field::roles) {
            auto bank=std::make_shared<ai::field::Bank>();
            bank->role=role;
            banks[role]=std::move(bank);
        }
        ai::Learner pilot(bot_learning_profiles(catalog),std::filesystem::path{},
                          std::make_unique<ai::field::Frozen>(std::move(banks)),ai::field::frozen_options());
        pilot.mode(ai::Mode::Frozen);
        Match match(catalog,field);
        auto &world=match.world();
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        world.attach_combat_ai(&pilot,modes);
        match.watch();
        world.ai=false;
        advance(match,preparation_time-1);
        Handle guard;
        for(auto h:world.actors()) {
            const auto *a=world.inspect(h);
            if(a->faction==0 && a->role==ActorRole::Field){guard=h;break;}
        }
        require(guard && world.autonomous_policy(guard) && world.teleport(guard,field.objectives[stable].flag),
                "Place an autonomous guard at its assigned flag");
        world.ai=true;
        advance(match,14);
        require(pilot.stats().cpu_inferences && !world.autonomous_objective_stats().use_requests &&
                world.ai_enabled(guard) && match.request_channel(guard,stable),
                "An order alone cannot bypass a silent pilot's Use button");
        require(!world.ai_enabled(guard),"A real channel pauses the pilot");
    }
    {
        Match match(catalog,field);require(match.join(0,0),"Join the channel interruption fixture");
        auto &world=match.world();world.ai=false;
        advance(match,preparation_time);
        const auto player=world.possessed();const auto flag=field.objectives[forge].flag;
        require(world.teleport(player,flag),"Reach the capture flag");
        require(world.use_mount(player),"Start a mount cast beside the objective");
        advance(match,limits::mount_cast_ticks+1);
        require(world.inspect(player)->mount.riding(),"Complete the mount cast beside the objective");
        require(match.interact() && !world.inspect(player)->mount.traveling(),
                "One objective interaction dismounts and starts capture");
        require(!world.use_mount(player),"An active capture rejects remounting");
        require(world.queue_player_mount(player),"Send the ordinary player mount-button request during capture");
        advance(match,1);
        require(match.channel_site()==forge && !world.inspect(player)->mount.traveling(),
                "A queued mount-button press preserves the capture and cannot start a mount cast");
        advance(match,30);
        const auto fraction=match.channel_fraction();
        require(match.interact() && match.channel_fraction()==fraction,"Repeated Activate consumes the active channel without resetting its progress");
        require(world.teleport(player,field.terrain.surface(space.offset(flag,.2,0,0))),"Apply a twenty-centimetre passive footing nudge");
        advance(match,1);
        require(match.channel_site()==forge,"Authored channel drift allows a small passive nudge without cancelling the bar");
        require(world.teleport(player,field.terrain.surface(space.offset(flag,.6,0,0))),"Apply a nudge beyond the authored tolerance");
        advance(match,1);
        require(!match.channel_site(),"A large displacement still interrupts capture");
        require(match.interact(),"Retry after a physical interruption");
        match.player_intent({.north=.02});
        require(!match.channel_site(),"Deliberate movement still interrupts immediately");
        match.player_intent({});
        require(match.interact(),"Retry after deliberate movement");
        require(world.damage_actor(player,5,1),"Apply real health damage during channel");
        advance(match,1);
        require(!match.channel_site(),"Health damage interrupts capture");
        advance(match,8);
        require(match.interact(),"Retry once the damage interruption expires");
        advance(match,channel_time);
        require(match.rules().sites()[forge].attacker==0,"Retried capture completes normally");
        std::cout<<"Passive footing, movement, damage and retry checks passed\n";
        advance(match,claim_time+banner_delay);
        require(!match.nearby_flag() && match.flag_in_reach()==forge && !match.flag_interaction_hint().empty(),"Owned flag explains why another channel cannot start");
    }
    for(std::size_t site=0;site<site_count;++site) {
        Match match(catalog,field);require(match.join(0,0),"Join repeated capture fixture");
        auto &world=match.world();world.ai=false;
        advance(match,preparation_time);
        const auto player=world.possessed();Handle opponent;
        for(const auto body:world.actors())if(world.inspect(body)->faction==1){opponent=body;break;}
        require(bool(opponent),"Repeated capture fixture has an opposing field soldier");
        const auto flag=field.objectives[site].flag;
        const auto home=world.inspect(opponent)->position;
        for(unsigned cycle=0;cycle<2;++cycle) {
            require(world.teleport(player,field.terrain.surface(space.offset(flag,-1.8,0,0))),"Walkable player flag approach remains admitted");
            match.player_intent({});
            require(match.nearby_flag()==site && match.interact(),"Player can restart the capture bar after previous claims and a wait");
            advance(match,channel_time);
            require(match.rules().sites()[site].attacker==0,"Player channel starts the pending claim");
            advance(match,claim_time+banner_delay+seconds(5));
            require(match.rules().sites()[site].owner==0 && match.rules().sites()[site].attacker<0,"Player's timed claim secures the flag");
            require(world.teleport(opponent,field.terrain.surface(space.offset(flag,1.8,0,0))) && match.request_channel(opponent,site),"Opponent can assault the secured flag");
            advance(match,channel_time);
            advance(match,claim_time+banner_delay+seconds(7));
            require(match.rules().sites()[site].owner==1 && match.rules().sites()[site].attacker<0,"Opposing timed claim secures the flag");
            require(world.teleport(opponent,home),"Opponent clears the next approach");
            advance(match,seconds(3));
            if(cycle==0) {
                require(world.set_god(player,true),"Enable the existing invulnerability capture gate");
                require(match.flag_in_reach()==site && !match.interact() &&
                    match.flag_interaction_hint().find("god mode")!=std::string_view::npos,
                    "A blocked flag reports god mode instead of silently appearing unresponsive");
                require(world.set_god(player,false) && match.flag_interaction_hint().empty(),"Normal interaction becomes available immediately after god mode ends");
            }
        }
        std::cout<<districts[site].name<<": two complete claim/assault/wait cycles passed\n";
    }
    std::cout<<"PASS Coppermere repeated flag interactions ("<<checks<<" checks)\n";
    return 0;
} catch(const std::exception &error) {
    std::cerr<<"FAIL Coppermere flag interaction: "<<error.what()<<'\n';return 1;
}
