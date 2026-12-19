#include "modes/stormglass/match.hpp"
#include "modes/stormglass/map_projection.hpp"
#include "bots/package.hpp"
#include "world/structure.hpp"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace curved;
using namespace curved::stormglass;
namespace fs = std::filesystem;

namespace {

void require(bool passed, std::string_view message) {
    if (!passed)
        throw std::runtime_error(std::string(message));
}

void advance(Match &match, Tick count) {
    for (Tick i = 0; i < count; ++i)
        match.step();
}

void place(Match &match, Handle body, h3::Vec dest, std::string_view label) {
    const auto &space = match.world().terrain().space();
    const bool admitted = match.world().teleport(body, dest);
    if (!admitted || space.dist(match.world().inspect(body)->position, dest) >= .28) {
        const auto [x, z, y] = space.fermi(dest);
        std::cerr << label << " fixture (" << x << ", " << z << ", " << y << ")\n";
        std::cerr<<"admitted "<<admitted<<" supported "<<match.world().supported(dest,.58)<<" legal "<<match.world().terrain().legal(dest)
                 <<" clear "<<match.world().position_clear(dest,.58,body)<<'\n';
        for(const auto &object:match.world().objects())
            if(object.enabled&&object_body_overlap(object,space,dest,.58,1.8))std::cerr<<"Blocked by "<<object.name<<'\n';
        for(const auto h:match.world().actors())if(h!=body) {
            const auto *a=match.world().inspect(h);
            if(a&&space.dist(a->position,dest)<2.)std::cerr<<"Nearby actor "<<h.ref<<" distance "<<space.dist(a->position,dest)<<'\n';
        }
        throw std::runtime_error(std::string(label) + " fixture lacks native support/clearance");
    }
}

void walk(Match &match, h3::Vec destination, Tick timeout, std::string_view label, bool sprint = false) {
    auto &world = match.world();
    const auto &space = world.terrain().space();
    h3::Vec last_position{};double last_health=0,last_vertical=0;bool last_airborne=false;
    for (Tick step = 0; step < timeout; ++step) {
        const auto *actor = world.inspect(world.possessed());
        if(!actor) {
            const auto p=space.fermi(last_position);
            std::cerr<<label<<" lost actor at "<<p[0]<<' '<<p[1]<<' '<<p[2]<<" health "<<last_health
                     <<" airborne "<<last_airborne<<" vertical "<<last_vertical<<" void deaths "<<match.stats().void_deaths<<'\n';
        }
        require(actor, "Traversal retained possession");
        last_position=actor->position;last_health=actor->values.health();last_airborne=actor->airborne;last_vertical=actor->vertical_speed;
        if (!actor->airborne && space.dist(actor->position, destination) < .32) {
            world.player_intent({.target = {}, .cancelled = true});
            std::cout << label << " reached after " << step << " ticks\n";
            return;
        }
        const auto direction = space.log(actor->position, destination);
        const auto frame = space.frame(actor->position);
        const double x = space.dot(direction, frame.east), z = space.dot(direction, frame.north);
        const double length = std::hypot(x, z);
        world.player_intent({.east = length > .04 ? x / length : 0., .north = length > .04 ? z / length : 0.,
                             .target = {}, .facing_yaw = std::atan2(x, z), .facing = true, .sprint = sprint});
        match.step();
    }
    const auto &actor = *world.inspect(world.possessed());
    const auto [x, z, y] = space.fermi(actor.position);
    const auto [tx, tz, ty] = space.fermi(destination);
    std::cerr << label << " at " << x << ' ' << z << ' ' << y << ", expected " << tx << ' ' << tz << ' ' << ty
              << ", airborne " << actor.airborne << ", vertical velocity " << actor.vertical_speed << '\n';
    std::cerr<<"Terrain at blocked feet "<<world.terrain().height(actor.position)<<'\n';
    const auto d=space.log(actor.position,destination);const auto f=space.frame(actor.position);
    const auto length=std::hypot(space.dot(d,f.east),space.dot(d,f.north));
    const auto next=space.exp(actor.position,(f.east*space.dot(d,f.east)+f.north*space.dot(d,f.north))*(.1/length));
    const auto candidate=world.walking_surface(next,actor.position,.58);
    std::cerr<<"Next support "<<bool(candidate)<<'\n';
    if(!candidate)for(const auto &object:world.objects())if(object.enabled&&!object.walk_surfaces.empty())
        for(const auto support:structure_supports(object,space,next))if(space.dist(support,actor.position)<1.) {
            std::cerr<<"Unadmitted floor "<<object.name<<' '<<space.height(support)<<'\n';
            const auto horizontal=space.dist(space.ground(actor.position),space.ground(next));
            const SupportRiseRange admission{actor.position,-.4-horizontal*.96,.27+horizontal*.96};
            std::cerr<<"Floor terrain "<<world.terrain().height(support)<<" body clear "<<world.terrain().body_clear(support,1.9)
                     <<" boundary "<<world.terrain().within_boundary(support)<<" rise "<<space.dot(space.log(actor.position,support),space.up(actor.position))
                     <<" horizontal "<<horizontal<<" admitted surfaces "<<structure_supports(object,space,next,0,&admission).size()<<'\n';
            std::vector<const WorldObject *> all;
            for(const auto &p:world.objects())all.push_back(&p);
            StructureIndex index;index.rebuild(world.terrain(),all,true);
            const auto near=index.query(next,.3);
            std::cerr<<"Indexed support object "<<(std::ranges::find(near,&object)!=near.end())<<" world clear "<<world.position_clear(support,.58,actor.handle)
                     <<" brute walking "<<bool(world.walking_surface(next,actor.position,.58,nullptr,&all))<<'\n';
            for(const auto &block:world.objects())
                if(block.enabled&&object_body_overlap(block,space,support,.58,1.9,true)) {
                    std::cerr<<"Floor blocked by "<<block.name<<'\n';
                    const auto frame=space.frame(block.position,block.yaw);const auto v=space.log(block.position,support);
                    std::cerr<<"Floor local "<<space.dot(v,frame.east)<<' '<<space.dot(v,frame.up)<<' '<<space.dot(v,frame.north)<<'\n';
                    for(const auto &c:block.colliders) {
                        WorldObject isolated;isolated.position=block.position;isolated.yaw=block.yaw;
                        isolated.collision_bound=block.collision_bound;
                        isolated.colliders={c};isolated.walk_surfaces=block.walk_surfaces;
                        if(object_body_overlap(isolated,space,support,.58,1.9,true))
                            std::cerr<<"Collider "<<c.center[0]<<' '<<c.center[1]<<' '<<c.center[2]<<" half "<<c.half[0]<<' '<<c.half[1]<<' '<<c.half[2]<<'\n';
                    }
                }
        }
    if(candidate) {
        const double radius=world.catalog().units.at(actor.base).radius;
        std::cerr<<"Actual radius "<<radius<<" clear "<<world.position_clear(*candidate,radius,actor.handle)<<'\n';
        std::cerr<<"Speed "<<actor.values.velocity<<" health "<<actor.values.health()<<'\n';
        for(const auto &other:world.actors())if(other!=actor.handle) {
            const auto *p=world.inspect(other);
            if(p&&space.dist(p->position,actor.position)<3.)std::cerr<<"Near walking body "<<other.ref<<'\n';
        }
        for(const auto &object:world.objects())
            if(object.enabled&&object_body_overlap(object,space,*candidate,radius,1.9,true)) {
                std::cerr<<"Next blocked by "<<object.name<<'\n';
                const auto axes=space.frame(object.position,object.yaw);const auto v=space.log(object.position,*candidate);
                std::cerr<<"local "<<space.dot(v,axes.east)<<' '<<space.dot(v,axes.up)<<' '<<space.dot(v,axes.north)<<'\n';
            }
    }
    throw std::runtime_error(std::string("Native walking route: ") + std::string(label));
}

void placement(const Catalog &catalog, const Battlefield &field) {
    const auto &h=field.terrain.space();
    const PaperMap paper(field.terrain);
    // Independent expected client coordinates: native order differs from the
    // community server's FR, BE, DR, MT enum. Do not derive these from the
    // generator or the runtime landmark table under test.
    constexpr std::array expected{
        std::array{-105.9656598,71.54041245},std::array{118.1161267,83.17058945},
        std::array{-116.8409528,-83.49394755},std::array{127.9270642,-80.81222305}};
    constexpr std::array<std::string_view,4> ids{"archive","shattercourt","copperwake","saffron"};
    for(std::size_t i=0;i<expected.size();++i) {
        const auto p=h.fermi(field.buildings[i].origin);
        require(landmarks[i].id==ids[i],"Stable site label and owning array order");
        require(std::abs(p[0]-expected[i][0])<.001&&std::abs(p[1]-expected[i][1])<.001,
                "Source identity stays in its measured quadrant");
        const auto uv=paper.project(h,field.courts[i]);
        require((uv[0]<.5)==(i==0||i==2)&&(uv[1]<.5)==(i<2),"Paper map preserves all site quadrants");
    }
    require(h.dist(field.courts[3],field.surface(landmarks[3].court))<6.,
            "Reachable Saffron delivery point remains close to its surveyed marker");
    require(h.dist(field.courts[1],field.surface(landmarks[1].court))<2.,
            "Reachable Shattercourt delivery point remains close to its surveyed marker");
    require(h.dist(field.courts[2],field.surface(landmarks[2].court))<2.,
            "Reachable Copperwake delivery point remains close to its surveyed marker");
    const auto a=paper.project(h,h.from_fermi(0.,0.));
    const auto e=paper.project(h,h.from_fermi(10.,0.));
    const auto n=paper.project(h,h.from_fermi(0.,10.));
    require(std::abs((e[0]-a[0])*paper.aspect()-(a[1]-n[1]))<1e-10,
            "Equal chart metre spacing has equal paper pixel length on both axes");
    const auto atlas=paper.atlas_u();
    require(atlas[0]>.04&&atlas[1]<.96,"Paper map crops the square atlas's east gutters");
    Match match(catalog,field);
    for(const auto &court:match.courts())require(court.owner==-1,"Normal queue starts with four neutral sites");
    for(std::size_t i=0;i<field.masts.size();++i)for(const auto index:field.masts[i]) {
        const auto &object=match.world().objects()[index];
        require(object.faction==-1&&object.name.starts_with(landmarks[i].name),"All three standards start neutral with their named owning site");
        require(h.dist(object.position,field.courts[i])<55.,"Ownership standard remains in its source base compound");
    }
    for(int team=0;team<teams;++team) {
        require((h.fermi(field.starts[team].origin)[1]>0)==(team==0),"Alliance north, Horde south");
        for(const int site:home_courts[team])
            require((h.fermi(field.courts[site])[1]>0)==(team==0),"AI home pair agrees with faction start");
    }
    require(catalog.factions[0].color[2]>catalog.factions[0].color[0]&&
            catalog.factions[1].color[0]>catalog.factions[1].color[2],"Source faction mapping retains blue north and red south");
    Rules fallback;fallback.preparation=1;
    Match wave(catalog,field,fallback);wave.world().ai=false;wave.watch();wave.step();wave.world().combat=false;
    std::array<Handle,teams> fallen{};
    for(int team=0;team<teams;++team) {
        fallen[team]=wave.fighter(team,0);
        require(wave.world().kill(fallen[team]),"Home-graveyard fallback casualty fixture");
    }
    advance(wave,fallback.resurrection_wave);
    for(int team=0;team<teams;++team) {
        const auto *actor=wave.world().inspect(wave.fighter(team,0));
        require(actor&&actor->handle!=fallen[team]&&h.dist(actor->position,field.launch_slot(team,0))<.3,
                "No-owned-base wave returns to the source starting shelf, not the lower landing");
        require(wave.respawn_site(team,actor->position)==-1,"Fallback fixture owns no objective graveyard");
    }
    std::cout<<"Placement, source/native index permutation, faction/home pairs and isotropic paper projection verified\n";
}

void geometry(const Catalog &catalog, const Battlefield &field) {
    Rules rules;
    rules.preparation = ticks(1.);
    Match match(catalog, field, rules);
    auto &world = match.world();
    world.ai = false;
    require(world.population() == 30, "Thirty rostered fighters");
    const auto &h = field.terrain.space();
    require(match.join(0, 1), "Join Aurora as Archer");
    const auto player = world.possessed();
    for (int team = 0; team < teams; ++team) {
        const auto &start = field.starts[team];
        require(!world.visible_at(start.point(h, 0, 5., 5.8), start.point(h, 0, 5., 9.8)), "Each closed gate blocks LOS");
        require(!world.visible_at(start.point(h,0,5.,0),start.point(h,14.,5.,0)) &&
                !world.visible_at(start.point(h,0,5.,0),start.point(h,0,5.,-10.)),
                "Preparation boundary encloses the shelf at the side and rear");
        for(std::size_t slot=0;slot<roster_size;++slot) {
            const auto *actor=world.inspect(match.fighter(team,slot));
            require(actor&&world.supported(actor->position,catalog.units.at(actor->base).radius),
                    "Every starting roster slot has actual rock support");
        }
    }
    const auto &closed=field.starts[0];
    place(match,player,closed.point(h,0.,launch_floor,7.),"Preparation boundary approach");
    for(Tick i=0;i<ticks(.65);++i) {
        const auto *actor=world.inspect(player);
        const auto d=h.log(actor->position,closed.point(h,0.,launch_floor,14.));
        const auto f=h.frame(actor->position);
        const double e=h.dot(d,f.east),n=h.dot(d,f.north),len=std::hypot(e,n);
        world.player_intent({.east=e/len,.north=n/len,.target={}});
        match.step();
    }
    const auto blocked=h.log(closed.origin,world.inspect(player)->position);
    require(h.dot(blocked,h.frame(closed.origin,closed.yaw).north)<8.85,
            "Actual player movement is stopped by the closed preparation boundary");
    world.player_intent({.target={},.cancelled=true});
    advance(match, rules.preparation - 1 - match.now());
    require(!world.combat && match.phase() == Phase::Preparation, "Full preparation countdown");
    match.step();
    require(world.combat && match.phase() == Phase::Battle, "Native match opened");
    world.combat = false;
    for (int team = 0; team < teams; ++team) {
        const auto &start = field.starts[team];
        require(world.visible_at(start.point(h, 0, 5., 5.8), start.point(h, 0, 5., 9.8)), "Release opens each gate");
        require(!world.supported(start.point(h,0,launch_floor,19.),.5),
                "No suspended stair or walking support bridges the start drop");
        for (const double x : {-6., 0., 6.}) {
            require(world.set_actor_value(player,Value::HealthCurrent,world.inspect(player)->values.effective(Value::MaxHealth)),
                    "Restore independent start-drop fixture health");
            place(match, player, start.point(h, x, launch_floor, 13.1), "Start rock edge");
            const double origin_height=h.height(world.inspect(player)->position);
            const double origin_health=world.inspect(player)->values.health();
            require(world.jump(player),"Native jump from start rock");
            bool fell=false,landed=false;
            for(Tick step=0;step<ticks(12.);++step) {
                const auto *actor=world.inspect(player);
                require(actor,"Jumping from the start rock retained the fighter");
                const auto destination=start.point(h,x,0.,40.);
                const auto d=h.log(actor->position,destination);
                const auto f=h.frame(actor->position);
                const double e=h.dot(d,f.east),n=h.dot(d,f.north),len=std::hypot(e,n);
                world.player_intent({.east=e/len,.north=n/len,.target={}});
                match.step();
                actor=world.inspect(player);
                require(actor,"Start rock drop did not kill the fighter");
                fell=fell || h.height(actor->position)<origin_height-2.;
                if(fell&&!actor->airborne) {landed=true;break;}
            }
            require(fell&&landed,"Start rock jump lands on the lower battlefield");
            std::cout<<(team==0?"Aurora":"Cinder")<<" start rock jump lane "<<x<<" landed; health lost "
                     <<origin_health-world.inspect(player)->values.health()<<'\n';
            require(world.supported(world.inspect(player)->position,.58),
                    "Start rock drop lands on ordinary walkable support, not a steep contact");
            const auto onward=field.terrain.surface(start.point(h,x,0.,30.));
            require(field.terrain.legal(onward),"Start landing connects to a legal field approach");
            walk(match,onward,ticks(14.),"Walk away from start landing");
        }
        place(match, player, start.point(h, .25, launch_floor, 2.0), "Open starting rock");
        require(world.jump(player), "Native jump on the opened starting rock");
        advance(match,ticks(1.6));
        require(world.inspect(player)&&!world.inspect(player)->airborne,"Jump returns to the supported starting rock");
    }
    for (std::size_t i = 0; i < field.bridges.size(); ++i) {
        const auto &span = field.bridges[i];
        const auto before = field.terrain.surface(span.deck(h, -span.half_length - 1.5));
        const auto after = field.terrain.surface(span.deck(h, span.half_length + 1.5));
        const auto center = span.deck(h, 0);
        require(world.supported(center, .36) && field.terrain.land_void(center), "Deck supports above open air");
        require(!world.visible_at(h.offset(center, 0, 2., 0), h.offset(center, 0, -2.3, 0)), "Deck stops a projectile sight trace");
        require(!world.visible_at(span.pose.point(h, 0., .65, 0), span.pose.point(h, spans[i].width * .72, .65, 0)),
                "Rail blocks the cross-deck sight trace");
        place(match, player, before, spans[i].name);
        walk(match, center, ticks(20.), std::string(spans[i].name) + " south approach");
        const auto beyond = span.deck(h, 0, spans[i].width * 1.7);
        for (Tick step = 0; step < ticks(2.); ++step) {
            const auto at = world.inspect(player)->position;
            const auto axes = h.frame(at);
            const auto d = h.log(at, beyond);
            const auto dx = h.dot(d, axes.east), dz = h.dot(d, axes.north);
            const auto length = std::hypot(dx, dz);
            world.player_intent({.east = dx / length, .north = dz / length, .target = {}});
            match.step();
            require(world.inspect(player), "Rail prevents falling through the side");
        }
        const auto rail_feet = world.inspect(player)->position;
        const auto frame = h.frame(span.pose.origin, span.pose.yaw);
        const auto across = h.dot(h.log(span.pose.origin, rail_feet), frame.east);
        require(across > 1. && across < spans[i].width * .5, "Actor reaches the rail and stays inside the bridge footprint");
        walk(match, center, ticks(5.), std::string(spans[i].name) + " retreat from blocked rail");
        walk(match, after, ticks(20.), std::string(spans[i].name) + " north approach");
        walk(match, center, ticks(20.), std::string(spans[i].name) + " north-to-midspan");
        walk(match, before, ticks(20.), std::string(spans[i].name) + " midspan-to-south");
    }
    const auto test_route = [&](std::size_t i, auto route, bool indoors, std::string_view label) {
        const auto &building = field.buildings[i];
        const auto at = [&](std::size_t j) { const auto [x, y, z] = route[j]; return building.point(h, x, y, z); };
        place(match, player, at(0), label);
        for (std::size_t j = 1; j < route.size(); ++j)
            walk(match, at(j), ticks(9.), std::string(label) + " station " + std::to_string(j));
        require(world.indoors(world.inspect(player)->position) == indoors, "Mount enclosure at the route destination");
        for (std::size_t j = route.size() - 1; j > 0; --j)
            walk(match, at(j - 1), ticks(9.), std::string(label) + " return " + std::to_string(j - 1));
    };
    const auto front = field.buildings[0].point(h, 0, 0, -28.);
    place(match, player, field.terrain.surface(front), "Archive exterior");
    walk(match, field.buildings[0].point(h, 0, .13, 4.), ticks(18.), "Archive field approach and front threshold");
    require(world.indoors(world.inspect(player)->position), "Archive lower room is indoors");
    require(!world.use_mount(player), "Archive blocks native mount command");
    test_route(0, archive_walk, true, "Archive lower chamber, wood walk and upper library");
    const auto &library=field.buildings[0];
    const auto bay_walk=[&](auto points,std::string_view name) {
        place(match,player,library.point(h,1.,21.38,19.),"Upper library bay approach");
        for(const auto p:points)walk(match,library.point(h,p[0],21.38,p[1]),ticks(9.),name);
        require(world.indoors(world.inspect(player)->position),"Projecting window bay remains enclosed");
    };
    bay_walk(std::array{std::array{0.,mage_center-9.},std::array{0.,mage_center-15.}},"Library front projecting bay");
    bay_walk(std::array{std::array{0.,mage_center+9.},std::array{0.,mage_center+15.}},"Library rear projecting bay");
    bay_walk(std::array{std::array{7.,mage_center-3.},std::array{12.,mage_center-3.},std::array{12.,mage_center},std::array{15.,mage_center}},"Library east projecting bay");
    bay_walk(std::array{std::array{0.,mage_center-8.1},std::array{-9.,mage_center-8.1},std::array{-9.,mage_center},std::array{-15.,mage_center}},"Library west projecting bay");
    place(match,player,field.terrain.surface(field.buildings[1].point(h,0,0,-14.)),"Shattercourt exterior");
    walk(match,field.buildings[1].point(h,0,1.82,-3.),ticks(12.),"Shattercourt front threshold");
    test_route(1, ruins_walk, false, "Shattercourt open shell");
    const auto &spire = field.buildings[3];
    place(match, player, field.terrain.surface(spire.point(h, 0, 0, -12)), "Saffron exterior");
    walk(match, spire.point(h, 0, .28, 2.5), ticks(9.), "Saffron vestibule");
    require(world.indoors(world.inspect(player)->position), "Saffron vestibule indoors");
    walk(match, field.terrain.surface(spire.point(h, 0, 0, -14.5)), ticks(12.), "Saffron front exit");
    require(!world.indoors(world.inspect(player)->position), "Saffron front approach outdoors");
    for(std::size_t i=0;i<2;++i) {
        const auto &hut=field.annexes[i];const auto &plan=annex_plans[i];
        const auto outside=field.terrain.surface(hut.point(h,0.,plan.floor,-plan.radius-5.));
        place(match,player,outside,"Ruin hut approach");
        walk(match,hut.point(h,0.,plan.floor,1.),ticks(12.),std::string(plan.id)+" entry");
        require(world.indoors(world.inspect(player)->position),"Ruin hut has native indoor ground room");
        walk(match,outside,ticks(12.),std::string(plan.id)+" exit");
        require(!world.indoors(world.inspect(player)->position),"Ruin hut approach is outdoors");
    }

    const auto tip = field.bridges[0].pose.point(h, -11.5, -8., 0);
    require(field.terrain.land_void(tip) && !field.terrain.solid_at(tip), "Void alongside span is open");
    for (const auto &site : {landmarks[0].court, landmarks[1].court, landmarks[2].court, landmarks[3].court}) {
        const auto p = field.surface(site);
        require(field.terrain.solid_at(h.offset(p, 0, -2, 0)), "Cliff volume under each court");
        require(!field.terrain.solid_at(h.offset(p, 0, -180, 0)), "Air below each island underside");
    }
    require(world.relocate_actor(player, tip), "Move the falling test fixture into the chasm");
    advance(match, ticks(8.));
    require(!world.inspect(player) && match.stats().void_deaths == 1, "Open void death uses the native actor lifecycle");
}

void objectives(const Catalog &catalog, const Battlefield &field) {
    const Rules normal;
    require(normal.target == 1500 && normal.resources == std::array{0, 2, 3, 4, 10} &&
            normal.delivery == std::array{0, 75, 85, 100, 500} && normal.resource_period == 60, "Pinned normal awards");
    auto rules = normal;
    rules.preparation = ticks(.4);
    rules.seconds_to_capture = 1.;
    rules.population_cap = 1;
    rules.pickup = ticks(.45);
    rules.delivery_reset = ticks(1.);
    rules.auto_return = ticks(2.);
    Match match(catalog, field, rules);
    auto &world = match.world();
    world.ai = false;
    require(match.join(0, 1), "Role deployment");
    const auto aurora = world.possessed(), cinder = match.fighter(1, 0);
    const auto second = match.fighter(0, 3), third = match.fighter(0, 5);
    advance(match, rules.preparation);
    world.combat = false;
    const auto &h = field.terrain.space();
    const auto on = [&](std::size_t site, double offset) {
        const auto p=h.offset(field.courts[site],offset,0,0);
        return world.walking_surface(p,field.courts[site],.58).value_or(field.terrain.surface(p));
    };
    const auto flag_at = [&](double x) {
        const auto p=h.offset(field.flag_home,x,0,0);
        return world.walking_surface(p,field.flag_home,.58).value_or(field.terrain.surface(p));
    };
    const auto scoring_tick = [&] {
        const auto before = match.stats().resource_ticks;
        for (Tick i = 0; i < normal.resource_period && match.stats().resource_ticks == before; ++i)
            match.step();
        require(match.stats().resource_ticks > before, "Periodic scoring tick");
    };
    scoring_tick();
    require(match.scores() == std::array{0, 0}, "Zero-base tick pays zero");
    place(match, aurora, on(0, -1.35), "Aurora tug presence");
    place(match, cinder, on(0, 1.35), "Cinder tug presence");
    advance(match, ticks(1.4));
    require(match.courts()[0].contested() && match.courts()[0].control == 0. && match.courts()[0].owner == -1,
            "Equal local population stalls a neutral contest");
    place(match, cinder, on(2, 2.), "Cinder claims Copperwake");
    advance(match, ticks(1.1));
    require(match.courts()[0].owner == 0 && match.courts()[2].owner == 1, "Each side secures a court");
    auto before = match.scores();
    scoring_tick();
    require(match.scores() == std::array{before[0] + 2, before[1] + 2}, "One base pays two per two seconds");
    place(match, second, on(1, -2.), "Second Aurora base");
    advance(match, ticks(1.1));
    before = match.scores();
    scoring_tick();
    require(match.scores() == std::array{before[0] + 3, before[1] + 2}, "Two bases pay three per two seconds");
    place(match, third, on(3, -2.), "Third Aurora base");
    advance(match, ticks(1.1));
    before = match.scores();
    scoring_tick();
    require(match.scores() == std::array{before[0] + 4, before[1] + 2}, "Three bases pay four per two seconds");
    require(match.respawn_site(0, field.courts[0]) == 0, "Safe owned court selects its graveyard");
    for(std::size_t i=0;i<field.masts.size();++i)for(const auto index:field.masts[i])
        require(world.objects()[index].faction==match.courts()[i].owner,"Every source-positioned standard follows its owning objective");
    place(match, cinder, on(0, 1.35), "Contested graveyard");
    match.step();
    require(match.courts()[0].contested() && match.respawn_site(0, field.courts[0]) != 0, "Hostile population closes the graveyard");
    place(match, cinder, on(2, 2.), "Cinder holds its court");

    place(match, aurora, flag_at(-2.05), "Pennant interaction reach");
    require(match.interact(aurora), "Start flag pickup");
    world.player_intent({.east = -1, .target = {}});
    advance(match, ticks(.42));
    world.player_intent({.target = {}, .cancelled = true});
    require(!match.channel() && match.stats().interrupts == 1, "Movement interrupts the channel");
    advance(match, rules.retry);
    place(match, aurora, flag_at(-2.05), "Second flag request");
    require(match.interact(aurora) && world.damage_actor(aurora, 4., 1), "Native health damage during channel");
    match.step();
    require(!match.channel() && match.stats().interrupts == 2, "Damage interrupts the channel");
    advance(match, rules.retry);
    require(match.interact(aurora), "Retry flag pickup");
    advance(match, rules.pickup - 1);
    require(match.channel() && match.flag().state == FlagState::Center, "No early pickup");
    match.step();
    require(match.flag().carrier == aurora && !world.use_mount(aurora), "Carrier pickup and mount restriction");
    place(match, aurora, on(2, -2.), "Enemy delivery zone");
    match.step();
    require(match.flag().carrier == aurora && !match.stats().deliveries, "Enemy ownership blocks delivery");
    const auto drop_at = world.inspect(aurora)->position;
    require(world.kill(aurora), "Native death of the carrier");
    match.step();
    require(match.flag().state == FlagState::Dropped && h.dist(drop_at, match.flag().point) < .25, "Death drops the pennant at supported feet");
    place(match, cinder, field.terrain.surface(h.offset(drop_at, 1.3, 0, -1.0)), "Dropped flag reach");
    require(!match.interact(cinder), "Drop lockout");
    advance(match, rules.retry);
    require(match.interact(cinder), "Opponent can recover the neutral pennant");
    advance(match, rules.pickup);
    require(match.flag().state == FlagState::Resetting && match.stats().deliveries == 1, "Owned court delivers immediately after re-pick");
    advance(match, rules.delivery_reset);
    require(match.flag().state == FlagState::Center, "Timed flag replacement at center");

    place(match, second, flag_at(-2.05), "Aurora renews the objective run");
    require(match.interact(second), "Aurora second pickup request");
    advance(match, rules.pickup);
    require(match.flag().carrier == second && match.interact(second), "Manual drop");
    advance(match, rules.auto_return);
    require(match.flag().state == FlagState::Center, "An untouched drop returns after the timeout");
    require(match.interact(second), "Take after auto return");
    advance(match, rules.pickup);
    const auto retained = match.scores()[0];
    const auto heartbeat = match.stats().resource_ticks;
    place(match, second, on(0, -1.35), "Three-base delivery");
    match.step();
    const auto delta = match.scores()[0] - retained - (match.stats().resource_ticks > heartbeat ? 4 : 0);
    require(delta == 100 && match.flag().state == FlagState::Resetting, "Measured three-base flag award is 100");
    advance(match, rules.resurrection_wave);
    require(match.stats().respawns > 0 && match.stats().yard_respawns > 0 && world.possessed() && world.possessed() != aurora,
            "Wave restores roster and possession at an owned graveyard");
    const auto renewed = world.possessed();
    require(world.damage_actor(renewed, 38.), "Native injury for Renewal fixture");
    const auto hurt = world.inspect(renewed)->values.health();
    place(match, renewed, field.supplies[0], "Renewal cache contact");
    match.step();
    require(world.inspect(renewed)->values.health() > hurt + 20. && !match.supply_available(0), "Renewal applies and is consumed");
    place(match, renewed, on(1, -2.), "Leave Renewal cache");
    advance(match, ticks(35.));
    require(match.supply_available(0), "Renewal replenishes");
    const auto speed = world.inspect(renewed)->values.effective(Value::MoveSpeed);
    place(match, renewed, field.supplies[1], "Swiftness cache contact");
    match.step();
    require(world.inspect(renewed)->values.effective(Value::MoveSpeed) >= 1.49 * speed, "Swiftness uses native value modifier");
    const auto damage = world.inspect(renewed)->values.effective(Value::DamageMultiplier);
    place(match, renewed, field.supplies[2], "Fury cache contact");
    match.step();
    require(world.inspect(renewed)->values.effective(Value::DamageMultiplier) >= 1.23 * damage, "Fury uses native value modifier");
    std::cout << "Normal scoring, tug/contest, graveyards, flag interrupts, death drop, +100, recovery and all three caches verified\n";
}

void ending(const Catalog &catalog, const Battlefield &field) {
    Rules rules;
    rules.target = 3;
    rules.preparation = 1;
    rules.population_cap = 1;
    rules.seconds_to_capture = .35;
    Match match(catalog, field, rules);
    match.world().ai = false;
    match.watch();
    match.step();
    match.world().combat = false;
    place(match, match.fighter(0, 0), field.courts[0], "First simultaneous scorer");
    place(match, match.fighter(1, 0), field.courts[2], "Second simultaneous scorer");
    advance(match, rules.resource_period - 1);
    require(match.scores() == std::array{0, 0}, "No early periodic score");
    match.step();
    require(match.scores() == std::array{2, 2}, "First periodic score");
    advance(match, rules.resource_period);
    require(match.scores() == std::array{3, 3} && match.phase() == Phase::Complete && match.winner() == -1,
            "Simultaneous finish clamps both awards and draws");
    const auto stopped = match.now();
    advance(match, 20);
    require(match.now() == stopped, "Complete stops simulation");

    rules.target = 40;
    rules.pickup = ticks(.25);
    Match delivery(catalog, field, rules);
    delivery.world().ai = false;
    require(delivery.join(0, 0), "Delivery cap fixture joins Aurora");
    delivery.step();
    const auto body = delivery.world().possessed();
    const auto &space = field.terrain.space();
    const auto near_flag=space.offset(field.flag_home,-2.05,0,0);
    place(delivery, body, delivery.world().walking_surface(near_flag,field.flag_home,.58).value_or(field.terrain.surface(near_flag)), "Zero-base flag claim");
    require(delivery.interact(body), "A team can take the pennant while it owns zero courts");
    advance(delivery, rules.pickup);
    place(delivery, body, field.courts[0], "Neutral site delivery fixture");
    delivery.step();
    require(delivery.flag().carrier == body && delivery.scores()[0] == 0, "A neutral court admits no flag delivery");
    advance(delivery, ticks(.40));
    require(delivery.phase() == Phase::Complete && delivery.winner() == 0 && delivery.scores() == std::array{40, 0} &&
            delivery.stats().deliveries == 1, "One-base pennant delivery caps the 75-point candidate award at 40");
}

void ambient(const Catalog &catalog,const Battlefield &field) {
    Rules rules;rules.preparation=1;rules.population_cap=1;rules.target=2;rules.seconds_to_capture=.3;
    Match match(catalog,field,rules);auto &world=match.world();world.ai=false;
    std::vector<std::size_t> effects;
    for(std::size_t i=0;i<world.objects().size();++i)if(world.objects()[i].base.starts_with("stormglass:rift_arc")) {
        effects.push_back(i);require(!world.objects()[i].enabled,"Ambient lightning starts hidden during deployment");
        require(world.objects()[i].colliders.empty()&&world.objects()[i].walk_surfaces.empty(),"Ambient flashes cannot own collision/support");
    }
    require(effects.size()==23,"All23 separately retained source lightning placements across six variants");
    match.watch();match.step();world.combat=false;
    std::vector<Tick> lit(effects.size()),dark(effects.size()),run(effects.size()),longest(effects.size());
    for(Tick step=0;step<ticks(18.);++step) {
        match.step();
        for(std::size_t i=0;i<effects.size();++i) {
            if(world.objects()[effects[i]].enabled){++lit[i];longest[i]=std::max(longest[i],++run[i]);}
            else {++dark[i];run[i]=0;}
        }
    }
    for(std::size_t i=0;i<effects.size();++i)require(lit[i]>0&&dark[i]>lit[i]*10&&longest[i]<=ticks(.2),"Lightning must flash briefly and clear, rather than persist as scenery");
    require(world.teleport(match.fighter(0,0),field.courts[0]),"Ambient result fixture reaches a normal objective");
    for(Tick step=0;step<ticks(6.)&&match.phase()!=Phase::Complete;++step)match.step();
    require(match.phase()==Phase::Complete,"Ambient fixture ends through normal scoring");
    for(const auto i:effects)require(!world.objects()[i].enabled,"Result clears ambient lightning");
    std::cout<<"Ambient native lightning: "<<effects.size()<<" non-colliding bindings flashed and cleared; first on/off ticks "<<lit[0]<<'/'<<dark[0]<<", longest "<<longest[0]<<"; source cadence unqualified\n";
}

void bot_cadence(const Catalog &catalog) {
    require(bool(catalog.bot_content), "Stormglass prepares the installed bot policies");
    const auto &package = *catalog.bot_content;
    const auto *policy = package.select("core:swordsman", "stormglass:aurora");
    require(policy && policy->id == "stormglass:scripted" &&
            package.select("core:swordsman", "stormglass:cinder") == policy,
            "Both Stormglass factions select the mode policy");
    auto parameters = policy->parameters;
    require(parameters.value("travel_decision_ticks", 0) == 4, "Quiet travel has a bounded cadence");
    parameters.erase("travel_decision_ticks");
    require(parameters == package.policies.at("core:scripted").parameters,
            "Stormglass retains all ordinary tactical parameters");

    MapRecipe recipe{.id = "test:stormglass-bot-cadence", .radius = 68, .relief = 0};
    recipe.geometry = h3::Geometry::Flat;
    recipe.generated_homes = catalog.factions.size();
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; },
                                  .trail = +[](double, double) { return 0.; }};
    const Terrain ground(recipe, 92217);
    const auto &space = ground.space();
    World world(catalog, ground, false, 4, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0;
    world.set_relation(0, 1, -1, true);
    const auto bot = world.spawn("core:swordsman", 0, ground.surface(space.from_fermi(0, 0)), 0.);
    require(bool(bot), "Cadence fixture deploys a native fighter");
    const auto home = ground.surface(space.from_fermi(-7, 0));
    const auto site = ground.surface(space.from_fermi(12, 0));
    const auto token = autonomous_object_id(AutonomousKind::Site, 9);
    bool carrying = true, traveling = false, channeling = false;
    unsigned uses = 0;
    world.set_autonomous_object_handlers([&](Handle, Handle, std::vector<AutonomousObject> &objects) {
        if (carrying) {
            objects.push_back({.id = autonomous_object_id(AutonomousKind::Stand, 1),
                .kind = AutonomousKind::Stand, .point = home, .team = 0,
                .knowledge = AutonomousKnowledge::Public, .use_radius = 2.});
        } else if (channeling) {
            objects.push_back({.id = autonomous_object_id(AutonomousKind::Flag, 1),
                .kind = AutonomousKind::Flag, .point = world.inspect(bot)->position,
                .knowledge = AutonomousKnowledge::Public, .occupied = true, .parent = bot.ref});
        } else {
            objects.push_back({.id = token, .kind = AutonomousKind::Site,
                .point = traveling ? site : world.inspect(bot)->position, .team = 1,
                .knowledge = AutonomousKnowledge::Public, .interactable = true, .use_radius = 2.});
        }
    }, [&](Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit) {
        require(pilot == bot && body == bot && id == token, "Native use keeps exact object and actor identity");
        ++uses;
        return true;
    }, [&](Handle) { return AutonomousMatchContext{.carrying = carrying}; });

    world.combat = false;
    world.step();
    auto report = world.actor_control_report(bot);
    require(report && report->policy == "stormglass:scripted" && report->reason == "Waiting for match" &&
            report->failures == 0, "Installed policy waits during preparation");
    world.combat = true;
    for (unsigned tick = 0; tick < 5; ++tick) {
        const auto before = world.actor_control_report(bot)->plans;
        world.step();
        require(world.actor_control_report(bot)->plans == before + 1, "A carrier replans each tick");
    }
    carrying = false;
    world.step();
    require(uses == 1 && world.actor_control_report(bot)->failures == 0,
            "An interaction immediately after carrying reaches native use admission");

    channeling = true;
    world.step();
    require(world.actor_control_report(bot)->reason == "Channeling observed object",
            "Channel fixture observes its owned object");
    const auto channel_plans = world.actor_control_report(bot)->plans;
    world.step();
    require(world.actor_control_report(bot)->plans == channel_plans + 1,
            "A stationary channel retains per-tick decisions");
    channeling = false;
    traveling = true;
    world.step();
    const auto planned = world.actor_control_report(bot)->plans;
    const auto start = world.inspect(bot)->position;
    const auto enemy_point = ground.surface(space.offset(start, 0, 0, 3.));
    const auto enemy = world.spawn("core:swordsman", 1, enemy_point, 0.);
    require(bool(enemy), "A hostile can enter a quiet travel observation interval");
    world.set_ai(enemy, false);
    const auto enemy_health = world.inspect(enemy)->values.health();
    for (unsigned tick = 0; tick < 3; ++tick) world.step();
    require(world.actor_control_report(bot)->plans == planned && space.dist(start, world.inspect(bot)->position) > .01,
            "Quiet travel holds a moving native command for three ticks");
    world.step();
    require(world.actor_control_report(bot)->plans == planned + 1,
            "A newly arrived hostile is observed within the four-tick cadence");
    for (unsigned tick = 0; tick < 3; ++tick) {
        const auto before = world.actor_control_report(bot)->plans;
        world.step();
        require(world.actor_control_report(bot)->plans == before + 1,
                "An observed hostile restores per-tick decisions");
    }
    for (unsigned tick = 0; tick < 180 && world.inspect(enemy) &&
         world.inspect(enemy)->values.health() >= enemy_health; ++tick) world.step();
    require(!world.inspect(enemy) || world.inspect(enemy)->values.health() < enemy_health,
            "Observed hostile receives a real native combat contact");
    require(world.actor_control_report(bot)->failures == 0, "Cadenced policy completes without Lua failures");

    World aid(catalog, ground, false, 4, std::span<const PropPlacement>{}, false);
    aid.reinforce_rate = 0;
    aid.set_autonomous_object_handlers([](Handle, Handle, std::vector<AutonomousObject> &) {});
    const auto healer = aid.spawn("core:cleric", 0, ground.surface(space.from_fermi(0, 0)), 0.);
    const auto patient = aid.spawn("core:swordsman", 0, ground.surface(space.from_fermi(0, 4)), 0.);
    require(healer && patient && aid.set_actor_value(patient, Value::HealthCurrent, 30),
            "Support fixture deploys a healer and an injured ally");
    aid.set_ai(patient, false);
    aid.combat = true;
    aid.step();
    for (unsigned tick = 0; tick < 3; ++tick) {
        const auto before = aid.actor_control_report(healer)->plans;
        aid.step();
        require(aid.actor_control_report(healer)->plans == before + 1,
                "An observed injured ally keeps the healer on per-tick decisions");
    }
    for (unsigned tick = 0; tick < 150 && aid.stats().heals == 0; ++tick) aid.step();
    require(aid.stats().heals > 0 && aid.inspect(patient)->values.health() > 30 &&
            aid.actor_control_report(healer)->failures == 0,
            "Mode policy produces native healing for a visible injured ally");
    std::cout << "Stormglass policy: held travel, bounded enemy response, native combat and healing, "
                 "channeling and immediate carrier interaction verified\n";
}

void bot_opening(const Catalog &catalog,const Battlefield &field,double seconds=70.,bool diagnostic=false) {
    Rules rules;rules.preparation=ticks(.5);
    Match match(catalog,field,rules);
    match.world().set_fast_forward(true);
    match.watch();
    for(Tick i=0;i<ticks(seconds);++i)match.step();
    const auto &s=match.stats();
    std::cout<<"Opening departures "<<s.departed[0]<<'/'<<s.departed[1]<<", site visits "
             <<s.visitors[0]<<'/'<<s.visitors[1]<<'/'<<s.visitors[2]<<'/'<<s.visitors[3]
             <<", void deaths "<<s.void_deaths<<", route failures "<<match.world().stats().path_failures<<'\n';
    const bool all_sites_visited=std::ranges::all_of(s.visitors,[](int count){return count>0;});
    if(diagnostic||s.departed[0]<15||s.departed[1]<15||!all_sites_visited)
        for(int team=0;team<teams;++team)
        for(std::size_t slot=0;slot<roster_size;++slot) {
            const auto handle=match.fighter(team,slot);
            if(const auto *actor=match.world().inspect(handle)) {
                const auto p=field.terrain.space().fermi(actor->position);
                const auto goal=field.terrain.space().fermi(actor->move_goal);
                const auto report=match.world().actor_control_report(handle);
                std::cout<<"Team "<<team<<" slot "<<slot<<" position "<<p[0]<<' '<<p[1]<<' '<<p[2]
                         <<" airborne "<<actor->airborne<<" speed "<<actor->values.velocity
                         <<" goal "<<goal[0]<<' '<<goal[1]<<' '<<goal[2]<<" path_failed "<<actor->path_failed
                         <<" components "<<actor->navigation_component<<'/'
                         <<field.terrain.component(field.terrain.nearest(actor->position))<<'/'
                         <<field.terrain.component(field.terrain.nearest(field.courts[home_courts[team][slot%2]]))
                         <<" supported "<<match.world().supported(actor->position,.58)
                         <<" terrain_legal "<<field.terrain.legal(actor->position)
                         <<" court_from_here "<<bool(match.world().walking_surface(field.courts[home_courts[team][slot%2]],actor->position,.58))
                         <<" court_from_itself "<<bool(match.world().walking_surface(field.courts[home_courts[team][slot%2]],field.courts[home_courts[team][slot%2]],.58))
                         <<" policy "<<(report?report->reason:"none")<<" error "<<(report?report->error:"")<<'\n';
            } else std::cout<<"Team "<<team<<" slot "<<slot<<" inactive\n";
        }
    if(diagnostic||!all_sites_visited) {
        const auto &issues=match.world().path_failure_details();
        for(std::size_t i=issues.size()>12?issues.size()-12:0;i<issues.size();++i) {
            const auto &issue=issues[i];
            const auto from=field.terrain.space().fermi(issue.from),to=field.terrain.space().fermi(issue.requested);
            std::cout<<"Route rejection "<<issue.reason<<" from "<<from[0]<<' '<<from[1]<<' '<<from[2]
                     <<" to "<<to[0]<<' '<<to[1]<<' '<<to[2]<<" reached "<<issue.search.reached_nodes<<'\n';
        }
    }
    if(!diagnostic) {
        require(s.departed[0]>=12&&s.departed[1]>=12,"Scripted fighters jump from both starts and reach the field");
        require(all_sites_visited,"Scripted fighters travel onward to all four bases");
        for(int team=0;team<teams;++team)for(std::size_t slot=0;slot<roster_size;++slot) {
            const auto report=match.world().actor_control_report(match.fighter(team,slot));
            require(report && report->policy=="stormglass:scripted" && report->plans>0 && report->failures==0,
                    "Each roster fighter executes the installed Stormglass policy without errors");
        }
    }
}

void bot_match(const Catalog &catalog, const Battlefield &field) {
    Rules rules;
    rules.target = 450;
    Match match(catalog, field, rules);
    match.world().set_fast_forward(true);
    match.watch();
    for (Tick i = 0; i < ticks(450.) && match.phase() != Phase::Complete; ++i) {
        match.step();
        if(i%ticks(30.)==0)if(const auto *carrier=match.world().inspect(match.flag().carrier)) {
            const auto p=field.terrain.space().fermi(carrier->position);
            std::cout<<"Carrier progress "<<i<<" ticks "<<p[0]<<' '<<p[1]<<' '<<p[2]
                     <<" route "<<carrier->waypoint<<'/'<<carrier->route.size()<<'\n';
        }
    }
    const auto &stats = match.stats();
    const auto &world = match.world();
    std::cout << "Bots " << match.now() << " ticks. Goals ";
    for (const auto visits : stats.visitors)
        std::cout << visits << ' ';
    std::cout << " flag visits " << stats.visits_to_flag[0] << '/' << stats.visits_to_flag[1]
              << ", departures " << stats.departed[0] << '/' << stats.departed[1] << ", takes " << stats.takes
              << ", deliveries " << stats.deliveries << ", captures " << stats.captures << ", respawns " << stats.respawns
              << ", score " << match.scores()[0] << '/' << match.scores()[1] << ", route failures " << world.stats().path_failures << '\n';
    if(const auto *carrier=world.inspect(match.flag().carrier)) {
        const auto p=field.terrain.space().fermi(carrier->position);
        std::cout<<"Carrier "<<carrier->handle.ref<<" team "<<carrier->faction<<" at "<<p[0]<<' '<<p[1]<<' '<<p[2]
                 <<" speed "<<carrier->values.velocity<<" state "<<state_name(carrier->state)<<" route "<<carrier->waypoint<<'/'<<carrier->route.size()<<'\n';
    }
    if (stats.departed[0] < 12 || stats.departed[1] < 12 || !stats.visits_to_flag[0] || !stats.visits_to_flag[1]) {
        const auto &space = field.terrain.space();
        for (const auto ref : world.actors()) {
            const auto &actor = *world.inspect(ref);
            const auto [ex, en, eh] = space.fermi(actor.position);
            const auto [tx, tn, th] = space.fermi(actor.tactical_order ? actor.tactical_order->destination : actor.position);
            const auto [gx, gn, gh] = space.fermi(actor.move_goal);
            std::cerr << "Fighter " << (ref.ref & 0xffff) << " at (" << ex << ", " << en << ", " << eh << ") toward ("
                      << tx << ", " << tn << ", " << th << "), moving " << actor.moving << ", route " << actor.waypoint
                      << '/' << actor.route.size() << ", goal (" << gx << ", " << gn << ", " << gh << "), speed "
                      << actor.values.velocity << ", blocked " << actor.blocked_at << ", state " << state_name(actor.state) << '\n';
        }
        for (const auto &issue : world.path_failure_details()) {
            const auto [ex, en, eh] = space.fermi(issue.from);
            const auto [tx, tn, th] = space.fermi(issue.requested);
            std::cerr << issue.reason << " at (" << ex << ", " << en << ", " << eh << ") toward (" << tx << ", " << tn
                      << ", " << th << "), starts " << issue.search.starts.size() << ", ends " << issue.search.finishes.size()
                      << ", reached " << issue.search.reached_nodes << '\n';
        }
    }
    require(stats.departed[0] >= 12 && stats.departed[1] >= 12, "Bots leave each launch through native navigation");
    require(std::ranges::all_of(stats.visitors, [](int count) { return count >= 2; }) &&
            stats.visits_to_flag[0] > 0 && stats.visits_to_flag[1] > 0, "Bots travel to all bases and center");
    require(stats.captures >= 4 && stats.takes > 0 && stats.deliveries > 0 && stats.respawns > 0,
            "Bots capture, carry, deliver and respawn in a bounded match");
    require(match.phase()==Phase::Complete,"Bounded bot match reaches its native score cap");
}

} // namespace

int main(int argc, char **argv) {
    try {
        const auto root = argc > 1 ? fs::path(argv[1]) : fs::current_path();
        const auto pack = root / "src/modes/stormglass/content";
        const auto assets = root / "assets";
        const auto sessions = discover_sessions(assets, {}, std::array{pack});
        require(std::ranges::any_of(sessions, [](const auto &s) {
            return s.id == session_id && s.native_rules == "stormglass" && s.scenario == session_id;
        }), "Battlefield is manifest discoverable");
        auto catalog = load_catalog(assets, {}, pack, session_id);
        const std::string_view section = argc > 2 ? argv[2] : "all";
        if (section == "survey") {
            auto recipe=field_recipe();recipe.layout->homes={{0.,0.},{0.,0.}};
            const Terrain t(recipe,370813,curvature);const auto &h=t.space();
            for(const auto &p:{launch_landings[0],launch_landings[1],landmarks[0].court,landmarks[1].court,
                               landmarks[2].court,landmarks[3].court,lens}) {
                const auto at=t.surface(h.from_fermi(p.east,p.north));const auto node=t.nearest(at);
                std::cout<<"Anchor "<<p.east<<' '<<p.north<<" height "<<h.height(at)<<" legal "<<t.legal(at)
                         <<" component "<<t.component(node)<<" snap "<<h.dist(at,t.nodes()[node].point)<<'\n';
            }
            for(int n=-250;n<=250;n+=10) {
                const auto at=t.surface(h.from_fermi(0.,n));const auto node=t.nearest(at);
                std::cout<<"Centerline "<<n<<" height "<<h.height(at)<<" legal "<<t.legal(at)<<" component "<<t.component(node)<<'\n';
            }
            return 0;
        }
        const Battlefield field(catalog);
        if (section == "court-route-probe" || section == "all") {
            World probe(catalog,field.terrain,false,1,std::span(field.props),false);
            const auto &h=field.terrain.space();
            for(int team=0;team<teams;++team) {
                const auto from=field.terrain.surface(field.starts[team].point(h,0.,0.,30.));
                const auto body=probe.spawn("core:swordsman",team,from,0.);
                require(bool(body),"Court route probe spawns on the landing");
                for(const int court:home_courts[team]) {
                    if(!probe.move_to(body,field.courts[court])) {
                        std::cerr<<"No exact route to court "<<court<<'\n';
                        for(double radius:{1.,2.,3.,4.,5.,6.,8.})for(int i=0;i<12;++i) {
                            const double angle=i*6.283185307179586/12.;
                            const double east=std::cos(angle)*radius,north=std::sin(angle)*radius;
                            const auto point=field.terrain.surface(h.offset(field.courts[court],east,0.,north));
                            if(!probe.move_to(body,point))continue;
                            const auto p=h.fermi(point);
                            std::cerr<<"Reachable offset "<<east<<' '<<north<<" distance "
                                     <<h.dist(field.courts[court],point)<<" point "<<p[0]<<' '<<p[1]<<' '<<p[2]<<'\n';
                            throw std::runtime_error("Court needs a reachable local adjustment");
                        }
                        throw std::runtime_error("No reachable court candidate within the local probe");
                    }
                    std::cout<<"Landing "<<team<<" to court "<<court<<" has a native route\n";
                }
                const auto flag_near=h.offset(field.flag_home,-2.05,0.,0.);
                const auto flag_approach=probe.walking_surface(flag_near,field.flag_home,.58)
                                             .value_or(field.terrain.surface(flag_near));
                require(probe.move_to(body,flag_approach),
                        "A full-size native fighter can route from the landing to the flag approach");
                std::cout<<"Landing "<<team<<" to central flag approach has a native route\n";
                require(probe.withdraw_actor(body),"Retire isolated court route probe");
            }
            if (section == "court-route-probe") return 0;
        }
        if (section == "spawn-probe") {
            World probe(catalog,field.terrain,false,teams*roster_size,std::span(field.props),false);
            const auto &h=field.terrain.space();
            for(int team=0;team<teams;++team) {
                const auto p=field.launch_slot(team,0);
                const auto ground=field.terrain.nearest(p),home=field.terrain.nearest(field.landings[team]);
                std::cout<<"Start "<<team<<" supported "<<probe.supported(p,.58)
                         <<" clear "<<probe.position_clear(p,.58)
                         <<" height "<<h.height(p)<<" terrain "<<field.terrain.height(p)
                         <<" nearest/home components "<<field.terrain.component(ground)<<'/'<<field.terrain.component(home)<<'\n';
                require(probe.supported(p,.58)&&probe.position_clear(p,.58),"Starting rock native support and clearance");
                require(bool(probe.spawn(roles[0],team,p)),"Starting rock spawn admission");
            }
            return 0;
        }
        if (section == "all" || section == "placement")
            placement(catalog, field);
        if (section == "all" || section == "geometry")
            geometry(catalog, field);
        if (section == "all" || section == "rules") {
            objectives(catalog, field);
            ending(catalog, field);
        }
        if (section == "all" || section == "ambient")
            ambient(catalog,field);
        if (section == "all" || section == "bot-cadence")
            bot_cadence(catalog);
        if (section == "opening")
            bot_opening(catalog,field);
        if (section == "opening-debug")
            bot_opening(catalog,field,45.,true);
        if (section == "all" || section == "bots")
            bot_match(catalog, field);
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
