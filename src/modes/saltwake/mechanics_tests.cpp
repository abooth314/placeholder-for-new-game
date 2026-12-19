#include "modes/saltwake/match.hpp"
#include "modes/saltwake/scenery-survey.hpp"
#include "ai/combat_learner.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace curved::saltwake {
namespace {
void check(bool value,const char *message) {if(!value)throw std::runtime_error(message);}
bool place(World &world,const Battlefield &field,Handle actor,h3::Vec point) {
    const auto *a=world.inspect(actor);if(!a)return false;
    const double radius=world.catalog().units.at(a->base).radius;
    for(double x:{-1.8,1.8,0.,-3.,3.,-6.,6.})for(double z:{0.,1.5,-1.5,3.,-3.,6.,-6.}) {
        const auto p=field.terrain.space().offset(point,x,0,z);
        const auto foot=world.walking_surface(p,point,radius);
        if(foot&&world.teleport(actor,*foot))return true;
    }return false;
}
void start(Match &m) {m.world().ai=false;m.watch();m.step();m.world().combat=false;}
void capture(Match &m,const Battlefield &field,Handle h,unsigned site) {
    check(place(m.world(),field,h,field.nodes[site].flag),"Supported banner access");
    check(m.interact(h),"Banner opening admission");
    for(Tick i=0;i<m.rules().opening+m.rules().capture+1;++i)m.step();
    check(m.nodes()[site].owner==m.world().inspect(h)->faction&&m.nodes()[site].claim<0,"Banner reaches full ownership");
}
Rules fast() {
    Rules r;r.population_cap=6;r.preparation=1;r.opening=2;r.capture=3;r.assembly=3;
    r.resurrection_wave=50;r.resource_period=30;r.bomb_fuse=14;r.disarm=4;
    return r;
}
}
void run_mechanics_checks(const Catalog &catalog,const Battlefield &field) {
    const auto &space=field.terrain.space();
    {
        Match m(catalog,field,fast());start(m);auto &w=m.world();
        for(unsigned t=0;t<teams;++t) {
            const auto &site=field.keeps[t].gates[0];
            check(w.objects()[site.frame].enabled&&!w.objects()[site.art[2]].enabled,
                "Intact gate frame is present before breach");
            check(w.damage_prop(m.gates()[t][0].body,m.rules().gate_health,int(1-t)),
                "Enemy can breach the gate fixture");
            m.step();
            check(!w.objects()[site.frame].enabled&&w.objects()[site.art[2]].enabled,
                "Gate breach replaces the intact frame and its physical supports");
            check(!object_body_overlap(w.objects()[site.art[2]],space,site.point,.43,1.9),
                "Ruined frame leaves a body-sized opening through the center");
            if(t==0)check(w.objects()[site.art[2]].walk_surfaces.empty(),
                "Destroyed Alliance center span does not leave an invisible walkway");
            check(w.objects()[field.keeps[t].gates[1].frame].enabled,
                "A neighboring intact gate retains its frame");
        }
        std::cout<<"both faction gate frame transitions passed\n"<<std::flush;
    }
    {
        Match m(catalog,field);const auto &w=m.world();
        for(unsigned t=0;t<teams;++t)for(unsigned i=0;i<fighters;++i) {
            const auto *a=w.inspect(m.fighter(t,i));
            check(a&&space.dist(a->position,field.start_slot(t,i))<3.,"Full forty-player deployment stays in its courtyard");
        }
    }
    {
        Match m(catalog,field,fast());start(m);auto &w=m.world();const auto rider=m.fighter(0,0);
        for(unsigned t=0;t<teams;++t) {
            check(space.dist(w.inspect(m.commander(t))->position,field.keeps[t].commander)<2.,"Commander remains in intended room");
            for(unsigned i=0;i<m.rules().population_cap;++i) {
                const auto expected=field.start_slot(t,i),actual=w.inspect(m.fighter(t,i))->position;
                if(space.dist(actual,expected)>=3.) {
                    const auto p=space.fermi(actual),q=space.fermi(expected);
                    std::cout<<"Spawn drift team "<<t<<" slot "<<i<<" actual "<<p[0]<<","<<p[1]<<","<<p[2]<<" expected "<<q[0]<<","<<q[1]<<","<<q[2]<<"\n";
                }
                check(space.dist(actual,expected)<3.,"Roster starts in intended keep");
            }
        }
        capture(m,field,rider,Workshop);for(unsigned i=0;i<5;++i)m.step();
        const auto rig=m.vehicles()[0].body,engine=m.vehicles()[4].body;
        check(bool(rig)&&bool(engine),"Workshop production and delayed Siege Engine");
        unsigned seats=0;
        for(const auto h:w.actors())if(const auto *a=w.inspect(h);a&&a->attached_to==engine)++seats;
        check(seats==3,"Siege Engine has three separate attached gun stations");
        check(place(w,field,rider,w.inspect(rig)->position),"Observe the measured outside vehicle row from a supported nearby position");
        combat_ai::Sample scene_sample;w.autonomous_objectives(scene_sample,rider,rider);
        const auto *scene=w.autonomous_scene(rider);
        check(scene&&std::ranges::any_of(scene->objects,[&](const auto &entry){return entry.object.id==autonomous_object_id(AutonomousKind::Vehicle,rig.ref)&&entry.object.available&&!entry.object.occupied&&entry.object.mobile&&entry.object.move_speed>0&&entry.object.weapon_range>0;}),
            "Production autonomous scene exposes visible seat availability, lifetime identity and native mobility/weapon capabilities");
        check(std::ranges::any_of(scene->objects,[](const auto &entry){return entry.object.kind==AutonomousKind::Gate;})&&
              std::ranges::any_of(scene->objects,[](const auto &entry){return entry.object.kind==AutonomousKind::Commander;}),
            "Production autonomous scene includes keep gates and commander landmarks independently of combat");
        check(place(w,field,rider,w.inspect(rig)->position),"Vehicle approach");
        check(!m.interact_object(rider,rider,autonomous_object_id(AutonomousKind::Vehicle,m.vehicles()[3].body.ref))&&!w.inspect(rider)->vehicle,
            "A far chosen vehicle cannot substitute a nearby free seat");
        check(!m.interact_object(rider,rider,autonomous_object_id(AutonomousKind::Site,Docks+1))&&!w.inspect(rider)->vehicle,
            "A wrong chosen objective cannot invoke nearby boarding");
        check(w.set_ai(rider,false)&&m.interact_object(rider,rider,autonomous_object_id(AutonomousKind::Vehicle,rig.ref)),
            "Exact chosen vehicle uses native boarding validation");
        check(!m.interact_object(rider,rig,autonomous_object_id(AutonomousKind::Exit,engine.ref))&&w.inspect(rider)->vehicle==rig,
            "An unknown chosen exit cannot eject a passenger from another rig");
        check(m.interact_object(rider,rig,autonomous_object_id(AutonomousKind::Exit,rig.ref))&&!w.inspect(rider)->ai,
            "Chosen exit preserves the living pilot identity and its prior AI enable state");
        check(w.set_ai(rider,true),"Restore fixture pilot AI enable state");
        check(place(w,field,rider,w.inspect(rig)->position),"Vehicle approach after native exit");
        check(m.possess(rider)&&w.board_vehicle(rider,rig),"Player boards friendly native vehicle");
        check(w.possessed()==rig&&w.inspect(rider)->vehicle==rig&&!w.inspect(rider)->solid_body,"Boarding preserves living passenger and transfers control");
        check(!w.board_vehicle(m.fighter(0,1),rig)&&!w.board_vehicle(m.fighter(1,0),rig),"Occupied and hostile boarding rejected");
        check(!w.teleport(rider,field.nodes[Workshop].flag),"Seated passenger cannot teleport independently");
        check(w.leave_vehicle(rider)&&w.possessed()==rider&&w.inspect(rider)->solid_body,"Clear exit restores passenger control");
        check(place(w,field,rider,w.inspect(rig)->position)&&w.board_vehicle(rider,rig),"Reboarding");
        check(w.damage_actor(rig,10000,1),"Vehicle destruction");m.step();
        check(w.inspect(rider)&&!w.inspect(rider)->vehicle&&w.possessed()==rider,"Destroyed vehicle ejects living passenger");
        check(!w.board_vehicle(rider,rig),"Stale vehicle lifetime rejected");
        check(!m.interact_object(rider,rider,autonomous_object_id(AutonomousKind::Vehicle,rig.ref)),
            "Stale chosen vehicle lifetime cannot bind a replacement or neighboring seat");
        check(place(w,field,engine,field.surface({-18.,-4.})),"Move Siege Engine to clear supported position");w.sync_vehicle_passengers();
        for(const auto h:w.actors())if(const auto *a=w.inspect(h);a&&a->attached_to==engine) {
            const auto *parent=w.inspect(engine);const auto expected=field.local(parent->position,parent->yaw,a->attachment_offset[0],a->attachment_offset[1],a->attachment_offset[2]);
            check(space.dist(expected,a->position)<1e-4,"Accessory guns follow native parent frame");
        }
        Handle gun{};for(const auto h:w.actors())if(const auto *a=w.inspect(h);a&&a->attached_to==engine){gun=h;break;}
        const bool at_engine=place(w,field,rider,w.inspect(engine)->position);
        if(at_engine) {
            const auto *person=w.inspect(rider),*station=w.inspect(gun);
            const auto person_at=space.fermi(person->position),station_at=space.fermi(station->position);
            std::cout<<"Engine gun boarding: distance "<<space.dist(person->position,station->position)
                <<" rider "<<person_at[0]<<","<<person_at[1]<<","<<person_at[2]
                <<" gun "<<station_at[0]<<","<<station_at[1]<<","<<station_at[2]
                <<" sight "<<w.visible_at(space.offset(person->position,0,1.25,0),space.offset(station->position,0,.85,0))<<'\n';
        }
        check(at_engine&&w.board_vehicle(rider,gun),"Board independent engine gun station");
        check(!w.teleport(gun,field.nodes[Workshop].flag),"Attached station cannot teleport independently");
        check(w.withdraw_actor(engine),"Remove carrier lifetime");w.sync_vehicle_passengers();
        check(w.inspect(rider)&&!w.inspect(rider)->vehicle&&w.possessed()==rider,"Orphaned gun station ejects its player before removal");
        for(const auto h:w.actors())if(const auto *a=w.inspect(h))check(a->attached_to!=engine,"Destroyed parent removes accessory stations");
        const auto cat=w.spawn("saltwake:spring",0,field.surface({-18.,-14.}),0,ActorRole::Npc);
        check(bool(cat)&&w.configure_vehicle(cat,true),"Native launcher configuration");
        check(place(w,field,rider,w.inspect(cat)->position)&&w.board_vehicle(rider,cat),"Launcher boarding");
        const auto before=w.inspect(rider)->position;const double health=w.inspect(rider)->values.health();
        check(w.launch_vehicle_passenger(cat)&&w.inspect(rider)->landing_harness,"Launcher uses validated physical flight");
        for(unsigned i=0;i<420&&w.inspect(rider)&&w.inspect(rider)->airborne;++i)m.step();
        check(w.inspect(rider)&&!w.inspect(rider)->airborne,"Launched passenger lands");
        check(space.dist(before,w.inspect(rider)->position)>4.,"Launch retains horizontal momentum");
        check(w.inspect(rider)->values.health()>=health-.01&&!w.inspect(rider)->landing_harness&&!w.inspect(rider)->launched,"One-flight harness prevents fall damage and expires");
        std::cout<<"boarding, accessory seats, stale handles and launcher checks passed\n"<<std::flush;
    }
    {
        Match m(catalog,field,fast());start(m);auto &w=m.world();const auto rider=m.fighter(0,0);
        check(place(w,field,rider,field.boarding_post)&&
              !m.interact_object(rider,rider,autonomous_object_id(AutonomousKind::Portal,101)),
            "Hangar boarding portal rejects a team without active Hangar ownership");
        capture(m,field,rider,Hangar);
        check(place(w,field,rider,field.boarding_post)&&
              m.interact_object(rider,rider,autonomous_object_id(AutonomousKind::Portal,101)),
            "Chosen Hangar boarding portal transfers only after native ownership and touch checks");
        const auto boarding_ship=field.ship_pose(0,m.ship_time());
        check(space.dist(w.inspect(rider)->position,field.authored_local(boarding_ship.point,boarding_ship.yaw,0,ship_deck(0),-1.8))<.2,
            "Hangar transfer reaches the actual supported moving deck");
        Handle deck_gun{};
        for(const auto h:w.actors())if(const auto *a=w.inspect(h);a&&a->attached_to==w.objects()[field.ships[0]].handle){deck_gun=h;break;}
        check(deck_gun&&place(w,field,rider,w.inspect(deck_gun)->position),"Deck cannon has a native supported boarding approach");
        check(m.interact_object(rider,rider,autonomous_object_id(AutonomousKind::Seat,deck_gun.ref))&&w.inspect(rider)->vehicle==deck_gun,
            "Chosen deck cannon uses its independent native occupied seat");
        check(!m.interact_object(m.fighter(0,1),m.fighter(0,1),autonomous_object_id(AutonomousKind::Seat,deck_gun.ref)),
            "A selected occupied deck seat cannot select a different cannon");
        check(m.interact_object(rider,deck_gun,autonomous_object_id(AutonomousKind::Exit,deck_gun.ref)),
            "Independent deck cannon exit returns to the same living pilot");
        const auto &prop=w.objects()[field.ships[0]];const auto handle=prop.handle;
        const auto deck=field.authored_local(prop.position,prop.yaw,0,ship_deck(0),-1.8);
        check(w.teleport(rider,deck),"Supported gunship boarding point");
        const auto old=w.inspect(rider)->position;const auto point=field.authored_local(prop.position,prop.yaw,3.,0,4.);
        check(w.set_prop_pose(handle,point,prop.yaw+.05),"Validated kinematic pose");
        check(space.dist(old,w.inspect(rider)->position)>3.&&w.supported(w.inspect(rider)->position,.43),"Moving deck carries a grounded passenger with current support");
        unsigned attached=0;
        for(const auto h:w.actors())if(const auto *a=w.inspect(h);a&&a->attached_to==handle) {
            ++attached;const auto object=w.object(handle);const auto expected=field.local(object->position,object->yaw,a->attachment_offset[0],a->attachment_offset[1],a->attachment_offset[2]);
            check(space.dist(expected,a->position)<1e-4,"Gunship guns follow moving platform");
        }
        check(attached==ship_cannons,"Gunship has attached native weapon stations");
        const auto cockpit=field.authored_local(prop.position,prop.yaw,0,4.15,-7.0);
        bool cockpit_aisle=false;
        for(double x:{0.,-world_scale,world_scale})for(double z:{0.,-world_scale,world_scale}) {
            const auto probe=space.offset(cockpit,x,0,z);
            cockpit_aisle|=bool(w.walking_surface(probe,probe,.43))&&w.indoors(probe);
        }
        check(cockpit_aisle,"Alliance gunship cockpit has a clear supported aisle around its full-size furnishings");
        check(!w.set_prop_pose(handle,{NAN,0,0,0},0),"Invalid platform position rejected");
        std::cout<<"moving platform, current support and attached gun checks passed\n"<<std::flush;
    }
    {
        Match m(catalog,field,fast());start(m);auto &w=m.world();w.combat=false;
        const auto actor=m.fighter(0,0);check(m.possess(actor),"Possess furnished interior route tester");
        const auto walk=[&](h3::Vec from,h3::Vec to,const char *label,bool direct=false) {
            const auto goal=w.walking_surface(to,to,.43);
            if(!goal)std::cout<<"Missing furnished route destination "<<label<<"\n";
            check(goal&&w.teleport(actor,from),"Furnished route endpoints have native body clearance");
            if(!direct) {
                const bool admitted=w.move_to(actor,*goal);
                if(!admitted) {
                    std::cout<<"Furnished route admission failed "<<label<<"\n";
                    for(const auto &failure:w.path_failure_details()) {
                        std::cout<<"  "<<failure.reason<<" reached "<<failure.search.reached_nodes
                                 <<" graph "<<failure.search.graph_nodes<<'\n';
                        const auto frame=space.frame(field.landmarks[1],docks_heading);
                        for(const auto p:failure.search.closest_reached) {
                            const auto d=space.log(field.landmarks[1],p);
                            std::cout<<"  Docks local "<<space.dot(d,frame.east)/world_scale<<','
                                     <<space.dot(d,frame.up)/world_scale<<','<<space.dot(d,frame.north)/world_scale<<'\n';
                        }
                    }
                }
                check(admitted,"Furnished route admits a native walking path");
            }
            for(unsigned i=0;i<unsigned(1000*world_scale)&&space.dist(w.inspect(actor)->position,*goal)>.70;++i) {
                if(direct) {
                    const auto position=w.inspect(actor)->position;const auto frame=space.frame(position);const auto delta=space.log(position,*goal);
                    const double east=space.dot(delta,frame.east),north=space.dot(delta,frame.north),length=std::hypot(east,north);
                    w.player_intent({.east=east/length,.north=north/length});
                }
                w.step();
            }
            w.player_intent({});
            if(space.dist(w.inspect(actor)->position,*goal)>.70)std::cout<<"Furnished route stopped "<<label<<" at distance "<<space.dist(w.inspect(actor)->position,*goal)<<"\n";
            check(space.dist(w.inspect(actor)->position,*goal)<.70,"Furnished route physically traverses its native supports");
        };
        const auto &ship=w.objects()[field.ships[1]];
        const auto local=[&](double x,double y,double z){return field.authored_local(ship.position,ship.yaw,x,y,z);};
        const auto crew=local(0,horde_crew_floor,-9.5);
        check(w.indoors(crew),"Measured Horde aft crew area has native enclosure");
        // The native path graph intentionally excludes moving platforms.
        // Verify their physical circulation through ordinary player intents.
        walk(local(0,ship_deck(1),-2.0),crew,"Horde main deck to lowered crew floor",true);
        const auto dock=[&](double x,double y,double z){return field.authored_local(field.landmarks[1],docks_heading,x,y,z);};
        walk(dock(-.8,4.6,-8.8),dock(0,2.204,-2.2),"Docks deck to source-positioned hold");
        walk(dock(0,2.204,-2.2),dock(.63,2.234,-8.45),"Docks hold to source-positioned captain doorway");
        const auto before=w.object(w.objects()[field.ship_details[1].back()].handle)->position;
        m.step();const auto &pose=w.objects()[field.ships[1]];const auto parts=ship_art_parts(1);
        for(unsigned i=0;i<parts.size();++i) {
            const auto &part=parts[i];const auto &actual=w.objects()[field.ship_details[1][i]];
            const auto expected=field.authored_local(pose.position,pose.yaw,part.offset[0],part.offset[1],part.offset[2]);
            check(space.dist(actual.position,expected)<1e-4&&std::abs(actual.scale-part.scale*world_scale)<1e-6,"Source-positioned furnishings follow the moving ship root and preserve scale");
        }
        check(space.dist(before,w.objects()[field.ship_details[1].back()].position)>.01,"Horde furnishing motion is observed");
        std::cout<<"furnished Docks circulation, lowered Horde crew room and moving fittings passed\n"<<std::flush;
    }
    {
        Match m(catalog,field,fast());start(m);auto &w=m.world();const auto friendly=m.fighter(0,0),enemy=m.fighter(1,0);
        capture(m,field,friendly,Workshop);capture(m,field,friendly,Quarry);
        check(m.resource_count(0)==1&&m.respawn_site(0,field.nodes[Workshop].flag)==Workshop,"Owned resource and nearest owned graveyard");
        const auto rig=m.vehicles()[0].body;
        check(std::abs(w.inspect(rig)->values.effective(Value::DamageMultiplier)-1.15)<1e-6,"Resource vehicle damage benefit");
        const auto death=m.fighter(0,1);w.damage_actor(death,10000,1);m.step();check(m.scores()[0]==399,"Each roster death spends one reinforcement");
        const auto tick=m.stats().resource_ticks;while(m.stats().resource_ticks==tick)m.step();
        check(m.scores()[0]==400,"Owned resource replenishes on cadence and respects cap");
        check(place(w,field,enemy,field.nodes[Quarry].flag)&&m.interact(enemy),"Enemy opens resource assault");
        for(Tick i=0;i<m.rules().opening;++i)m.step();
        check(m.resource_count(0)==0&&std::abs(w.inspect(rig)->values.effective(Value::DamageMultiplier)-1.)<1e-6,"Contested resource immediately removes benefit");
        check(place(w,field,friendly,field.supplies[0].point)&&m.interact(friendly)&&m.carrying(friendly),"Seaforium pickup");
        check(!w.use_mount(friendly),"Carrying Seaforium prevents mounting");
        check(place(w,field,friendly,field.keeps[1].gates[0].point)&&m.interact(friendly)&&!m.carrying(friendly)&&m.bombs().size()==1,"Plant carried Seaforium at enemy gate");
        const auto gate=m.gates()[1][0].body;const auto before=w.object(gate)->health;
        check(place(w,field,enemy,m.bombs()[0].point)&&m.interact(enemy),"Defender disarm channel");
        for(Tick i=0;i<m.rules().disarm+1;++i)m.step();
        check(m.bombs().empty()&&m.stats().disarms==1&&w.object(gate)->health==before,"Completed disarm prevents explosion");
        check(place(w,field,friendly,field.supplies[1].point)&&m.interact(friendly),"Second supply pickup");
        check(place(w,field,friendly,field.keeps[1].gates[0].point)&&m.interact(friendly),"Second charge planted");
        for(Tick i=0;i<m.rules().bomb_fuse+1;++i)m.step();
        check(m.stats().bombs==1&&w.object(gate)->health<before,"Undisarmed fuse damages native gate");
        while(m.now()<m.rules().resurrection_wave+2)m.step();
        check(m.stats().respawns>0&&m.fighter(0,1)!=death,"Resurrection creates a new lifetime on the wave");
        std::cout<<"resource cadence, graveyards, bombs, disarm and resurrection checks passed\n"<<std::flush;
    }
    {
        Match m(catalog,field,fast());start(m);auto &w=m.world();const auto rider=m.fighter(0,0);
        capture(m,field,rider,Docks);
        const auto glaive=m.vehicles()[5].body;
        check(glaive&&w.inspect(glaive)->base=="saltwake:"+std::string(arsenal[Glaive].asset),
            "Owned Docks produces the native Glaive vehicle");
        for(unsigned i=5;i<ground_vehicles;++i) {
            const auto rig=m.vehicles()[i].body;
            check(bool(rig)&&w.inspect(rig),"Owned Docks produces each ground vehicle");
            const bool approached=place(w,field,rider,w.inspect(rig)->position);
            const bool boarded=approached&&m.interact_object(rider,rider,autonomous_object_id(AutonomousKind::Vehicle,rig.ref));
            if(!boarded&&w.inspect(rider)&&w.inspect(rig)) {
                const auto a=space.fermi(w.inspect(rider)->position),b=space.fermi(w.inspect(rig)->position);
                std::cout<<"Docks vehicle "<<i<<" approach "<<approached<<" rider "<<a[0]<<','<<a[1]<<','<<a[2]
                         <<" rig "<<b[0]<<','<<b[1]<<','<<b[2]<<" distance "
                         <<space.dist(w.inspect(rider)->position,w.inspect(rig)->position)<<'\n'<<std::flush;
            }
            check(boarded,"Docks vehicle boarding uses the exact native vehicle lifetime");
            check(m.interact_object(rider,rig,autonomous_object_id(AutonomousKind::Exit,rig.ref)),
                "Docks vehicle exit preserves its pilot");
        }
        check(place(w,field,rider,field.nodes[Quarry].flag)&&
              m.interact_object(rider,rider,autonomous_object_id(AutonomousKind::Site,Quarry+1)),
            "Chosen banner begins its own native channel");
        check(w.jump(rider),"Native jump during objective channel");m.step();
        check(!m.nodes()[Quarry].channel&&m.nodes()[Quarry].claim<0,
            "Leaving native footing interrupts a chosen objective channel without awarding an assault");
        std::cout<<"precise object admission, Docks Glaive and chosen channel checks passed\n"<<std::flush;
    }
    {
        auto r=fast();r.target=1;r.resource_period=1;Match m(catalog,field,r);start(m);
        capture(m,field,m.fighter(0,0),Quarry);m.world().damage_actor(m.fighter(0,1),10000,1);m.step();
        check(m.phase()==Phase::Complete&&m.winner()==1&&m.scores()[0]==0,"Zero reinforcements ends before a same-tick resource grant");
    }
    {
        Match m(catalog,field,fast());start(m);auto &w=m.world();
        for(unsigned t=0;t<teams;++t) {
            check(w.damage_prop(m.gates()[t][0].body,m.rules().gate_health,int(1-t)),"Open keep for interior traversal");m.step();w.combat=false;
            const auto actor=m.fighter(t,0);check(m.possess(actor),"Possess interior route tester");
            const auto &keep=field.keeps[t];
            // This fixture owns static access, independently of stationary
            // roster queues left behind when its AI is disabled.
            const auto approach=field.terrain.surface(field.authored_local(keep.headquarters,keep.hq_yaw,0,0,15.5));
            check(place(w,field,actor,approach),"Clear courtyard approach for static interior route fixture");
            const auto p=field.authored_local(keep.headquarters,keep.hq_yaw,t?2.2:0.,t?4.84:2.75,t?2.5:-5.4);
            const double radius=catalog.units.at(w.inspect(actor)->base).radius;
            const auto floor=w.walking_surface(p,p,radius);
            const bool admitted=floor&&w.move_to(actor,*floor);
            if(!admitted)std::cout<<"Interior support "<<t<<" exists "<<bool(floor)<<" requested "<<space.fermi(p)[0]<<","<<space.fermi(p)[1]<<","<<space.fermi(p)[2]<<" commander "<<space.fermi(field.keeps[t].commander)[2]<<"\n";
            if(!floor)for(const auto &o:w.objects())if(o.enabled&&object_body_overlap(o,space,p,radius,1.9))std::cout<<"Blocked by "<<o.base<<" "<<o.name<<"\n";
            if(!admitted)for(const auto &failure:w.path_failure_details()) {
                std::cout<<"Interior route failure "<<failure.reason<<" reached "<<failure.search.reached_nodes<<" nodes "<<failure.search.graph_nodes<<"\n";
                for(const auto point:failure.search.closest_reached) {
                    const auto d=space.log(keep.headquarters,point);const auto f=space.frame(keep.headquarters,keep.hq_yaw);
                    std::cout<<"Closest local "<<space.dot(d,f.east)<<","<<space.dot(d,f.up)<<","<<space.dot(d,f.north)<<"\n";
                }
            }
            check(admitted,"Commander room native route admission");
            for(unsigned i=0;i<unsigned(1200*world_scale)&&space.dist(w.inspect(actor)->position,*floor)>1.;++i)m.step();
            if(space.dist(w.inspect(actor)->position,*floor)>=1.) {
                const auto *a=w.inspect(actor);const auto p=space.fermi(a->position),q=space.fermi(*floor);
                std::cout<<"Interior travel stopped "<<t<<" at "<<p[0]<<","<<p[1]<<","<<p[2]<<" goal "<<q[0]<<","<<q[1]<<","<<q[2]
                    <<" moving "<<a->moving<<" path failed "<<a->path_failed<<" route "<<a->route.size()<<" waypoint "<<a->waypoint<<"\n";
                const auto f=space.frame(keep.headquarters,keep.hq_yaw);
                const auto local=[&](h3::Vec point){const auto d=space.log(keep.headquarters,point);
                    std::cout<<space.dot(d,f.east)/world_scale<<','<<space.dot(d,f.up)/world_scale<<','<<space.dot(d,f.north)/world_scale;};
                std::cout<<"Current local ";local(a->position);std::cout<<" radius "<<radius
                    <<" manual "<<a->manual_intent<<" facing "<<a->facing_requested<<'\n';
                if(a->waypoint<a->route.size()) {
                    const int id=a->route[a->waypoint];std::cout<<"Next route node "<<id;
                    if(id>=0&&std::size_t(id)<field.terrain.nodes().size()) {std::cout<<" local ";local(field.terrain.nodes()[id].point);}
                    std::cout<<'\n';
                }
            }
            check(space.dist(w.inspect(actor)->position,*floor)<1.,"Native route traverses courtyard, entry ramp and commander room");
        }
        std::cout<<"both keep interior traversal checks passed\n"<<std::flush;
        const auto room=[&](std::string_view name,h3::Vec p) {
            // A source-positioned bunk can legitimately occupy the former
            // empty-room center. Check a bounded aisle at the same storey.
            bool admitted=false;
            for(double x:{0.,-.9,.9})for(double z:{0.,-.9,.9}) {
                const auto probe=space.offset(p,x,0,z);const auto floor=w.walking_surface(probe,probe,.43);
                if(floor&&w.indoors(*floor)&&std::abs(space.height(*floor)-space.height(p))<.25)admitted=true;
            }
            if(!admitted)std::cout<<"Interior body admission failed "<<name<<"\n";
            check(admitted,"Authored room has a supported native aisle with headroom and enclosure");
        };
        for(const auto &keep:field.keeps){room("Lower left room",keep.lower_left);room("Lower right room",keep.lower_right);}
        room("Workshop",field.authored_local(field.landmarks[0],workshop_heading,.5,.80,1.5));
        room("Refinery hut",field.authored_local(field.landmarks[3],refinery_heading,4.2,1.87,2.2));
        room("Docks hold",field.authored_local(field.landmarks[1],docks_heading,0,2.204,-2.2));
        room("Docks captain doorway",field.authored_local(field.landmarks[1],docks_heading,.63,2.234,-8.35));
        for(const auto &p:survey::scenery) {
            const std::string_view family(p.family);const auto site=source_site(p.north,p.west);
            const auto origin=field.authored_point(site[0],site[1],p.up*.22);const double yaw=3.141592653589793-p.yaw*3.141592653589793/180.;
            if(family=="prison_longhouse")room(family,field.authored_local(origin,yaw,0,.375,0));
            if(family=="prison_headquarters")room(family,field.authored_local(origin,yaw,-.2,2.90,1.0));
            if(family=="prison_drain")room(family,field.authored_local(origin,yaw,0,-3.48,8.0));
        }
        std::cout<<"native keep, industry, ship and coastal interior admission checks passed\n"<<std::flush;
        const auto bridge_actor=m.fighter(0,0);
        check(m.possess(bridge_actor),"Possess bridge route tester while autonomous AI is disabled");
        check(w.teleport(bridge_actor,field.bridge_west),"Source-fitted goblin bridge has supported entry");
        check(w.move_to(bridge_actor,field.bridge_east),"Source-fitted goblin bridge admits a crossing");
        for(unsigned i=0;i<800&&space.dist(w.inspect(bridge_actor)->position,field.bridge_east)>1.;++i)w.step();
        if(space.dist(w.inspect(bridge_actor)->position,field.bridge_east)>=1.) {
            const auto *a=w.inspect(bridge_actor);const auto p=space.fermi(a->position),q=space.fermi(field.bridge_east);
            std::cout<<"Bridge travel stopped "<<p[0]<<","<<p[1]<<","<<p[2]<<" goal "<<q[0]<<","<<q[1]<<","<<q[2]
                <<" moving "<<a->moving<<" failed "<<a->path_failed<<" route "<<a->route.size()<<" waypoint "<<a->waypoint<<"\n";
        }
        check(space.dist(w.inspect(bridge_actor)->position,field.bridge_east)<1.,"Native actor traverses the source-fitted bridge deck");
        std::cout<<"source-fitted goblin bridge crossing passed\n"<<std::flush;
        const std::array<Site,field_nodes> approaches{{{0,-35},{-70,-42},{25,2},{60,-100},{-53,76}}};
        const auto actor=m.fighter(0,0);check(m.possess(actor),"Possess objective route tester");
        for(unsigned site=0;site<field_nodes;++site) {
            bool placed=false;
            for(double distance:{0.,4.,8.,12.}) {
                for(unsigned direction=0;direction<8&&!placed;++direction) {
                    const double angle=direction*3.141592653589793/4.;
                    placed=place(w,field,actor,field.terrain.surface(space.offset(field.surface(approaches[site]),distance*std::cos(angle),0,distance*std::sin(angle))));
                }
                if(placed)break;
            }
            if(!placed)std::cout<<"Objective route start blocked "<<node_plan[site].name<<"\n";
            check(placed,"Supported objective route start");
            const auto flag=field.nodes[site].flag;
            const double radius=catalog.units.at(w.inspect(actor)->base).radius;
            auto probe=space.offset(flag,-1.8,0,0);
            if(site==Quarry) {
                // Find a real aisle inside the unchanged physical interaction
                // range; scaling the old aisle offset moves it beyond 3 m.
                bool found=false;
                for(double distance:{1.2,1.8,2.4,2.85}) {
                    for(unsigned direction=0;direction<16&&!found;++direction) {
                        const double angle=direction*3.141592653589793/8.;
                        const auto candidate=space.offset(flag,distance*std::cos(angle),0,distance*std::sin(angle));
                        if(const auto floor=w.walking_surface(candidate,candidate,radius);floor&&space.dist(*floor,flag)<2.95) {
                            probe=*floor;found=true;
                        }
                    }
                    if(found)break;
                }
                check(found,"Quarry has a supported full-size body approach within physical interaction range");
            }
            const auto goal=w.walking_surface(probe,flag,radius);
            check(space.dist(probe,flag)<3.,"Objective route goal remains inside interaction range");
            const bool admitted=goal&&w.move_to(actor,*goal);
            if(!admitted) {
                std::cout<<"Objective route admission failed "<<node_plan[site].name<<" goal support "<<bool(goal)<<"\n";
                for(const auto &f:w.path_failure_details()) {
                    const auto from=space.fermi(f.from);std::cout<<f.reason<<" graph "<<f.search.graph_nodes<<" reached "<<f.search.reached_nodes<<" from "<<from[0]<<","<<from[1]<<","<<from[2]<<"\n";
                    for(const auto q:f.search.closest_reached){const auto p=space.fermi(q);std::cout<<"Closest reach "<<p[0]<<","<<p[1]<<","<<p[2]<<"\n";}
                }
            }
            check(admitted,"Objective native route admission");
            for(unsigned i=0;i<unsigned(3000*world_scale)&&space.dist(w.inspect(actor)->position,*goal)>1.;++i)w.step();
            if(space.dist(w.inspect(actor)->position,*goal)>=1.) {
                const auto *a=w.inspect(actor);const auto origin=field.landmarks[site==Refinery?3:0];
                const auto frame=space.frame(origin,site==Refinery?refinery_heading:workshop_heading);const auto delta=space.log(origin,a->position),target=space.log(origin,*goal);
                std::cout<<"Objective travel stopped "<<node_plan[site].name<<" distance "<<space.dist(a->position,*goal)
                    <<" local "<<space.dot(delta,frame.east)<<","<<space.dot(delta,frame.up)<<","<<space.dot(delta,frame.north)
                    <<" goal "<<space.dot(target,frame.east)<<","<<space.dot(target,frame.up)<<","<<space.dot(target,frame.north)
                    <<" moving "<<a->moving<<" failed "<<a->path_failed<<" waypoint "<<a->waypoint<<"/"<<a->route.size()<<"\n";
            }
            check(space.dist(w.inspect(actor)->position,*goal)<1.,"Native walk reaches objective interaction approach");
        }
        std::cout<<"five objective approach traversal checks passed\n"<<std::flush;
    }
}
} // namespace curved::saltwake
