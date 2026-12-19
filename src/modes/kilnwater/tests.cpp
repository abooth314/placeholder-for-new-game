#include "modes/kilnwater/match.hpp"
#include "modes/kilnwater/audit.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace curved;
using namespace curved::kilnwater;

namespace {

void check(bool ok, std::string_view context) {
    if (!ok)
        throw std::runtime_error(std::string(context));
}

void advance(Match &match, Tick ticks) {
    for (Tick i = 0; i < ticks; ++i)
        match.step();
}

void move(World &world, Handle body, h3::Vec goal, std::string_view label, double tolerance = .43) {
    const auto &space = world.terrain().space();
    for (unsigned i = 0; i < 900; ++i) {
        const auto *actor = world.inspect(body);
        check(actor, label);
        if (space.dist(actor->position, goal) < tolerance) {
            world.player_intent({.target = {}});
            return;
        }
        const auto axes = space.frame(actor->position);
        const auto direction = space.log(space.ground(actor->position), space.ground(goal));
        const double east = space.dot(direction, axes.east), north = space.dot(direction, axes.north);
        const double norm = std::max(.28, std::hypot(east, north));
        world.player_intent({.east = east / norm, .north = north / norm, .target = {},
                             .facing_yaw = std::atan2(east, north), .facing = true});
        world.step();
    }
    const auto actual = space.fermi(world.inspect(body)->position), target = space.fermi(goal);
    for (const auto &point : {actual, target})
        std::cerr << '[' << point[0] << ", " << point[1] << ", " << point[2] << "] ";
    const auto feet = world.inspect(body)->position;
    std::cerr << "terrain=" << world.terrain().height(feet) << " airborne=" << world.inspect(body)->airborne << '\n';
    const auto direction=space.log(feet,goal);
    const auto next=space.exp(feet,direction*(.13/space.norm(direction)));
    const double radius=world.catalog().units.at(world.inspect(body)->base).radius;
    std::cerr<<"Body radius "<<radius<<" supported "<<world.supported(feet,radius)<<'\n';
    for(const auto &object:world.objects())if(object.enabled && space.dist(next,object.position)<object.collision_bound+5.)
        for(std::size_t i=0;i<object.colliders.size();++i) {
            auto test=object;test.colliders={object.colliders[i]};test.geometry={};
            if(object_body_overlap(test,space,space.offset(next,0.,body_step_clearance(radius),0.),radius,1.9-body_step_clearance(radius))) {
                const auto &c=object.colliders[i];
                std::cerr<<"Contact "<<object.name<<" shape "<<i<<" center "<<c.center[0]<<','<<c.center[1]<<','<<c.center[2]
                         <<" half "<<c.half[0]<<','<<c.half[1]<<','<<c.half[2]<<'\n';
            }
        }
    check(false, label);
}

void place(World &world, Handle actor, h3::Vec point, std::string_view label) {
    if(!world.teleport(actor,point)) {
        const auto uv=world.terrain().space().fermi(point);
        std::cerr<<"Placement "<<label<<" requested "<<uv[0]<<','<<uv[1]<<','<<uv[2]
                 <<" ground "<<world.terrain().height(point)<<" supported "<<world.supported(point,.48)
                 <<" clear "<<world.position_clear(point,.48,actor)<<'\n';
        const auto &space=world.terrain().space();
        for(const auto &object:world.objects())
            if(object.enabled && space.dist(point,object.position)<object.collision_bound+5. &&
               object_body_overlap(object,space,space.offset(point,0.,body_step_clearance(.48),0.),.48,1.9-body_step_clearance(.48)))
                std::cerr<<"Collider "<<object.base<<" / "<<object.name<<'\n';
        check(false,label);
    }
    if(world.terrain().space().dist(point,world.inspect(actor)->position)>=.34) {
        const auto wanted=world.terrain().space().fermi(point),actual=world.terrain().space().fermi(world.inspect(actor)->position);
        std::cerr<<"Snap "<<label<<" wanted "<<wanted[0]<<','<<wanted[1]<<','<<wanted[2]<<" actual "
                 <<actual[0]<<','<<actual[1]<<','<<actual[2]<<" ground "<<world.terrain().height(point)<<'\n';
        check(false,label);
    }
}


void coast_and_settlements(const Catalog &catalog,const Battlefield &field) {
    const auto &space=field.terrain.space();
    // Three source house-smoke emitters have no static geometry. They remain
    // reference records rather than becoming unrelated solid/native props.
    check(structures().size()==286 && field.structure_count==286 && field.scenery_count>17000 && field.furnishing_count==1048,
          "complete placed structure inventory and selected primary furnishing sets");
    check(structure(10268971).site.north-structure(9860326).site.north>460 &&
          structure(10268971).site.west<structure(9860326).site.west-190,
          "northeastern mill settlement, southern coastal town; rejected west/east channel removed");
    const auto span=space.dist(field.source_surface(1834.07117,1077.63721),field.source_surface(2671.62427,744.13196));
    check(span>480 && span<560,"native start span is measured independently of chart subtraction");
    for(int i=0;i<12;++i) {
        check(field.terrain.within_boundary(field.surface(perimeter_site(i,.9))) &&
              !field.terrain.within_boundary(field.surface(perimeter_site(i,1.4))),"twelve authored native perimeter closures");
    }
    World world(catalog,field.terrain,false,4,std::span(field.props),false);
    world.combat=world.ai=false;world.reinforce_rate=0;world.set_fast_forward(true);
    for(const auto &start:field.starts)world.set_prop_enabled(world.objects()[start.barrier].handle,false);
    const auto body=world.spawn(roles[0],0,field.source_surface(2090,1040));
    check(body && world.possess(body),"source corridor traversal actor");
    const auto point=[&](unsigned id,double x,double y,double z){return field.landmark_point(id,x,y,z);};
    const auto walk=[&](unsigned id,std::array<double,3> from,std::array<double,3> to,const char *label) {
        const auto requested=point(id,from[0],from[1],from[2]);
        const auto start=!world.supported(requested,.48) && std::abs(space.height(requested)-field.terrain.height(requested))<.5?
            field.terrain.surface(requested):requested;
        place(world,body,start,label);
        move(world,body,point(id,to[0],to[1],to[2]),label);
    };
    for(const unsigned id:{9861235u,9861236u,10268969u,10268970u}) {
        walk(id,{-1.54,-15.,0.},{-1.54,-4.7,4.10},"raised house approach and doorway");
        check(world.indoors(world.inspect(body)->position) && !world.use_mount(body),"house enclosure gates mounting");
        move(world,body,point(id,0,2,4.10),"house interior floor");
        std::cout<<"House "<<id<<" native entry and room\n";
    }
    for(const unsigned id:{9861238u,10268971u}) {
        walk(id,{11.72,-11.,-2.2},{11.72,-5.5,-.5},"two storey entry");
        move(world,body,point(id,3.,-1.6,-.5),"living room portal");
        // The mill's source broken barrel sits behind the stair. Enter the
        // extended native lower flight from its clear room-facing side.
        move(world,body,point(id,-1.9,-3.,-.5),"stair approach around source furnishing");
        move(world,body,point(id,-1.9,-5.5,.20),"measured stair foot");
        move(world,body,point(id,6.4,-5.5,4.26),"measured living room stair");
        move(world,body,point(id,12.24,2.9,4.26),"upstairs landing");
        move(world,body,point(id,12.24,10.,4.26),"upper back room portal");
        check(world.indoors(world.inspect(body)->position),"upper back room enclosure");
        std::cout<<"Two storey "<<id<<" living room stair and upper back room\n";
    }
    for(const unsigned id:{9861238u,10268971u}) {
        check(!world.visible_at(point(id,-3.,0.,3.3),point(id,-3.,0.,15.)),"low-wing thatch shell blocks vertical sight");
        check(!world.visible_at(point(id,13.,10.,8.0),point(id,13.,10.,18.)),"principal Y-ridge roof closes upper room");
    }
    walk(9860326,{24.8,-2.62,-1.1},{12.,-2.62,.423},"inn recessed entry and hall");
    move(world,body,point(9860326,0,2,.423),"inn common room");
    walk(9860326,{-4.,12.4,.423},{-10.6,12.4,3.65},"inn return stair first flight");
    move(world,body,point(9860326,-12.2,12.4,3.65),"inn landing first turn");
    move(world,body,point(9860326,-12.2,7.,3.65),"inn stair landing turn");
    move(world,body,point(9860326,-4.2,7.,7.294),"inn return stair second flight");
    move(world,body,point(9860326,-1.5,9.3,7.294),"inn upper gallery");
    move(world,body,point(9860326,8.,9.3,7.294),"inn room one doorway");
    walk(9860326,{-19.6,-7.18,.423},{-32.8,-7.18,-6.37},"inn measured cellar descent");
    move(world,body,point(9860326,-32.8,-3.,-6.37),"inn cellar bottom turn");
    move(world,body,point(9860326,-28.,4.,-6.37),"inn cellar room");
    check(world.indoors(world.inspect(body)->position) && field.terrain.underground(world.inspect(body)->position),
          "inn cellar is a real buried room");
    walk(10268972,{31.3,0,-1.},{19.,0,1.94},"chapel front stairs and door");
    move(world,body,point(10268972,-3.,0,1.94),"chapel long aisle");
    walk(10268968,{-2.35,-18.,-.1},{-2.35,-10.2,1.86},"southern barn entrance");
    move(world,body,point(10268968,5.8,-10.2,1.86),"barn entry around source barrel");
    move(world,body,point(10268968,5.8,5.7,1.86),"barn clear aisle");
    // Broken-barrel model 199567 at local (2.29,5.36) is a retained source
    // obstacle. Walk around its real footprint into the western interior.
    move(world,body,point(10268968,5.8,2.5,1.86),"barn furnishing approach");
    move(world,body,point(10268968,-2.,2.5,1.86),"barn route around broken barrel");
    move(world,body,point(10268968,-2.,5.7,1.86),"barn interior");
    walk(9861239,{-11.,-1.42,-.5},{-35.,-1.42,.998},"town hall vestibules");
    move(world,body,point(9861239,-36.,-15.92,.998),"town hall tower-base turn");
    move(world,body,point(9861239,-51.,-15.92,.998),"town hall main hall entrance");
    walk(9871686,{42.,.15,-3.},{13.,.15,.06},"north tower approach");
    place(world,body,point(9871686,-11.7,0,.05),"round tower spiral foot");
    for(unsigned i=1;i<=32;++i) {
        const double angle=half_turn-i*half_turn/8.,radius=11.7-5.7*i/32.;
        move(world,body,point(9871686,radius*std::cos(angle),radius*std::sin(angle),.05+29.35*i/32.),"round tower spiral stair "+std::to_string(i));
    }
    move(world,body,point(9871686,-.1,-4.7,29.54),"tower central final stair approach");
    move(world,body,point(9871686,-.61,5.7,34.31),"tower open crown stair");
    check(!world.indoors(world.inspect(body)->position),"exposed upper lookout is outdoors");
    for(const double level:{16.,25.,32.})for(unsigned i=0;i<16;++i) {
        const double angle=i*half_turn/8.;
        check(!world.visible_at(point(9871686,40*std::cos(angle),40*std::sin(angle),level),
                                point(9871686,0.,0.,level)),"round tower shell closes radial lines of sight above its doorway");
    }
    // Raised bridge/deck supports remain separate from the river and sea beds.
    walk(9856985,{-16.8,0,.1},{0,0,.65},"river bridge supported approach");
    move(world,body,point(9856985,16.8,0,.1),"river bridge opposite bank");
    walk(9865495,{0.,-10.,.35},{0.,18.,.35},"coastal dock supported spine");
    move(world,body,point(9865495,0.,48.,.35),"dock head above sea");
    std::cout<<"Source layout: 286 structures, 12 perimeter sectors, native start span "<<span<<" m\n";
}

void water_mounts_and_classes(const Catalog &catalog,const Battlefield &field) {
    const auto &space=field.terrain.space();
    World world(catalog,field.terrain,false,4,std::span(field.props),false);
    world.combat=world.ai=false;world.reinforce_rate=0;world.set_fast_forward(true);
    for(const auto &start:field.starts)world.set_prop_enabled(world.objects()[start.barrier].handle,false);
    const auto dry=field.source_surface(2090.,1040.);
    const auto body=world.spawn(roles[0],0,dry);
    check(body && world.possess(body) && world.use_mount(body),"outdoor native class mount cast");
    for(Tick i=0;i<=limits::mount_cast_ticks;++i)world.step();
    check(world.inspect(body)->mount.riding(),"outdoor mount completes through ordinary fixed ticks");
    place(world,body,field.landmark_point(9861235,0,2,4.1),"mounted interior relocation");
    for(Tick i=0;i<=limits::indoor_dismount_ticks+1;++i)world.step();
    check(!world.inspect(body)->mount.riding() && !world.use_mount(body),"source house forces native indoor dismount");
    const auto sea=survey_site(1610.,1102.08333);
    const auto column=world.water_column(space.from_fermi(sea.west,sea.north));
    check(column.present && column.surface-column.bed>2.,"surveyed coastal water has swimming depth");
    check(world.relocate_actor(body,space.from_fermi(sea.west,sea.north,column.surface-2.2)),"coastal swimming fixture placement");
    world.player_intent({});
    for(unsigned i=0;i<30;++i)world.step();
    check(world.inspect(body)->water.swimming() && world.inspect(body)->water.mouth_wet &&
          world.inspect(body)->water.breath.remaining<180.,"native immersion and breath in surveyed sea");
    world.player_intent({.swim_vertical=1});
    for(unsigned i=0;i<90;++i)world.step();
    check(!world.inspect(body)->water.mouth_wet,"native coastal resurfacing");
    const auto shore=field.source_surface(1705.,1102.08333);
    move(world,body,shore,"swim onto surveyed Southshore bank",.8);
    check(world.inspect(body)->water.mode==water::Mode::Dry,"surveyed coast exits to dry land");
    for(const auto source:std::array{std::array{2381.25,693.75},std::array{2177.08333,656.25}}) {
        const auto site=survey_site(source[0],source[1]);
        const auto river=world.water_column(space.from_fermi(site.west,site.north));
        check(river.present && river.surface-river.bed>1.8,"surveyed river retains its independent water surface and bed");
    }
    Match match(catalog,field);
    for(int team=0;team<teams;++team)
        for(std::size_t role=0;role<roles.size();++role)
            check(match.join(team,role) && match.world().inspect(match.world().possessed())->base==roles[role],
                  "both teams select every shared native class");
    std::cout<<"Native water: coastal swim, breath, resurface and shore exit; river columns; indoor mount rules; both teams/all classes\n";
}

void stages_ranks_and_waves(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field, {.staging = seconds(2), .wave = seconds(6)});
    auto &world = match.world();
    const auto &space = field.terrain.space();
    world.set_fast_forward(true);
    check(world.population() == 88 && world.factions()[0].alive == 44 && world.factions()[1].alive == 44,
          "forty fighters plus four guards per team");
    check(!match.possess(match.body(0, fighters)) && match.join(0, 3), "join a deployed class, guards stay NPCs");
    const auto player = world.possessed();
    check(!world.use_mount(player) && world.objects()[field.starts[0].barrier].enabled, "closed staging gate and mount admission");
    check(match.match_time() == 1800. && match.opens_in() == 2., "full match clock during staging");
    advance(match, seconds(2) - 1);
    check(match.phase() == Phase::Staging, "staging lasts to its exact tick");
    match.step();
    check(match.phase() == Phase::Battle && match.events().gates && !world.objects()[field.starts[0].barrier].enabled,
          "gate release toggles its native collider");
    world.ai = false;
    check(!match.supply_ready(0) && !world.objects()[field.supplies[0]].enabled, "field caches default to disabled");
    check(world.set_god(player, true), "controlled combat fixture");
    const auto caster = field.source_surface(2180.,1050.);
    const auto recipient = field.terrain.surface(space.offset(caster,0.,0.,5.3));
    place(world, player, caster, "rank casting position");

    const auto guard = match.body(1, fighters);
    place(world, guard, recipient, "guard scoring position");
    check(world.use_secondary(player, guard) && world.damage_actor(guard, 10000., 0) && !world.damage_actor(guard, 10000., 0),
          "native judgment tags a guard that can only die once");
    match.step();
    check(match.score()[0] == 1 && match.stats().guard_kills[0] == 1 && !match.honorable_kills(player),
          "guard score is separate from rank participation");
    for (unsigned i = 0; i < 10; ++i) {
        advance(match, seconds(7) + 1);
        const auto victim = match.body(1, i);
        place(world, victim, recipient, "fighter credit position");
        check(world.use_secondary(player, victim), "native Judgment hits fighter");
        check(world.inspect(victim) && world.damage_actor(victim, 10000., 0), "a team hit finishes the tagged fighter");
        match.step();
    }
    check(match.rank(player) == 1 && match.honorable_kills(player) == 10 && match.events().rank && match.score()[0] == 11,
          "ten tag participations earn rank without landing the final hit");
    const auto &values = world.inspect(player)->values;
    check(std::ranges::count_if(values.modifiers(), [](const auto &m) { return m.source == "kilnwater:field_rank"; }) == 3 &&
          std::abs(values.effective(Value::DamageMultiplier) - 1.01) < 1.e-6 &&
          std::abs(values.effective(Value::HealMultiplier) - 1.01) < 1.e-6,
          "rank composes damage, healing and health via source modifiers");
    check(match.stats().guard_returns == 1 && match.body(1, fighters) != guard, "guard returns in a new lifetime");

    check(world.kill(player), "environmental player death");
    match.step();
    check(match.awaiting_wave() && match.wave_in() > 0. && match.score() == std::array{11u, 0u},
          "uncredited death enters the timed resurrection queue");
    for (Tick i = 0; i < seconds(6) && match.awaiting_wave(); ++i)
        match.step();
    const auto returned = world.possessed();
    check(returned && returned != player && match.rank(returned) == 0 && match.stats().player_returns == 1 &&
          space.dist(world.inspect(returned)->position, field.graves[0]) < 28., "new lifetime at the team cairn resets rank and restores possession");
    check(match.score()[0] == 11 && match.match_time() < 1800., "clock advances with no passive score");
    std::cout << "Scoring: player/guard split, ten native tagged assists, one rank advance, guard return and player resurrection\n";
}

void geometry_probe(const Catalog &catalog,const Battlefield &field) {
    World world(catalog,field.terrain,false,4,std::span(field.props),false);
    world.ai=world.combat=false;
    const auto &space=field.terrain.space();
    for(const auto &start:field.starts)world.set_prop_enabled(world.objects()[start.barrier].handle,false);
    struct Probe{unsigned id;double x,y,z;};
    const std::array points{
        Probe{9861235,-1.54,-12,0},Probe{9861235,-1.54,-6,4.1},Probe{9861235,0,2,4.1},
        Probe{9861236,-1.54,-12,0},Probe{9861236,0,2,4.1},
        Probe{10268969,-1.54,-12,0},Probe{10268969,0,2,4.1},Probe{10268970,-1.54,-12,0},Probe{10268970,0,2,4.1},
        Probe{9861238,11.72,-11,-2.2},Probe{9861238,11.72,-5.5,-.5},Probe{9861238,-1,-5.5,-.5},
        Probe{9861238,6.4,-5.5,4.26},Probe{9861238,12.24,10,4.26},
        Probe{10268971,11.72,-11,-2.2},Probe{10268971,11.72,-5.5,-.5},Probe{10268971,-1,-5.5,-.5},
        Probe{10268971,6.4,-5.5,4.26},Probe{10268971,12.24,10,4.26},
        Probe{9860326,23,-2.62,-1.1},Probe{9860326,10,-2.62,.423},Probe{9860326,0,2,.423},
        Probe{9860326,-4,12.4,.423},Probe{9860326,-10.6,12.4,3.65},Probe{9860326,-10.6,7,3.65},
        Probe{9860326,-4.2,7,7.294},Probe{9860326,1.2,7,7.294},Probe{9860326,8,9.3,7.294},
        Probe{9860326,-19.6,-7.18,.423},Probe{9860326,-32.8,-7.18,-6.37},Probe{9860326,-28,4,-6.37},
        Probe{10268972,31.3,0,-1},Probe{10268972,19,0,1.94},Probe{10268972,-3,0,1.94},
        Probe{10268968,-2.35,-18,-.1},Probe{10268968,-2.35,-8,1.86},Probe{10268968,0,8,1.86},
        Probe{9861239,-11,-1.42,-.5},Probe{9861239,-35,-1.42,.998},Probe{9861239,-36,-15.92,.998},Probe{9861239,-46,-15.92,.998},
        Probe{9871686,42,.15,-3},Probe{9871686,13,.15,.05},Probe{9871686,-11.7,0,.05},Probe{9871686,-.61,5.7,34.31},
        Probe{9856985,-16.8,0,.1},Probe{9856985,0,0,.65},Probe{9865495,0,-10,.35},Probe{9865495,0,48,.35}};
    for(const auto &p:points) {
        auto point=field.landmark_point(p.id,p.x,p.y,p.z);
        const auto h=space.height(point),ground=field.terrain.height(point);
        bool supported=world.supported(point,.48);
        if(!supported && std::abs(h-ground)<.5)point=field.terrain.surface(point);
        const bool clear=world.position_clear(point,.48);
        std::cout<<p.id<<" ["<<p.x<<','<<p.y<<','<<p.z<<"] support="<<supported<<" clear="<<clear<<" grade-delta="<<h-ground;
        if(!clear)
            for(const auto &object:world.objects())
                if(object.enabled && space.dist(point,object.position)<object.collision_bound+5. &&
                    object_body_overlap(object,space,space.offset(point,0.,body_step_clearance(.48),0.),.48,1.9-body_step_clearance(.48)))
                {
                    std::cout<<" blocker="<<object.name;
                    for(std::size_t index=0;index<object.colliders.size();++index) {
                        auto test=object;test.colliders={object.colliders[index]};test.geometry={};
                        if(object_body_overlap(test,space,space.offset(point,0.,body_step_clearance(.48),0.),.48,1.9-body_step_clearance(.48))) {
                            const auto &c=object.colliders[index];
                            std::cout<<" shape="<<index<<" center("<<c.center[0]<<','<<c.center[1]<<','<<c.center[2]
                                     <<") half("<<c.half[0]<<','<<c.half[1]<<','<<c.half[2]<<')';
                        }
                    }
                }
        std::cout<<'\n';
    }
}

void endings_and_supplies(const Catalog &catalog, const Battlefield &field) {
    Match cap(catalog, field, {.target = 2, .staging = 1, .clock = 2, .field_supplies = true});
    auto &world = cap.world();
    check(cap.join(0, 0), "cap fixture possession");
    cap.step();
    world.ai = false;
    const auto player = world.possessed(), bot = cap.body(1, 6);
    const auto speed = world.inspect(player)->values.effective(Value::MoveSpeed);
    place(world, player, field.props[field.supplies[0]].position, "player Swiftness position");
    place(world, bot, field.props[field.supplies[1]].position, "bot Renewal position");
    check(world.damage_actor(bot, 40.), "wound bot for Renewal");
    const double health = world.inspect(bot)->values.health();
    cap.step();
    check(cap.events().supply && cap.stats().pickup_player == 1 && cap.stats().pickup_bot == 1 &&
          !cap.supply_ready(0) && !cap.supply_ready(1) && world.inspect(bot)->values.health() > health &&
          world.inspect(player)->values.effective(Value::MoveSpeed) > speed * 1.39,
          "both sides consume and apply the optional caches");
    check(world.damage_actor(cap.body(0, 9), 10000., 1) && world.damage_actor(cap.body(1, 0), 10000., 0) &&
          world.damage_actor(cap.body(1, 1), 10000., 0) && world.damage_actor(cap.body(0, 8), 10000., 1), "ordered simultaneous deaths");
    cap.step();
    check(cap.decision() == Decision::Cap && cap.winner() == 0 && cap.score() == std::array{2u, 1u},
          "first target reached wins on expiry tick and subsequent awards stop");
    const auto completed_at = cap.now();
    cap.step();
    check(cap.now() == completed_at && cap.score() == std::array{2u, 1u}, "frozen result cannot rescore");

    for (const bool winner : {false, true}) {
        Match timeout(catalog, field, {.staging = 1, .clock = 4});
        timeout.watch();
        timeout.step();
        timeout.world().ai = false;
        if (winner)
            check(timeout.world().damage_actor(timeout.body(0, 0), 10000., 1), "timeout lead");
        advance(timeout, 4);
        check(timeout.decision() == Decision::Clock && timeout.match_time() == 0. && timeout.winner() == (winner ? 1 : -1),
              "higher score wins at expiry, tied score draws");
    }
    std::cout << "Results: exact clock, cap-versus-time and same-tick ordering; optional native player and bot pickups\n";
}

void outbuilding_traversal(const Catalog &catalog,const Battlefield &field) {
    World world(catalog,field.terrain,false,4,std::span(field.props),false);
    world.combat=world.ai=false;world.reinforce_rate=0;world.set_fast_forward(true);
    for(const auto &start:field.starts)world.set_prop_enabled(world.objects()[start.barrier].handle,false);
    const auto body=world.spawn(roles[0],0,field.source_surface(2090,1040));
    check(body && world.possess(body),"secondary structure traversal actor");
    const auto point=[&](unsigned id,double x,double y,double z){return field.landmark_point(id,x,y,z);};
    const auto enter=[&](unsigned id,std::array<double,3> from,std::array<double,3> goal,const char *label){
        auto p=point(id,from[0],from[1],from[2]);
        if(!world.supported(p,.48))p=field.terrain.surface(p);
        place(world,body,p,label);move(world,body,point(id,goal[0],goal[1],goal[2]),label);
    };
    enter(9855393,{-15.,-4.2083,0.},{-8.,-4.2083,1.7558},"smithy raised entry");
    move(world,body,point(9855393,0.,0.,1.7558),"smithy clear workshop");
    move(world,body,point(9855393,8.,0.,1.7558),"smithy opposite portal");
    move(world,body,point(9855393,16.,0.,0.),"smithy opposite stair descent");
    check(!field.terrain.within_boundary(point(9855561,0.,0.,1.70)),"far lumbermill remains outside authored player closure");
    check(world.supported(point(9855561,0.,0.,1.70),.58),"far lumbermill floor support query");
    enter(9861230,{-2.35,-18.,-.1},{-2.35,-10.2,1.86},"Hillsbrad barn raised entrance");
    move(world,body,point(9861230,5.8,-10.2,1.86),"Hillsbrad barn approach around storage ledge");
    move(world,body,point(9861230,5.8,3.,1.86),"Hillsbrad barn clear side aisle");
    move(world,body,point(9861230,3.,3.,1.86),"Hillsbrad barn clear work floor");
    enter(9860819,{2.,-16.,0.},{2.,0.,0.},"broken greenhouse open frame");
    check(!world.indoors(world.inspect(body)->position),"broken greenhouse remains outdoors");
    enter(9860818,{-4.5,-15.,0.},{-4.5,-7.,1.84},"prison longhouse side stair");
    move(world,body,point(9860818,3.,0.,1.84),"prison longhouse raised hall");
    move(world,body,point(9860818,-4.5,7.,1.84),"prison longhouse opposite doorway");
    std::cout<<"Secondary traversal: smithy, Hillsbrad barn, broken greenhouse, raised longhouse; far lumbermill support query only\n";
}

void production_cap(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field, {.staging = 1, .wave = 1});
    match.watch();
    match.step();
    auto &world = match.world();
    world.ai = false;
    world.set_fast_forward(true);
    for (unsigned wave = 0; wave < 4; ++wave) {
        for (unsigned slot = 0; slot < fighters; ++slot)
            check(world.damage_actor(match.body(1, slot), 10000., 0), "target-score casualty and next wave");
        match.step();
    }
    check(match.decision() == Decision::Cap && match.score() == std::array{150u, 0u} && match.winner() == 0 &&
          match.match_time() > 1799., "native match settles exactly at the production target of 150");
    std::cout << "Default 150-point cap verified over four accelerated native waves\n";
}

void exercise(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field, {.clock = seconds(150)});
    auto &world = match.world();
    world.set_fast_forward(true);
    match.watch();
    const auto started = std::chrono::steady_clock::now();
    std::vector<double> times;
    while (match.phase() != Phase::Complete) {
        match.step();
        times.push_back(world.stats().last_tick_ms);
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    std::ranges::sort(times);
    std::cout << "Exercise: " << match.now() << " ticks in " << wall << " s wall, p50 " << times[times.size()/2]
              << " ms, p95 " << times[times.size()*95/100] << " ms, peak " << world.stats().peak_actors
              << " actors, score " << match.score()[0] << '-' << match.score()[1] << ", winner " << match.winner()
              << ", decision " << static_cast<int>(match.decision()) << ", hits " << world.stats().hits
              << ", shots " << world.stats().shots << ", heals " << world.stats().heals << ", paths " << world.stats().paths
              << ", route failures " << world.stats().path_failures << ", rank credits " << match.stats().rank_credits
              << ", returns " << match.stats().respawns << '\n';
    check(world.stats().peak_actors >= 88 && !world.stats().actor_overflow && world.stats().hits > 20 &&
          match.score()[0] + match.score()[1] > 5 && match.stats().respawns > 0, "unassisted full-force match engages and resurges");
}

} // namespace

int main(int argc, char **argv) try {
    if (argc < 2)
        throw std::runtime_error("Usage: curved_kilnwater_tests ROOT [--exercise]");
    const std::filesystem::path root(argv[1]);
    const auto pack = root / "src/modes/kilnwater/content";
    const auto catalog = load_catalog(root / "assets", {}, pack, id);
    if(argc>2 && std::string_view(argv[2])=="--placement-audit") {
        write_placement_audit(catalog,std::cout);return 0;
    }
    if(argc>2 && std::string_view(argv[2])=="--tower-support-audit") {
        write_tower_support_audit(catalog,std::cout);return 0;
    }
    if(argc>2 && std::string_view(argv[2])=="--probe") {
        geometry_probe(catalog,Battlefield{});return 0;
    }
    if (argc > 2 && std::string_view(argv[2]) == "--exercise") {
        exercise(catalog, Battlefield{});
        return 0;
    }
    const auto sessions = discover_sessions(root / "assets", {}, std::array{pack});
    check(std::ranges::any_of(sessions, [](const auto &session) { return session.id == id && session.native_rules == "kilnwater"; }),
          "battlefield discovered via its installed manifest");
    check(std::ranges::none_of(discover_sessions(root / "assets", {}, {}), [](const auto &session) { return session.id == id; }),
          "core and shared catalogs are independent of the optional mode");
    const Battlefield field;
    validate_placement_and_returns(catalog,field);
    std::cout<<"Placement audit: source-facing rosters, faction ownership, both complete dry supported resurrection waves\n";
    coast_and_settlements(catalog, field);
    outbuilding_traversal(catalog,field);
    water_mounts_and_classes(catalog, field);
    stages_ranks_and_waves(catalog, field);
    endings_and_supplies(catalog, field);
    production_cap(catalog, field);
    return 0;
} catch (const std::exception &error) {
    std::cerr << "Kilnwater Narrows: " << error.what() << '\n';
    return 1;
}
