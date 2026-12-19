#include "modes/saltwake/match.hpp"
#include "modes/saltwake/scenery-survey.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace curved;
using namespace curved::saltwake;

namespace {
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

struct Waypoint { double x, y, z; };

// Drive the ordinary possessed body through explicit local waypoints. This
// checks real movement, support and headroom, independently of the route
// graph's ability to discover the same turn through a small landing.
void walk(World &world, const Battlefield &field, Handle actor, h3::Vec anchor,
          double yaw, std::string_view label, const std::vector<Waypoint> &points) {
    const auto &space = field.terrain.space();
    const double radius = world.catalog().units.at(world.inspect(actor)->base).radius;
    const auto local = [&](const Waypoint &p) { return field.authored_local(anchor, yaw, p.x, p.y, p.z); };
    const auto start = local(points.front());
    const auto floor = world.walking_surface(start, start, radius);
    if (!floor || std::abs(space.height(*floor) - space.height(start)) > .4 || !world.teleport(actor, *floor)) {
        std::cout << label << ": start unavailable; support " << bool(floor);
        if (floor) std::cout << " height offset " << space.height(*floor) - space.height(start);
        std::cout << '\n' << std::flush;
        const double step=body_step_clearance(radius);
        const auto feet=space.exp(start,space.up(start)*step);
        unsigned shown=0;
        for(const auto &object:world.objects()) {
            if(!object.enabled || !object_body_overlap(object,space,feet,radius,1.9-step))continue;
            for(const auto &collider:object.colliders) {
                WorldObject single=object;single.colliders={collider};single.geometry={};
                if(object_body_overlap(single,space,feet,radius,1.9-step)) {
                    std::cout << "  start obstacle " << object.base << ' ' << object.name << " center "
                              << collider.center[0] << ',' << collider.center[1] << ',' << collider.center[2]
                              << " half " << collider.half[0] << ',' << collider.half[1] << ',' << collider.half[2] << '\n';
                    if(++shown==8)break;
                }
            }
            if(shown==8)break;
        }
        throw std::runtime_error("Circulation start has no expected clear support");
    }
    for (std::size_t waypoint = 1; waypoint < points.size(); ++waypoint) {
        const auto requested = local(points[waypoint]);
        const auto goal = world.walking_surface(requested, requested, radius);
        if (!goal || std::abs(space.height(*goal) - space.height(requested)) > .4) {
            std::cout << label << ": waypoint " << waypoint << " has no expected support; found " << bool(goal);
            if(goal)std::cout << " height offset " << space.height(*goal)-space.height(requested);
            std::cout << '\n' << std::flush;
            const double step=body_step_clearance(radius);
            const auto feet=space.exp(requested,space.up(requested)*step);
            unsigned shown=0;
            for(const auto &object:world.objects()) {
                if(!object.enabled||!object_body_overlap(object,space,feet,radius,1.9-step))continue;
                for(const auto &collider:object.colliders) {
                    WorldObject single=object;single.colliders={collider};single.geometry={};
                    if(object_body_overlap(single,space,feet,radius,1.9-step)) {
                        std::cout << "  waypoint obstacle " << object.base << ' ' << object.name << " center "
                                  << collider.center[0] << ',' << collider.center[1] << ',' << collider.center[2]
                                  << " half " << collider.half[0] << ',' << collider.half[1] << ',' << collider.half[2] << '\n';
                        if(++shown==8)break;
                    }
                }
                if(shown==8)break;
            }
            throw std::runtime_error("Circulation waypoint has no expected clear support");
        }
        for (unsigned tick = 0; tick < unsigned(650*world_scale) && space.dist(world.inspect(actor)->position, *goal) > .22; ++tick) {
            const auto position = world.inspect(actor)->position;
            const auto basis = space.frame(position);
            const auto delta = space.log(position, *goal);
            const double east = space.dot(delta, basis.east), north = space.dot(delta, basis.north);
            const double length = std::hypot(east, north);
            if (length < 1e-8) break;
            world.player_intent({.east = east / length, .north = north / length});
            world.step();
        }
        world.player_intent({});
        // A low step is traversed over several ticks; finish that validated
        // physical transition before requiring exact surface support.
        for (unsigned settle = 0; settle < 30 && world.inspect(actor)->step_target; ++settle)
            world.step();
        const auto *body = world.inspect(actor);
        const double remaining = space.dist(body->position, *goal);
        if (remaining > .22) {
            const auto basis = space.frame(anchor, yaw);
            const auto delta = space.log(anchor, body->position);
            std::cout << label << ": stopped at local " << space.dot(delta,basis.east) << ','
                      << space.dot(delta,basis.up) << ',' << space.dot(delta,basis.north)
                      << " waypoint " << waypoint << " remaining " << remaining << '\n' << std::flush;
            const auto desired = space.interpolate(body->position, *goal, .08);
            const auto support = world.walking_surface(desired, body->position, radius);
            const auto probe = support.value_or(desired);
            const double step = body_step_clearance(radius);
            const auto feet = space.exp(probe, space.up(probe)*step);
            std::cout << "  body radius " << radius << " next support " << bool(support) << '\n';
            unsigned shown = 0;
            for (const auto &object : world.objects()) {
                if (!object.enabled || !object_body_overlap(object, space, feet, radius, 1.9-step)) continue;
                for (const auto &collider : object.colliders) {
                    WorldObject single = object;
                    single.colliders = {collider};
                    single.geometry = {};
                    if (object_body_overlap(single,space,feet,radius,1.9-step)) {
                        std::cout << "  obstacle " << object.base << ' ' << object.name << " center "
                                  << collider.center[0] << ',' << collider.center[1] << ',' << collider.center[2]
                                  << " half " << collider.half[0] << ',' << collider.half[1] << ',' << collider.half[2] << '\n';
                        if (++shown == 12) break;
                    }
                }
                if (shown == 12) break;
            }
            throw std::runtime_error("Possessed body could not traverse the circulation route");
        }
        if (!world.supported(body->position, radius)) {
            std::cout << label << ": waypoint " << waypoint << " ended without support; airborne "
                      << body->airborne << " step target " << bool(body->step_target) << '\n' << std::flush;
            throw std::runtime_error("A completed circulation waypoint lost native support");
        }
    }
    std::cout << "PASS " << label << '\n' << std::flush;
}

// The surveyed prison drain has a surface shaft, not a verified staircase or
// clear surface outlet. Jump from its lip and allow ordinary gravity to land.
void enter_drain(World &world, const Battlefield &field, Handle actor, h3::Vec anchor, double yaw) {
    const auto &space=field.terrain.space();
    const double radius=world.catalog().units.at(world.inspect(actor)->base).radius;
    const auto near_lip=field.authored_local(anchor,yaw,0,0,2.7);
    const auto ground=field.terrain.surface(near_lip);
    const auto start=world.walking_surface(ground,ground,radius);
    const auto desired=field.authored_local(anchor,yaw,0,-3.48,0.70);
    const auto bottom=world.walking_surface(desired,desired,radius);
    check(start && bottom && space.dist(*bottom,desired)<.1 && world.teleport(actor,*start),
          "Drain shaft fixture could not reach its lip or bottom support");
    check(world.jump(actor), "Drain shaft fixture could not jump from its lip");
    bool fell=false,landed=false;
    for(unsigned tick=0;tick<600 && world.inspect(actor);++tick) {
        const auto *body=world.inspect(actor);
        fell |= body->airborne;
        const auto here=space.ground(body->position),target=space.ground(*bottom);
        const auto delta=space.log(here,target);
        const auto basis=space.frame(here);
        const double east=space.dot(delta,basis.east),north=space.dot(delta,basis.north);
        const double distance=std::hypot(east,north);
        if(distance>.14)world.player_intent({.east=east/distance,.north=north/distance});
        else world.player_intent({});
        world.step();
        body=world.inspect(actor);
        if(body && fell && !body->airborne && (world.supported(body->position,radius)||body->contact_support) &&
           space.dist(body->position,*bottom)<.8) { landed=true; break; }
    }
    world.player_intent({});
    if(!landed) {
        const auto *body=world.inspect(actor);
        if(body) {
            const auto d=space.log(anchor,body->position);
            const auto f=space.frame(anchor,yaw);
            std::cout << "drain-shaft stopped at " << space.dot(d,f.east) << ',' << space.dot(d,f.up)
                      << ',' << space.dot(d,f.north) << " airborne=" << body->airborne
                      << " contact=" << body->contact_support << " fell=" << fell << '\n';
        }
        throw std::runtime_error("A possessed body could not enter the source-backed prison shaft");
    }
    // The landing may initially be a physical contact, just below the exact
    // floor support. Prove that walking continues into the covered corridor.
    const auto corridor=field.authored_local(anchor,yaw,0,-3.48,2.5);
    bool progressed=false;
    for(unsigned tick=0;tick<300 && world.inspect(actor);++tick) {
        const auto here=world.inspect(actor)->position;
        const auto delta=space.log(here,corridor);
        const auto basis=space.frame(here);
        const double east=space.dot(delta,basis.east),north=space.dot(delta,basis.north);
        const double distance=std::hypot(east,north);
        if(space.dist(here,corridor)<.35 && !world.inspect(actor)->airborne && world.supported(here,radius)) {
            progressed=true;break;
        }
        if(distance<1e-8)break;
        world.player_intent({.east=east/distance,.north=north/distance});
        world.step();
    }
    world.player_intent({});
    if(!progressed) {
        if(const auto *body=world.inspect(actor)) {
            const auto d=space.log(anchor,body->position);
            const auto f=space.frame(anchor,yaw);
            std::cout << "drain-corridor stopped at " << space.dot(d,f.east) << ',' << space.dot(d,f.up)
                      << ',' << space.dot(d,f.north) << " airborne=" << body->airborne
                      << " contact=" << body->contact_support << '\n';
            const auto ahead=field.authored_local(anchor,yaw,0,-3.48,space.dot(d,f.north)/world_scale+.15);
            const auto floor=world.walking_surface(ahead,body->position,radius);
            std::cout << "next support=" << bool(floor) << " underground=" << field.terrain.underground(ahead)
                      << " terrain-clear=" << field.terrain.body_clear(ahead,1.9) << '\n';
            const auto step=body_step_clearance(radius);
            const auto feet=space.exp(ahead,space.up(ahead)*step);
            for(const auto &object:world.objects()) {
                if(!object.enabled||!object_body_overlap(object,space,feet,radius,1.9-step))continue;
                unsigned shown=0;
                for(const auto &collider:object.colliders) {
                    WorldObject single=object;single.colliders={collider};single.geometry={};
                    if(object_body_overlap(single,space,feet,radius,1.9-step)) {
                        std::cout << "  obstacle " << object.base << " center " << collider.center[0] << ','
                                  << collider.center[1] << ',' << collider.center[2] << " half "
                                  << collider.half[0] << ',' << collider.half[1] << ',' << collider.half[2] << '\n';
                        if(++shown==8)break;
                    }
                }
            }
        }
    }
    check(progressed,"Drain shaft landing could not continue into the covered corridor");
    std::cout << "PASS prison-drain-shaft-entry\n" << std::flush;
}

void routed_stair(World &world, const Battlefield &field, Handle actor, h3::Vec anchor, double yaw) {
    const auto &space=field.terrain.space();
    const double radius=world.catalog().units.at(world.inspect(actor)->base).radius;
    const auto point=[&](double x,double y,double z){return field.authored_local(anchor,yaw,x,y,z);};
    const auto first=point(1.324,.65,.9);
    const auto supported=world.walking_surface(first,first,radius);
    check(supported && world.teleport(actor,*supported),"Horde second stair route start unavailable");
    for(const auto candidate:{point(1.324,1.6975,-1.55),point(.60,2.745,-4.45),point(-.128,4.84,.9)}) {
        const auto goal=world.walking_surface(candidate,candidate,radius);
        check(goal && world.move_to(actor,*goal),"Horde second stair route was not admitted");
        for(unsigned tick=0;tick<1200 && world.inspect(actor) &&
                space.dist(world.inspect(actor)->position,*goal)>.42;++tick)
            world.step();
        if(!world.inspect(actor) || space.dist(world.inspect(actor)->position,*goal)>.42)
            throw std::runtime_error("Horde second stair routed movement did not reach its waypoint");
    }
    std::cout << "PASS horde-second-stair-routed\n" << std::flush;
}
}

int main(int argc, char **argv) {
    try {
        const std::filesystem::path root = argc > 1 ? argv[1] : std::filesystem::current_path();
        const std::string_view filter = argc > 2 ? argv[2] : "";
        const auto wanted = [&](std::string_view name) { return filter.empty() || name.find(filter) != std::string_view::npos; };
        auto catalog = load_catalog(root / "assets", {}, root / "src/modes/saltwake/content", session);
        LandscapeEvaluation landscape(catalog.landscape_content);
        const Battlefield field(catalog);
        Rules rules; rules.population_cap = 2; rules.preparation = 1;
        Match match(catalog, field, rules);
        auto &world = match.world();
        world.ai = false; match.watch(); match.step();
        for (unsigned team = 0; team < teams; ++team) {
            check(world.damage_prop(match.gates()[team][0].body, rules.gate_health, int(1-team)), "Open gate for stair fixture");
            match.step();
        }
        world.combat = false;
        const auto actor = match.fighter(0, 0);
        check(match.possess(actor), "Possess circulation fixture body");

        const auto &alliance = field.keeps[0];
        for (double side : {-1., 1.}) {
            const std::string label = side < 0 ? "alliance-left-wall-stair" : "alliance-right-wall-stair";
            if (wanted(label)) walk(world, field, actor, alliance.headquarters, alliance.hq_yaw, label,
                {{side*4.93,.56,3.0},{side*4.93,2.75,7.65},{side*4.93,2.88,8.08},
                 {side*5.72,2.88,8.08},{side*6.50,2.88,8.08},
                 {side*6.50,5.20,2.95},{side*6.50,2.88,8.08},
                 {side*5.72,2.88,8.08},{side*4.93,2.88,8.08},{side*4.93,.56,3.0}});
        }
        const auto &horde = field.keeps[1];
        if (wanted("horde-hall-stair")) walk(world, field, actor, horde.headquarters, horde.hq_yaw, "horde-hall-stair",
            {{-1.58,.65,.9},{-1.58,2.70,-4.0},{-.85,2.745,-4.45},{-.128,2.745,-4.0},
             {-.128,4.84,.9},{-.128,2.745,-4.0},{-.85,2.745,-4.45},{-1.58,2.745,-4.0},{-1.58,.65,.9}});
        if (wanted("horde-second-stair")) walk(world, field, actor, horde.headquarters, horde.hq_yaw, "horde-second-stair",
            {{1.324,.65,.9},{1.324,2.70,-4.0},{.60,2.745,-4.45},{-.128,2.745,-4.0},
             {-.128,4.84,.9},{-.128,2.745,-4.0},{.60,2.745,-4.45},{1.324,2.745,-4.0},{1.324,.65,.9}});
        if (wanted("horde-second-stair-routed")) routed_stair(world,field,actor,horde.headquarters,horde.hq_yaw);
        if (wanted("docks-ship-stair")) walk(world, field, actor, field.landmarks[1], docks_heading, "docks-ship-stair",
            {{0,2.204,-2.2},{2.3,2.204,-1.5},{2.3,4.52,-7.9},{2.3,4.6,-8.30},
             {2.3,4.52,-7.9},{2.3,2.204,-1.5},{0,2.204,-2.2}});
        if (wanted("docks-deck-hold")) walk(world, field, actor, field.landmarks[1], docks_heading, "docks-deck-hold",
            {{-.8,4.6,-8.8},{2.3,4.6,-8.3},{2.3,3.5086,-5.15},{2.3,2.204,-1.5},{1.,2.204,-2.2},{0,2.204,-2.2}});
        if (wanted("docks-aft-cabin")) walk(world, field, actor, field.landmarks[1], docks_heading, "docks-aft-cabin",
            {{0,2.204,-2.2},{0,2.204,-5.8},{.63,2.234,-7.3},{.63,2.234,-9.1},
             {.63,2.234,-7.3},{0,2.204,-5.8},{0,2.204,-2.2}});
        const auto &space=field.terrain.space();
        const auto dock_site=source_site(795.48503,-225.43099);
        const auto dock_root=field.authored_point(dock_site[0],dock_site[1],-4.86606*.22);
        const auto in_frame=[&](h3::Vec anchor, double yaw, h3::Vec point) {
            const auto basis=space.frame(anchor,yaw);
            const auto delta=space.log(anchor,point);
            return Waypoint{space.dot(delta,basis.east)/world_scale,space.dot(delta,basis.up)/world_scale,space.dot(delta,basis.north)/world_scale};
        };
        if (wanted("docks-shore-spine")) {
            const auto shore=in_frame(dock_root,0.,field.terrain.surface(field.authored_local(dock_root,0.,31.5,0,-14.1)));
            auto approach=in_frame(dock_root,0.,field.terrain.surface(field.authored_local(dock_root,0.,29.3,0,-14.1)));
            approach.y=std::max(approach.y,4.90);
            const auto crossing=[&](double z) {
                auto ground=in_frame(dock_root,0.,field.terrain.surface(field.authored_local(dock_root,0.,25.5,0,z)));
                ground.y=std::max(ground.y,4.415);
                return ground;
            };
            walk(world,field,actor,dock_root,0.,"docks-shore-spine",
                {shore,approach,crossing(-14.1),crossing(-15.2),
                 {21,3.84,-15.2},{21.4,3.84,-8},{21.4,3.84,16.3},
                 {21.4,3.84,-8},{21,3.84,-15.2},crossing(-15.2),crossing(-14.1),
                 approach,shore});
        }
        if (wanted("docks-lower-branch")) walk(world, field, actor, dock_root, 0., "docks-lower-branch",
            {{21.4,3.84,-8},{2,3.84,-7.8},{-3.9,3.84,-7.8},{-9.25,2.8,-7.8},
             {-19,2.8,-7.8},{-9.25,2.8,-7.8},{-3.9,3.84,-7.8},{2,3.84,-7.8},{21.4,3.84,-8}});
        if (wanted("docks-north-dogleg")) walk(world, field, actor, dock_root, 0., "docks-north-dogleg",
            {{21.4,3.84,16.3},{10,3.84,16.3},{2.3,3.84,16.3},{2.3,3.84,26.0},
             {-.2,3.84,26.0},{-2.6,3.84,26.0},{-6.3,3.84,26.0},{-6.3,3.84,29.4},
             {-6.3,3.84,26.0},{-2.6,3.84,26.0},{-.2,3.84,26.0},{2.3,3.84,26.0},
             {2.3,3.84,16.3},{10,3.84,16.3},{21.4,3.84,16.3}});
        if (wanted("docks-ship-gangway")) {
            const auto ship=[&](double x,double y,double z) {
                return in_frame(dock_root,0.,field.authored_local(field.landmarks[1],docks_heading,x,y,z));
            };
            walk(world,field,actor,dock_root,0.,"docks-ship-gangway",
                {{21.4,3.84,-29},{17,3.84,-29.25},{10,3.84,-29.25},
                 ship(7.6,3.84,3),ship(3.8,4.6,3),ship(2.6,4.6,3),
                 ship(3.8,4.6,3),ship(7.6,3.84,3),{10,3.84,-29.25},
                 {17,3.84,-29.25},{21.4,3.84,-29}});
        }
        if (wanted("refinery-hut-door")) walk(world, field, actor, field.landmarks[3], refinery_heading, "refinery-hut-door",
            {{1.35,.90,4.02},{1.8,1.12,4.02},{2.1,1.27,3.6},{3.4,1.87,3.6},{4.25,1.87,3.6},
             {3.4,1.87,3.6},{2.1,1.27,3.6},{1.8,1.12,4.02},{1.35,.90,4.02}});
        if (wanted("refinery-open-well")) {
            const auto &space=field.terrain.space();
            const auto sample=[&](double x,double z) {
                const auto point=field.authored_local(field.landmarks[3],refinery_heading,x,-1.61,z);
                const auto floor=world.walking_surface(point,point,.10);
                return floor && std::abs(space.dot(space.log(point,*floor),space.up(point)))<.03;
            };
            check(sample(2.5,-3.39),"Refinery deck beside the well lost support");
            check(!sample(4.8,-3.39),"Refinery well is covered by a deck-height support");
            std::cout << "PASS refinery-open-well\n" << std::flush;
        }
        if (wanted("quarry-banner-deck")) walk(world, field, actor, field.landmarks[4], 2.28638, "quarry-banner-deck",
            {{-2.95,-1.765,-9.35},{-2.2,-1.765,-7.6},{-3.8,-1.765,-5.2},
             {-4.15,-1.765,-4.5},{-4.15,-1.765,-1.42},{-4.15,-1.765,3.31},
             {-4.15,-1.765,7.70},{-4.15,-1.765,3.31},{-4.15,-1.765,-1.42},
             {-4.15,-1.765,-4.5},{-3.8,-1.765,-5.2},{-2.2,-1.765,-7.6},{-2.95,-1.765,-9.35}});
        if (wanted("quarry-shore-gangway")) {
            const auto shore=field.surface({66.,-120.});
            const auto ship=field.authored_local(field.landmarks[4],2.28638,-2.95,-1.765,-9.6);
            const auto frame=[&](h3::Vec p) { return in_frame(field.landmarks[4],2.28638,p); };
            walk(world,field,actor,field.landmarks[4],2.28638,"quarry-shore-gangway",
                {frame(shore),frame(space.interpolate(shore,ship,.25)),frame(space.interpolate(shore,ship,.5)),
                 frame(space.interpolate(shore,ship,.75)),frame(ship),{-2.95,-1.765,-9.35},
                 frame(ship),frame(space.interpolate(shore,ship,.75)),frame(space.interpolate(shore,ship,.5)),
                 frame(space.interpolate(shore,ship,.25)),frame(shore)});
        }
        if (wanted("quarry-port-pier")) walk(world,field,actor,field.landmarks[4],2.28638,"quarry-port-pier",
            {{-4.15,-1.765,7.7},{-6.2,-1.765,7.7},{-6.2,-4.51,1.7},
             {-6.2,-4.51,.8},{-7,-4.51,.8},{-8,-4.07,.8},{-8.55,-4.07,.8},
             {-8.55,-4.07,2.075},{-8.55,-4.07,.8},{-8,-4.07,.8},{-7,-4.51,.8},
             {-6.2,-4.51,.8},{-6.2,-4.51,1.7},{-6.2,-1.765,7.7},{-4.15,-1.765,7.7}});
        if (wanted("quarry-starboard-pier")) walk(world,field,actor,field.landmarks[4],2.28638,"quarry-starboard-pier",
            {{-4.15,-1.765,7.7},{-1.75,-1.765,7.7},{.55,-1.765,7.7},{.55,-4.51,1.7},
             {3,-4.51,2.075},{.55,-4.51,1.7},{.55,-1.765,7.7},{-1.75,-1.765,7.7},{-4.15,-1.765,7.7}});

        bool drain_seen = false;
        for (const auto &p : survey::scenery) {
            const std::string_view family(p.family);
            if (family != "prison_headquarters" && family != "prison_longhouse" &&
                family != "prison_drain" && family != "orc_bridge") continue;
            const auto site = source_site(p.north,p.west);
            const auto anchor = field.authored_point(site[0],site[1],p.up*.22);
            const double yaw = std::numbers::pi - p.yaw*std::numbers::pi/180.;
            if (family == "prison_headquarters" && wanted("prison-upper-stair")) walk(world, field, actor, anchor, yaw, "prison-upper-stair",
                {{-2.58,.65,1.9},{-2.58,2.90,-2.5},{-.5,2.90,-2.5},
                 {-2.58,2.90,-2.5},{-2.58,.65,1.9}});
            if (family == "prison_headquarters" && wanted("prison-entrance")) walk(world, field, actor, anchor, yaw, "prison-entrance",
                {{1.2,0,5.7},{1.2,.34,3.85},{1.2,.34,1.1},{.22,.34,1.1},
                 {.22,.65,2.2},{-.5,.65,2.2},{-2.58,.65,2.0},{-.5,.65,2.2},{.22,.65,2.2},{.22,.34,1.1},
                 {1.2,.34,1.1},{1.2,.34,3.85},{1.2,0,5.7}});
            if (family == "prison_longhouse") {
                for (double side : {-1., 1.}) {
                    const double z = side > 0 ? -2.93 : 2.67;
                    const std::string label = std::string(side < 0 ? "longhouse-west-entry-" : "longhouse-east-entry-")+p.id;
                    const auto ground = field.terrain.surface(field.authored_local(anchor, yaw, side*4.8, 0, z));
                    const auto basis = field.terrain.space().frame(anchor, yaw);
                    const auto delta = field.terrain.space().log(anchor, ground);
                    const Waypoint outside{field.terrain.space().dot(delta,basis.east)/world_scale,
                                           field.terrain.space().dot(delta,basis.up)/world_scale,
                                           field.terrain.space().dot(delta,basis.north)/world_scale};
                    if (wanted(label)) walk(world, field, actor, anchor, yaw, label,
                        {outside,{side*3.25,.125,z},{side*2.75,.375,z},{side*1.40,.375,z},
                         {side*2.75,.375,z},{side*3.25,.125,z},outside});
                }
            }
            if (family == "orc_bridge") {
                const std::string label = std::string("outlying-bridge-")+p.id;
                if (wanted(label)) walk(world, field, actor, anchor, yaw, label,
                    {{-6.2,.08,0},{6.2,.08,0},{-6.2,.08,0}});
            }
            if (family == "prison_drain" && !drain_seen) {
                drain_seen = true;
                if (wanted("prison-drain-shaft-entry")) enter_drain(world,field,actor,anchor,yaw);
                if (wanted("prison-drain")) walk(world, field, actor, anchor, yaw, "prison-drain",
                    {{0,-3.48,2.0},{0,-3.48,14.5},{0,-3.48,2.0}});
            }
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Saltwake circulation: " << error.what() << '\n';
        return 1;
    }
}
