// Integration checks for the installed, content-owned scripts. Movement, stealth,
// interactions and contacts all run through World, rather than mocked geometry.
namespace {
void scripted_strategy_checks(const Catalog &catalog, const Terrain &ground, const fs::path &output) {
    const auto point = [&](double x, double z) { return ground.surface(ground.space().from_fermi(x,z)); };
    const auto attach = [&](World &w) {
        auto runtime = std::make_shared<Runtime>(catalog,ground,catalog.bot_content);
        w.set_actor_control_source(runtime);
        return runtime;
    };
    const auto healthy = [&](World &w, Handle actor) {
        const auto report=w.actor_control_report(actor);
        require(report && report->plans>0 && report->failures==0,"Installed strategic script executes without failures");
    };
    test("scripted objective advance ignores a distant distraction",[&] {
        auto w=world(catalog,ground);
        const auto bot=spawn(*w,"core:swordsman",0,0,0), enemy=spawn(*w,"core:swordsman",1,14,-12);
        w->set_ai(enemy,false);
        const auto goal=point(0,22);
        const auto token=autonomous_object_id(AutonomousKind::Site,70);
        unsigned claims=0;
        w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects) {
            objects.push_back({.id=token,.kind=AutonomousKind::Site,.point=goal,.team=1,
                .knowledge=AutonomousKnowledge::Public,.available=claims==0,.interactable=true,.use_radius=2.});
        },[&](Handle pilot,Handle,std::uint64_t id,combat_ai::Credit) {
            if(pilot!=bot || id!=token)return false;
            ++claims; return true;
        });
        const auto r=attach(*w);
        const double before=ground.space().dist(w->inspect(bot)->position,goal);
        for(unsigned tick=0;tick<240 && claims==0;++tick)w->step();
        healthy(*w,bot);
        write(output/"strategy-objective.json",Json{{"start_distance",before},{"end_distance",ground.space().dist(w->inspect(bot)->position,goal)},
            {"claims",claims},{"reason",r->diagnostics(bot)->reason}}.dump(2));
        require(claims==1,"Bot physically reaches and interacts with its objective despite a visible distraction");
        require(!w->inspect(bot)->target || w->inspect(bot)->target!=enemy,"Distant passer-by does not own the objective bot's focus");
    });
    test("scripted dropped flag takes priority over an enemy flag",[&] {
        auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0);
        const auto own=autonomous_object_id(AutonomousKind::Flag,1), enemy=autonomous_object_id(AutonomousKind::Flag,2);
        std::uint64_t selected=0;
        w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects) {
            objects.push_back({.id=own,.kind=AutonomousKind::Flag,.point=point(0,4),.team=0,
                .knowledge=AutonomousKnowledge::Public,.dropped=true,.interactable=true,.use_radius=2.});
            objects.push_back({.id=enemy,.kind=AutonomousKind::Flag,.point=point(3,0),.team=1,
                .knowledge=AutonomousKnowledge::Public,.interactable=true,.use_radius=2.});
        },[&](Handle,Handle,std::uint64_t id,combat_ai::Credit){selected=id;return true;});
        attach(*w);
        for(unsigned tick=0;tick<90 && !selected;++tick)w->step();
        healthy(*w,bot);
        require(selected==own,"Recovery of the team's dropped flag wins over the nearer enemy flag");
    });
    test("scripted flag carrier keeps moving home under pressure",[&] {
        auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,12), foe=spawn(*w,"core:swordsman",1,3,13);
        w->set_ai(foe,false);
        const auto home=point(0,0);
        w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects) {
            objects.push_back({.id=autonomous_object_id(AutonomousKind::Stand,1),.kind=AutonomousKind::Stand,.point=home,.team=0,
                .knowledge=AutonomousKnowledge::Public,.use_radius=2.});
        },{},[](Handle){return AutonomousMatchContext{.carrying=true};});
        attach(*w);
        const auto before=ground.space().dist(w->inspect(bot)->position,home);
        for(unsigned tick=0;tick<60;++tick)w->step();
        healthy(*w,bot);
        require(ground.space().dist(w->inspect(bot)->position,home)<before-3,"Carrier returns home instead of chasing its pursuer");
    });
    test("scripted public carrier escort and hostile interception",[&] {
        for(bool friendly:{false,true}) {
            auto w=world(catalog,ground);
            const auto bot=spawn(*w,friendly?"core:cleric":"core:swordsman",0,0,0);
            const auto token=autonomous_object_id(AutonomousKind::Carrier,42);
            w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects) {
                objects.push_back({.id=token,.kind=AutonomousKind::Carrier,.point=point(0,15),.team=friendly?0:1,
                    .knowledge=AutonomousKnowledge::Public,.carried=true});
            });
            const auto r=attach(*w);
            for(unsigned tick=0;tick<45;++tick)w->step();
            healthy(*w,bot);
            require(r->diagnostics(bot)->memory.value("object",std::string{})==std::to_string(token),"Visible carrier becomes the strategic duty");
            require(ground.space().dist(w->inspect(bot)->position,point(0,15))<13,"Escort/interceptor makes actual physical progress toward the carrier");
        }
    });
    test("scripted rogue physically flanks and lands a concealed opener",[&] {
        auto w=world(catalog,ground);w->enable_battleground_stealth();
        const auto bot=spawn(*w,"core:infiltrator",0,0,0);
        const auto foe=w->spawn("core:archer",1,point(0,12),3.141592653589793);
        require(bool(foe),"Opponent faces the initial approach");
        w->set_ai(foe,false);
        const auto initial=w->inspect(foe)->values.health();
        const auto r=attach(*w);
        bool hidden=false;double lateral=0;
        Json trace=Json::array();
        for(unsigned tick=0;tick<600 && w->inspect(bot) && w->inspect(foe);++tick) {
            w->step();
            const auto *actor=w->inspect(bot);if(!actor)break;
            hidden|=actor->sneaking;
            lateral=std::max(lateral,std::abs(ground.space().fermi(actor->position)[0]));
            if(tick%30==0)trace.push_back({{"tick",tick},{"position",r->observe(*w,bot).at("self").at("position")},
                {"hidden",actor->sneaking},{"reason",r->diagnostics(bot)?r->diagnostics(bot)->reason:""}});
            if(w->stats().sneak_openings)break;
        }
        healthy(*w,bot);
        write(output/"strategy-rogue.json",Json{{"hidden",hidden},{"lateral_metres",lateral},{"concealed_openers",w->stats().sneak_openings},
            {"initial_enemy_health",initial},{"final_enemy_health",w->inspect(foe)?w->inspect(foe)->values.health():0.},{"trace",trace}}.dump(2));
        require(hidden && lateral>4,"Rogue uses concealment and physically leaves the direct frontal approach");
        require(w->stats().sneak_openings>0,"Rear approach produces a native surprise damage contact");
    });
    test("scripted rogue preserves concealment without a current target",[&] {
        auto w=world(catalog,ground);const auto bot=spawn(*w,"core:infiltrator",0,0,0);
        require(w->use_secondary(bot),"Rogue enters native Sneak");
        attach(*w);
        for(unsigned tick=0;tick<30;++tick)w->step();
        healthy(*w,bot);
        require(w->inspect(bot)->sneaking,"Empty contact scans do not toggle concealment off");
    });
    test("scripted concealed raider takes supported terrain around a guard",[&] {
        auto w=world(catalog,ground);w->enable_battleground_stealth();
        const auto bot=spawn(*w,"core:infiltrator",0,0,0), guard=spawn(*w,"core:swordsman",1,0,12);
        w->set_ai(guard,false);
        const auto goal=point(0,36);
        const auto token=autonomous_object_id(AutonomousKind::Site,71);
        w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects) {
            objects.push_back({.id=token,.kind=AutonomousKind::Site,.point=goal,.team=1,
                .knowledge=AutonomousKnowledge::Public,.interactable=true,.use_radius=2.});
        });
        const auto r=attach(*w);
        double lateral=0,closest=36;
        for(unsigned tick=0;tick<300 && w->inspect(bot);++tick) {
            w->step();const auto p=w->inspect(bot)->position;
            lateral=std::max(lateral,std::abs(ground.space().fermi(p)[0]));
            closest=std::min(closest,ground.space().dist(p,goal));
        }
        healthy(*w,bot);
        write(output/"strategy-terrain.json",Json{{"lateral_metres",lateral},{"closest_goal_metres",closest},
            {"path_failures",w->stats().path_failures},{"reason",r->diagnostics(bot)->reason}}.dump(2));
        require(lateral>6 && closest<15,"Native movement follows a side approach and still advances to the objective");
    });
    test("scripted actors preserve damage-breakable control",[&] {
        auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0), foe=spawn(*w,"core:swordsman",1,0,2);
        w->set_ai(foe,false);
        require(w->apply_content_status(foe,"core:sap",bot),"Fixture applies the ordinary damage-breakable control");
        const double before=w->inspect(foe)->values.health();
        attach(*w);
        for(unsigned tick=0;tick<20;++tick)w->step();
        healthy(*w,bot);
        require(w->inspect(foe)->values.health()==before && w->inspect(foe)->sap_until>w->time(),"Scripted combat does not immediately break a sapped guard");
    });
    test("scripted rogue reveals and completes an objective interaction",[&] {
        auto w=world(catalog,ground);const auto bot=spawn(*w,"core:infiltrator",0,0,0);
        const auto token=autonomous_object_id(AutonomousKind::Site,72);unsigned uses=0;
        require(w->use_secondary(bot),"Claimant starts concealed");
        w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects) {
            objects.push_back({.id=token,.kind=AutonomousKind::Site,.point=point(0,1),.team=1,
                .knowledge=AutonomousKnowledge::Public,.available=uses==0,.interactable=true,.use_radius=2.});
        },[&](Handle,Handle,std::uint64_t id,combat_ai::Credit) {
            if(id!=token || w->inspect(bot)->sneaking)return false;
            ++uses;return true;
        });
        attach(*w);
        for(unsigned tick=0;tick<15 && !uses;++tick)w->step();
        healthy(*w,bot);
        require(uses==1,"Intentional reveal reaches native objective admission without a conceal/reveal loop");
    });
    test("scripted rogue saps a guard and advances without breaking control",[&] {
        auto w=world(catalog,ground);w->enable_battleground_stealth();
        const auto bot=spawn(*w,"core:infiltrator",0,0,0), guard=spawn(*w,"core:swordsman",1,0,2);
        w->set_ai(guard,false);
        require(w->use_secondary(bot),"Sap approach starts concealed behind its guard");
        const auto token=autonomous_object_id(AutonomousKind::Site,73);unsigned uses=0;
        w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects) {
            objects.push_back({.id=token,.kind=AutonomousKind::Site,.point=point(0,4.2),.team=1,
                .knowledge=AutonomousKnowledge::Public,.available=uses==0,.interactable=true,.use_radius=2.});
        },[&](Handle,Handle,std::uint64_t id,combat_ai::Credit) {
            if(id!=token || w->inspect(bot)->sneaking)return false;
            ++uses;return true;
        });
        const auto before=w->inspect(guard)->values.health();
        attach(*w);w->step();
        require(w->inspect(guard)->sap_until>w->time(),"Installed rogue policy requests and lands a native Sap");
        for(unsigned tick=0;tick<35 && uses==0;++tick)w->step();
        healthy(*w,bot);
        require(uses==1 && w->inspect(guard)->values.health()==before,"Rogue bypasses the controlled guard and interacts without a blade hit");
    });
    test("scripted strategy stays within its budget in a crowded battlefield",[&] {
        auto w=world(catalog,ground);const auto bot=spawn(*w,"core:infiltrator",0,0,0);
        for(unsigned i=0;i<48;++i) {
            const auto actor=spawn(*w,"core:swordsman",i<24?0:1,-10+(i%8)*2.8,8+(i/8)*2.8);
            w->set_ai(actor,false);
        }
        w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects) {
            for(unsigned i=0;i<20;++i)
                objects.push_back({.id=autonomous_object_id(AutonomousKind::Site,i+100),.kind=AutonomousKind::Site,
                    .point=point(-20.+(i%5)*10,8+(i/5)*9),.team=int(i%2),.knowledge=AutonomousKnowledge::Public,
                    .interactable=true,.use_radius=2.});
        });
        const auto r=attach(*w);
        require(r->observe(*w,bot).at("contacts").size()>32,"Crowded fixture includes more than thirty-two actual observed actors");
        for(unsigned tick=0;tick<6;++tick)w->step();
        healthy(*w,bot);
    });
    test("scripted rogue converts a surprise kill into a physical vanish retreat",[&] {
        auto recipe=catalog.maps.front();recipe.relief=0;recipe.rolling_hills=false;
        const Terrain t(recipe,8147);World w(catalog,t,false);w.reinforce_rate=0;
        const auto at=[&](double z){return t.surface(t.space().from_fermi(0,z));};
        const auto bot=w.spawn("core:infiltrator",0,at(9)), foe=w.spawn("core:archer",1,at(7.3)), watcher=w.spawn("core:swordsman",2,at(14.2));
        require(bot && foe && watcher && w.teleport(bot,at(9)) && w.teleport(foe,at(7.3)) && w.teleport(watcher,at(14.2)),"Vanish fixture has exact ordinary native positions");
        w.set_ai(foe,false);w.set_ai(watcher,false);
        auto r=std::make_shared<Runtime>(catalog,t,catalog.bot_content);w.set_actor_control_source(r);
        Json trace=Json::array();
        for(unsigned tick=0;tick<55 && !w.stats().sneak_vanishes;++tick) {
            w.step();const auto *a=w.inspect(bot);if(!a)break;
            trace.push_back({{"tick",tick},{"sneaking",a->sneaking},{"phase",int(a->weapon.phase)},
                {"vanish_ready",a->sneak_vanish_ready},{"enemy_health",w.inspect(foe)?w.inspect(foe)->values.health():0.},
                {"position",r->observe(w,bot).at("self").at("position")},{"reason",r->diagnostics(bot)?r->diagnostics(bot)->reason:""}});
        }
        write(output/"strategy-vanish.json",Json{{"openers",w.stats().sneak_openings},{"vanishes",w.stats().sneak_vanishes},
            {"trace",trace},{"snapshot",r->observe(w,bot)},{"memory",r->diagnostics(bot)->memory}}.dump(2));
        require(w.stats().sneak_openings==1 && !w.inspect(foe) && w.stats().sneak_vanishes==1,"Scripted surprise kill earns and spends its native vanish reset");
        const auto before=t.space().dist(w.inspect(bot)->position,w.inspect(watcher)->position);
        for(unsigned tick=0;tick<12;++tick)w.step();
        require(w.inspect(bot)->sneaking && t.space().dist(w.inspect(bot)->position,w.inspect(watcher)->position)>before+.2,"Rogue makes real retreat motion during regained concealment");
    });
}
}
