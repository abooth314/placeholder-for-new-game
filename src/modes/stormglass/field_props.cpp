#include "modes/stormglass/art.hpp"
#include "modes/stormglass/recipe_builder.hpp"
#include <numbers>

namespace curved::stormglass {
namespace {

void launch(Catalog &catalog) {
    RecipeBuilder art("launch_deck", building_recipe_scale);
    // Footage shows an unbuilt rock shelf under the preparation dome. The
    // visible fractured skin is authored independently of its flat native
    // footing: players must actually leave the edge and fall to the field.
    const auto footing=[&](double z,double width,double length) {
        auto &part=art.box(xyz(0.,launch_floor-.22,z),xyz(width,.44,length),basalt,F::Mineral,true,A::Rubble);
        part.walkable=true;part.collision_only=true;
    };
    // Intersecting strips stay within the irregular visible perimeter, while
    // leaving ample shared space for the 15-person preparation roster.
    footing(-23.,22.,8.2);
    footing(-15.,32.,8.2);
    footing(-6.,37.,10.2);
    footing(3.,28.,8.2);
    footing(10.,18.,6.2);
    footing(13.75,14.,1.7);
    for(const auto &block:{std::array{0.,-6.,30.,24.,8.},std::array{-8.,-18.,21.,19.,14.}}) {
        auto &solid=art.box(xyz(0.,launch_floor+block[1],block[0]),xyz(block[2],block[4],block[3]),
                            basalt,F::Mineral,true,A::Rubble);
        solid.collision_only=true;
    }
    constexpr int segments=16;
    const auto rim=[](int i,double y,double scale) {
        i%=segments;
        const double angle=i*2*std::numbers::pi/segments;
        const double jagged=1.+.06*std::sin(i*2.43);
        return xyz(std::sin(angle)*20.4*scale*jagged,y,-8.+std::cos(angle)*24.*scale*jagged);
    };
    for(int i=0;i<segments;++i) {
        const auto top0=rim(i,launch_floor-.025,1.),top1=rim(i+1,launch_floor-.025,1.);
        const auto mid0=rim(i,launch_floor-10.,.91),mid1=rim(i+1,launch_floor-10.,.91);
        const auto low0=rim(i,launch_floor-29.,.40),low1=rim(i+1,launch_floor-29.,.40);
        const V top{.43f,.29f,.47f};
        const V side=i%3==0?V{.38f,.25f,.42f}:V{.33f,.22f,.38f};
        art.triangle(xyz(0.,launch_floor-.025,-8.),top0,top1,top).finish=F::Mineral;
        art.triangle(top0,mid1,top1,side).finish=F::Mineral;
        art.triangle(top0,mid0,mid1,side).finish=F::Mineral;
        art.triangle(mid0,low1,mid1,side).finish=F::Mineral;
        art.triangle(mid0,low0,low1,side).finish=F::Mineral;
        art.triangle(low0,xyz(-1.,launch_floor-43.,-7.),low1,side).finish=F::Mineral;
    }
    std::array<std::array<double,3>,20> lines{};std::size_t station=0;
    for(double lane:{-6.,-3.,0.,3.,6.})for(double z:{-4.35,0.,7.,13.1})
        lines[station++]={lane,launch_floor,z};
    art.route(lines);
    art.put(catalog);

    RecipeBuilder gate("launch_gate", building_recipe_scale);
    // Invisible solid perimeter is removed with the visible dome at release.
    for(double z:{-8.8,8.8})
        gate.box(xyz(0.,7.5,z),{25.f,8.f,.35f},glass,F::Plain,true,A::Rail).collision_only=true;
    for(double x:{-12.4,12.4})
        gate.box(xyz(x,7.5,0.),{.35f,8.f,17.8f},glass,F::Plain,true,A::Rail).collision_only=true;
    // A tiny non-solid accent keeps this collision recipe renderable.
    gate.beam({-0.1f,3.7f,8.8f},{.1f,3.7f,8.8f},.01,glass);
    gate.put(catalog);

    RecipeBuilder bubble("launch_bubble", building_recipe_scale);
    for(int i=0;i<24;++i) {
        const double a=i*std::numbers::pi/12., b=(i+1)*std::numbers::pi/12.;
        const auto point=[&](double angle,double y,double radius){return xyz(std::cos(angle)*radius,y,std::sin(angle)*radius);};
        for(int band=0;band<5;++band) {
            const double p=band*std::numbers::pi/10.,q=(band+1)*std::numbers::pi/10.;
            const auto l=point(a,3.7+14.8*std::sin(p),16.*std::cos(p)),r=point(b,3.7+14.8*std::sin(p),16.*std::cos(p));
            const auto u=point(a,3.7+14.8*std::sin(q),16.*std::cos(q)),v=point(b,3.7+14.8*std::sin(q),16.*std::cos(q));
            bubble.triangle(l,u,v,{.66f,.25f,.81f}).opacity=.10f;
            if(band<4)bubble.triangle(l,v,r,{.66f,.25f,.81f}).opacity=.10f;
        }
        bubble.beam(point(a,3.7,16.),point(b,3.7,16.),.035,{.72f,.38f,.88f});
    }
    bubble.put(catalog);
}

void beacons(Catalog &catalog) {
    RecipeBuilder signal("signal_mast");
    signal.cone({0, -.19f, 0}, .82, .44, .64, basalt, 8, F::Mineral, true);
    signal.cone({0, .19f, 0}, .13, 4.9, .09, bronze, 6, F::Mineral, true);
    signal.beam({-.90f,4.45f,0},{.90f,4.45f,0},.075,bronze,F::Mineral);
    constexpr V neutral{.51f,.44f,.58f};
    signal.triangle({-.78f,4.35f,.03f},{.78f,4.35f,.03f},{.70f,2.65f,.14f},neutral).tint=1.f;
    signal.triangle({-.78f,4.35f,.03f},{.70f,2.65f,.14f},{-.65f,2.40f,.08f},neutral).tint=1.f;
    signal.triangle({0,3.95f,.10f},{.37f,3.44f,.13f},{0,2.98f,.15f},pearl);
    signal.triangle({0,3.95f,.10f},{0,2.98f,.15f},{-.37f,3.44f,.13f},pearl);
    signal.cone({0,5.02f,0},.19,.43,.015,pearl,5,F::Mineral);
    signal.put(catalog);

    RecipeBuilder court("signal_stone");
    court.cone({0, -.22f, 0}, 1.33, .41, 1.16, basalt, 8, F::Masonry, true);
    court.cone({0, .18f, 0}, .98, .15, .84, pearl, 8, F::Mineral);
    court.cone({0, .32f, 0}, .46, .14, .38, bronze, 6);
    court.put(catalog);

    RecipeBuilder flag("signal_pennant");
    flag.cone({0, .05f, 0}, .052, 2.37, .05, bronze, 7, F::Mineral);
    flag.cone({0, 2.34f, 0}, .13, .29, .015, pearl, 5);
    flag.beam({-.18f, 2.23f, 0}, {1.02f, 2.23f, 0}, .055, bronze);
    flag.triangle({0, 2.21f, 0}, {.98f, 2.21f, 0}, {.68f, 1.51f, .14f}, glass).tint = .99f;
    flag.triangle({0, 2.21f, 0}, {.68f, 1.51f, .14f}, {0, 1.35f, 0}, {.41f, .26f, .60f}).tint = .77f;
    flag.triangle({.23f, 2.02f, .025f}, {.45f, 1.88f, .06f}, {.24f, 1.71f, .04f}, pearl);
    flag.put(catalog);

    RecipeBuilder graveyard("waystone");
    graveyard.cone({0, -.19f, 0}, .68, .36, .61, basalt, 8, F::Masonry, true);
    graveyard.cone({0, .15f, 0}, .49, 1.26, .36, pale, 6, F::Masonry, true);
    graveyard.cone({0, 1.4f, 0}, .39, .69, .048, glass, 6, F::Mineral).tint = 1.f;
    graveyard.put(catalog);
}


} // namespace

h3::Vec PlacementFrame::point(const h3::Space &space, double x, double y, double z) const {
    return space.offset(origin, x, y, z, yaw);
}

h3::Vec Bridge::deck(const h3::Space &space, double along, double across) const {
    return pose.point(space, across, along * pitch, along);
}

Bridge author_span(Catalog &catalog, const Terrain &terrain, const SpanPlan &plan, int style) {
    const auto &space = terrain.space();
    const auto end = [&](Site p) {
        return space.from_fermi(p.east, p.north, p.height);
    };
    const auto first = end(plan.first), last = end(plan.last);
    const auto center = space.interpolate(first, last, .5);
    const auto axes = space.frame(center);
    const auto delta = space.log(center, last);
    const auto yaw = std::atan2(space.dot(delta, axes.east), space.dot(delta, axes.north));
    const auto half = space.dot(delta, space.frame(center, yaw).north);
    const auto grade = space.dot(delta, axes.up) / half;
    if (catalog.visuals.contains(std::string("stormglass:") + plan.id)) return {{center, yaw}, half, grade};
    if (!landscape_authoring()) throw std::runtime_error("Missing prepared landscape span");
    const double width = plan.width;
    RecipeBuilder art(plan.id, building_recipe_scale);
    art.support({0,0,0},xyz(width,.02,half*2),grade,A::Bridge);
    const auto color = style == 0 ? pale : pearl;
    // Both placements use the same source WMO/material family.
    constexpr V fascia{.48f,.42f,.53f};
    auto &deck=art.box({0, -.46f, 0}, xyz(width, .92, half * 2), color, F::Setts);
    deck.rise_z={static_cast<float>(grade),static_cast<float>(grade)};
    // Narrow native treads bound the continuous support plane. Wide hidden
    // bays can catch a capsule's uphill shoulder even on a shallow pitch.
    const int tread_count=static_cast<int>(std::ceil(half*2/.45));
    const double tread_depth=half*2/tread_count;
    for(int i=0;i<tread_count;++i) {
        const double z=-half+(i+.5)*tread_depth;
        art.box(xyz(0,z*grade-.195,z),xyz(width,.34,tread_depth),color,F::Setts,true,A::Bridge).collision_only=true;
    }
    const int bays = static_cast<int>(std::ceil(half * 2 / 3.25));
    const double spacing = half * 2 / bays;
    for (int i = 0; i < bays; ++i) {
        const double z = -half + (i + .5) * spacing;
        const double y = z * grade;
        for (const double side : {-1., 1.}) {
            const double x = side * (width * .5 - .29);
            art.rail(xyz(x, y + .63, z), xyz(.27, 1.58, spacing), fascia);
            if (i % 6 == 0) {
                art.wall(xyz(x, y + .55, z), {.55f, 1.65f, .58f}, color);
                art.cone(xyz(x, y + 1.36, z), .38, .28, .2, gold, 5, F::Mineral);
                art.beam(xyz(x, y - .65, z), xyz(side * 1.9, y - 3.56, z + 1.31), .24, fascia, F::Slate);
            }
        }
    }
    for (const double side : {-1., 1.}) {
        const double z = side * (half - 3.1);
        for (const double x : {-width * .47, width * .47}) {
            art.wall(xyz(x, z * grade - 3.71, z), {1.65f, 7.7f, 4.05f}, color);
            art.beam(xyz(x, z * grade + 1., z), xyz(x * .73, z * grade + 5.9, z + side * .85), .47, fascia);
            art.cone(xyz(x * .73, z * grade + 5.89, z + side * .85), .48, .87, .018, glass, 5, F::Mineral);
        }
        // The reference bridge is carried by two deep faceted stone pods,
        // with curved pale shoulders, rather than an exposed timber truss.
        const double pod=side*(half-18.2), py=pod*grade;
        struct Ring { double y,x,z,outward; };
        constexpr std::array rings{Ring{-3.,17.8,17.4,0.},Ring{-17.,20.3,17.4,.1},Ring{-31.,18.4,16.8,.7},
                                   Ring{-42.,15.0,14.8,3.0},Ring{-50.,10.5,10.4,7.0},Ring{-56.6,4.2,6.5,10.9}};
        // Each ring owns one set of points. The old band-dependent jitter
        // computed different vertices on either side of a shared ring, leaving
        // visible open seams. These edited controls preserve a broad outer heel
        // and taper the inner face, rather than converging on a centered spike.
        const auto point=[&](std::size_t layer,int corner) {
                const auto r=rings[layer];
                corner%=8;
                const double a=(corner+.5)*std::numbers::pi/4.;
                const double chip=.95+.035*std::sin(corner*2.7+layer*1.3+side*.6);
                const double lean=(layer==2?1.0:layer==3?-.6:0.)*side;
                return xyz(std::sin(a)*r.x*chip+lean,py+r.y,pod+side*r.outward+std::cos(a)*r.z*chip);
        };
        for(std::size_t j=1;j<rings.size();++j)for(int i=0;i<8;++i) {
            const auto a=point(j-1,i),b=point(j-1,i+1),c=point(j,i),d=point(j,i+1);
            const float tone=static_cast<float>(.97+.025*std::sin(i*1.9+j*.7));
            const V stone{.72f*tone,.66f*tone,.70f*tone};
            art.triangle(a,c,d,stone).finish=F::Mineral;
            art.triangle(a,d,b,stone).finish=F::Mineral;
        }
        for(int i=1;i<7;++i)art.triangle(point(rings.size()-1,0),point(rings.size()-1,i+1),point(rings.size()-1,i),pale).finish=F::Mineral;
        for(double bank:{-1.,1.}) {
            constexpr std::array curve{std::array{4.2,1.0,-15.},std::array{11.6,4.6,-12.},std::array{17.7,7.7,-7.},
                                       std::array{18.5,8.2,0.},std::array{15.8,6.4,8.},std::array{5.4,2.4,15.}};
            for(std::size_t j=1;j<curve.size();++j) {
                const auto p=curve[j-1],q=curve[j];
                const auto a=xyz(bank*p[0],py+p[1],pod+side*p[2]),b=xyz(bank*q[0],py+q[1],pod+side*q[2]);
                const auto c=xyz(bank*p[0]*.78,py-1.8,pod+side*p[2]*.94),d=xyz(bank*q[0]*.78,py-1.8,pod+side*q[2]*.94);
                art.beam(a,b,j==1||j==curve.size()-1?.78:1.05,pearl,F::Mineral);
                art.triangle(a,c,d,pale).finish=F::Mineral;
                art.triangle(a,d,b,pale).finish=F::Mineral;
            }
            // Faceted scroll inset on the hanging head, visible from the
            // bank and side elevation; retain the open deck corridor.
            for(int i=0;i<10;++i) {
                const double a=i*std::numbers::pi/5.,b=(i+1)*std::numbers::pi/5.;
                art.beam(xyz(bank*16.4,py+1.9+std::sin(a)*2.45,pod+std::cos(a)*4.0),
                         xyz(bank*16.4,py+1.9+std::sin(b)*2.45,pod+std::cos(b)*4.0),.34,fascia,F::Mineral);
            }
        }
    }
    for(double side:{-1.,1.}) {
        const double x=side*(width*.5+.35);
        for(int i=0;i<10;++i) {
            const double a=i*std::numbers::pi/5.,b=(i+1)*std::numbers::pi/5.;
            art.beam(xyz(x,2.2+3.4*std::cos(a),2.1*std::sin(a)),
                     xyz(x,2.2+3.4*std::cos(b),2.1*std::sin(b)),.25,pale,F::Mineral);
        }
        art.triangle(xyz(x,5.1,-.55),xyz(x,7.1,0.),xyz(x,5.1,.55),pale).finish=F::Mineral;
        art.triangle(xyz(x,-.9,-.55),xyz(x,-2.4,0.),xyz(x,-.9,.55),pale).finish=F::Mineral;
        art.triangle(xyz(x+.02,4.,0),xyz(x+.02,2.2,1.05),xyz(x+.02,.4,0),fascia).finish=F::Mineral;
        art.triangle(xyz(x+.02,4.,0),xyz(x+.02,.4,0),xyz(x+.02,2.2,-1.05),fascia).finish=F::Mineral;
    }
    std::vector<std::array<double, 3>> route;
    const int steps = static_cast<int>(std::ceil(half * 2 / 4.));
    for (int i = 0; i <= steps; ++i) {
        const auto z = std::lerp(-half + .09, half - .09, double(i) / steps);
        route.push_back({0, z * grade, z});
    }
    art.route(route);
    art.put(catalog);
    return {{center, yaw}, half, grade};
}

void author_field_props(Catalog &catalog) {
    if (!landscape_authoring()) return;
    launch(catalog);
    beacons(catalog);
}

} // namespace curved::stormglass
