#include "modes/stormglass/art.hpp"
#include "modes/stormglass/recipe_builder.hpp"
#include <numbers>

namespace curved::stormglass {
namespace {
constexpr double pi=std::numbers::pi;
constexpr V ivory{.73f,.66f,.64f}, mortar{.43f,.36f,.42f}, blue{.18f,.29f,.48f};
constexpr V elfstone{.68f,.55f,.49f}, elfgold{.69f,.48f,.22f}, violet{.39f,.22f,.37f};

// Editable faceted courses. Short overlapping native boxes bound each chord;
// the apertures are actual gaps in both the visual and collision geometry.
void course(RecipeBuilder &art,double zc,double bottom,double top,double radius,double thick,V color,
            bool door=false,bool windows=false,int segments=16,double top_radius=-1.,F finish=F::Masonry,
            V inside={-1,-1,-1}) {
    if(top_radius<0.)top_radius=radius;
    // Finer collider chords keep diagonal AABB corners out of the stairs.
    // The visible faceting remains an independently editable shell.
    const int cells=top<20.||windows?segments*2:segments;
    for(int i=0;i<cells;++i) {
        const int sector=cells/segments;
        const auto aperture=[&](int center) {
            const int d=std::min((i-center+cells)%cells,(center-i+cells)%cells);
            return d<=(sector==2?1:0);
        };
        if(door&&aperture(0))continue;
        if(windows&&(aperture(0)||aperture(cells/4)||aperture(cells/2)||aperture(cells*3/4)))continue;
        const double a=(i-.5)*2*pi/cells,b=(i+.5)*2*pi/cells,outer=std::max(radius,top_radius);
        const double x0=std::sin(a)*outer,x1=std::sin(b)*outer;
        const double z0=zc-std::cos(a)*outer,z1=zc-std::cos(b)*outer;
        art.box(xyz((x0+x1)*.5,(bottom+top)*.5,(z0+z1)*.5),
                xyz(std::abs(x1-x0)+thick,top-bottom,std::abs(z1-z0)+thick),color,finish,true).collision_only=true;
    }
    for(int i=0;i<segments;++i) {
        const double a=(i-.5)*2*pi/segments,b=(i+.5)*2*pi/segments;
        if(door&&i==0)continue;
        if(windows&&i%4==0)continue;
        const auto point=[&](double angle,double y,double r) { return xyz(std::sin(angle)*r,y,zc-std::cos(angle)*r); };
        for(double skin:{-1.,1.}) {
            const auto p=point(a,bottom,radius+skin*thick*.5),q=point(b,bottom,radius+skin*thick*.5),
                       r=point(a,top,top_radius+skin*thick*.5),s=point(b,top,top_radius+skin*thick*.5);
            const auto ink=skin<0.&&inside[0]>=0.?inside:color;
            art.triangle(p,r,s,ink).finish=finish;art.triangle(p,s,q,ink).finish=finish;
        }
    }
}
void disc(RecipeBuilder &art,double zc,double y,double radius,V color,F finish=F::Setts,bool shaft=false) {
    constexpr double tile=3.;
    for(int z=-5;z<=5;++z)for(int x=-5;x<=5;++x) {
        if(std::hypot((std::abs(x)+.5)*tile,(std::abs(z)+.5)*tile)>radius+.6)continue;
        const double cx=x*tile,cz=zc+z*tile;
        if(shaft&&cx<-2.9&&cx>-7.1&&cz>12.8&&cz<27.1)continue;
        art.slab(cx,y,cz,tile+.03,tile+.03,.35,color,finish,finish==F::Boards?A::Wood:A::Paving);
    }
}
void shelf(RecipeBuilder &a,double x,double y,double z,double width=2.8) {
    a.box(xyz(x,y+1.2,z),xyz(width,2.4,.48),wood,F::Boards,true,A::Furniture);
    for(int j=0;j<4;++j) {
        const double yy=y+.19+j*.64;
        a.box(xyz(x,yy,z-.19),xyz(width+.07,.11,.65),bronze,F::Boards);
        for(int k=0;k<7;++k) {
            const auto color=k%3==0?blue:k%3==1?V{.46f,.22f,.18f}:V{.33f,.36f,.27f};
            a.box(xyz(x-width*.40+k*width*.125,yy+.24,z-.37),xyz(width*.09,.32+(k%3)*.06,.25),color,F::Weave);
        }
    }
}
void light(RecipeBuilder &a,double x,double y,double z) {
    a.cone(xyz(x,y-.17,z),.20,.38,.13,{.92f,.58f,.20f},6);
    a.cone(xyz(x,y+.21,z),.27,.18,.05,bronze,6);
    a.light(xyz(x,y,z),{1.f,.69f,.38f},7.f,.85f);
}
void window(RecipeBuilder &a,double x,double y,double z) {
    a.box(xyz(x,y,z),{2.52f,4.8f,.20f},{.20f,.32f,.48f},F::Plain,true).opacity=.56f;
    for(double xx:{-1.3,1.3})a.box(xyz(x+xx,y,z),{.22f,5.10f,.42f},wood,F::Boards);
    a.box(xyz(x,y,z),{2.75f,.16f,.35f},bronze);
    a.triangle(xyz(x,y+2.2,z-.12),xyz(x-1.12,y,z-.12),xyz(x,y-2.2,z-.12),{.40f,.52f,.79f}).opacity=.70f;
    a.triangle(xyz(x,y+2.2,z-.13),xyz(x+1.12,y,z-.13),xyz(x,y-2.2,z-.13),{.69f,.36f,.44f}).opacity=.70f;
    a.beam(xyz(x,y-2.35,z-.18),xyz(x,y+2.35,z-.18),.065,bronze);
}
void mage(Catalog &catalog) {
    RecipeBuilder a("archive",building_recipe_scale);
    RecipeBuilder lower("archive_shell_lower",building_recipe_scale),upper("archive_shell_upper",building_recipe_scale);
    constexpr double c=mage_center;
    // Root at the entry connection; tower center is 30.494 source units back.
    disc(a,c,.13,10.75,ivory);
    a.slab(0,.13,5.,4.2,11.,.48,ivory);
    a.stair(0,4.6,-6.,-.9,1.,.13,ivory);
    for(double side:{-1.,1.}) {
        a.wall(xyz(side*2.58,1.12,3.8),{.7f,2.5f,7.8f},ivory);
        a.cone(xyz(side*2.58,2.3,-.2),.47,1.3,.15,blue,6,F::Masonry);
        a.wall(xyz(side*2.58,2.66,7.0),{.73f,3.2f,2.8f},ivory);
    }
    a.wall({0,3.90f,7.4f},{5.8f,1.2f,1.1f},ivory);
    constexpr V brick{.49f,.33f,.29f};
    // Historical room footage shows warm masonry on the inner face even
    // where the exposed exterior remains pale stone.
    course(lower,c,-3.43,.1,14.1,1.3,ivory,true,false,16,13.8,F::Masonry,brick);
    course(lower,c,.1,4.6,13.8,1.15,ivory,true,false,16,11.9,F::Masonry,brick);
    course(lower,c,4.6,8.0,11.9,1.05,ivory,false,false,16,10.65,F::Masonry,brick);
    course(lower,c,8.0,18.6,10.65,.78,ivory,false,false,16,-1,F::Masonry,brick);
    course(upper,c,18.6,21.1,10.65,.9,mortar,false,false,16,15.0);
    course(upper,c,21.1,23.0,15.0,.85,ivory,false,true,16,-1,F::Masonry,brick);
    course(upper,c,23.0,29.4,15.0,.82,ivory,false,true,16,-1,F::Masonry,brick);
    course(upper,c,29.4,31.3,15.0,.9,ivory,false,false,16,-1,F::Masonry,brick);
    for(const double y:{8.0,18.7,21.4,29.5,31.0}) {
        course(y<21?lower:upper,c,y,y+.30,y<21?11.35:15.45,.52,wood,false,y==21.4,16,-1,F::Boards);
    }
    // These rings have no solid caps. Wooden lower walk and library are real
    // supports; the stair route is a documented native adaptation.
    a.stair(-4.,2.6,13.4,.13,26.3,7.20,wood,F::Boards);
    a.slab(0,7.20,27.0,10.6,1.4,.34,wood,F::Boards,A::Wood);
    a.stair(4.,2.6,26.3,7.20,13.4,14.27,wood,F::Boards);
    a.slab(0,14.27,12.7,10.6,1.4,.34,wood,F::Boards,A::Wood);
    a.stair(-4.,2.6,13.4,14.27,26.3,21.38,wood,F::Boards);
    // Exposed stringers follow the three adapted flights. They are visual
    // members below the treads, leaving the native continuous supports clear.
    for (const auto flight : {std::array{-4.,13.4,.13,26.3,7.20},
                              std::array{4.,26.3,7.20,13.4,14.27},
                              std::array{-4.,13.4,14.27,26.3,21.38}})
        for (double side : {-1.,1.})
            a.beam(xyz(flight[0]+side*1.22,flight[2]-.25,flight[1]),
                   xyz(flight[0]+side*1.22,flight[4]-.25,flight[3]),.19,bronze,F::Boards);
    disc(a,c,21.38,14.5,wood,F::Boards,true);
    a.slab(0.,21.38,27.0,10.6,1.4,.35,wood,F::Boards,A::Wood);
    a.rail({-1.39f,21.93f,20.1f},{.16f,1.1f,12.1f},wood);
    a.rail({0,7.78f,26.1f},{4.4f,1.1f,.17f},wood);
    a.rail({0,14.84f,13.65f},{4.4f,1.1f,.17f},wood);
    // The broad eaves belong to four low hipped corner roofs. The central
    // four-sided roof is much narrower above them: its measured half-width
    // at Y41 is3.47m, not the former7.1m broad cone.
    a.cone(xyz(0,31.3,c),15.7,4.15,7.25,blue,8,F::Shingles);
    a.cone(xyz(0,35.45,c),7.25,10.686,.02,blue,4,F::Shingles);
    // Native interior closure meets the window heads and covers the exterior
    // turret bases; the high outer roof stays an independently authored skin.
    a.cone(xyz(0,29.35,c),14.7,4.,.04,wood,16,F::Boards);
    for(int i=0;i<4;++i) {
        const double theta=(i+.5)*pi*.5,x=std::sin(theta)*14.1,z=c+std::cos(theta)*14.1;
        // Exterior half-bays join the existing room shell. They add no new
        // floor or collision policy to the adapted native upper circulation.
        for(int j=0;j<6;++j) {
            const double aa=theta-pi*.5+j*pi/6.,bb=theta-pi*.5+(j+1)*pi/6.;
            const auto p=xyz(x+std::sin(aa)*3.45,21.5,z+std::cos(aa)*3.45),q=xyz(x+std::sin(bb)*3.45,21.5,z+std::cos(bb)*3.45);
            const auto r=xyz(x+std::sin(aa)*3.9,31.3,z+std::cos(aa)*3.9),s=xyz(x+std::sin(bb)*3.9,31.3,z+std::cos(bb)*3.9);
            upper.triangle(p,r,s,ivory).finish=F::Masonry;upper.triangle(p,s,q,ivory).finish=F::Masonry;
        }
        upper.cone(xyz(x,31.3,z),8.27,4.13,1.11,blue,4,F::Shingles);
        upper.cone(xyz(x,35.43,z),1.11,2.85,1.11,ivory,4,F::Masonry);
        upper.cone(xyz(x,38.28,z),1.20,.16,1.20,ivory,4,F::Masonry);
    }
    for(double x:{-1.3,1.3}) {
        window(a,x,26.1,c-16.2);
        window(a,x,26.1,c+16.2);
    }
    for(double side:{-1.,1.}) {
        a.box(xyz(side*16.2,26.1,c),{.20f,4.8f,5.50f},{.25f,.35f,.53f},F::Plain,true).opacity=.56f;
        for(double dz:{-2.75,0.,2.75})a.box(xyz(side*16.3,26.1,c+dz),{.34f,5.1f,.16f},wood,F::Boards);
        a.box(xyz(side*16.3,26.1,c),{.34f,.16f,5.5f},bronze);
    }
    // The upper room has projecting timber-framed bays and a visible ring of
    // stone corbels, rather than flush windows in a plain cylindrical drum.
    for(double side:{-1.,1.}) {
        for(double x:{-2.9,0.,2.9})
            a.box(xyz(x,26.1,c+side*16.3),{.26f,5.6f,.67f},wood,F::Boards);
        for(double y:{23.25,29.5})
            a.box(xyz(0,y,c+side*16.3),{6.2f,.30f,.75f},wood,F::Boards);
        a.triangle(xyz(-3.3,29.6,c+side*16.3),xyz(0,31.1,c+side*16.5),xyz(3.3,29.6,c+side*16.3),ivory).finish=F::Masonry;
        for(double z:{-3.,0.,3.})
            a.box(xyz(side*16.3,26.1,c+z),{.67f,5.6f,.26f},wood,F::Boards);
        for(double y:{23.25,29.5})
            a.box(xyz(side*16.3,y,c),{.75f,.30f,6.2f},wood,F::Boards);
        a.triangle(xyz(side*16.3,29.6,c-3.3),xyz(side*16.5,31.1,c),xyz(side*16.3,29.6,c+3.3),ivory).finish=F::Masonry;
        a.slab(0,21.38,c+side*14.9,6.3,3.4,.35,wood,F::Boards,A::Wood);
        a.slab(side*14.9,21.38,c,3.4,6.3,.35,wood,F::Boards,A::Wood);
        a.wall(xyz(0,22.2,c+side*16.2),{6.3f,1.65f,.45f},ivory);
        a.wall(xyz(side*16.2,22.2,c),{.45f,1.65f,6.3f},ivory);
        for(double edge:{-1.,1.}) {
            a.wall(xyz(edge*3.08,25.6,c+side*15.3),{.38f,8.5f,2.2f},ivory);
            a.wall(xyz(side*15.3,25.6,c+edge*3.08),{2.2f,8.5f,.38f},ivory);
        }
        a.room(xyz(0,25.7,c+side*15.1),{5.8f,8.6f,3.3f});
        a.room(xyz(side*15.1,25.7,c),{3.3f,8.6f,5.8f});
    }
    for(int i=0;i<12;++i) {
        const double t=(i+.5)*pi/6.,x=std::sin(t),z=std::cos(t);
        for(double side:{-1.,1.}) {
            const auto p=xyz(x*12.2+z*side*.55,18.8,c+z*12.2-x*side*.55);
            const auto q=xyz(x*15.4+z*side*.8,21.3,c+z*15.4-x*side*.8);
            const auto r=xyz(x*13.2+z*side*.8,21.3,c+z*13.2-x*side*.8);
            upper.triangle(p,q,r,ivory).finish=F::Masonry;
        }
        upper.beam(xyz(x*14.9,21.3,c+z*14.9),xyz(x*15.4,21.3,c+z*15.4),.45,ivory,F::Masonry);
    }
    for(double x:{-7.1,-4.,4.,7.1})shelf(a,x,21.38,c+11.3,2.6);
    shelf(a,-2.,.13,c+8.2,3.1);shelf(a,2.0,.13,c+8.2,3.1);
    for(double x:{-7.1,7.1})shelf(a,x,.13,c+4.8,2.2);
    a.box(xyz(2.,.17,c-1.),{4.8f,.055f,8.0f},{.30f,.20f,.31f},F::Weave);
    a.box(xyz(2.,21.42,c),{6.f,.05f,9.f},blue,F::Weave);
    for(double x:{-1.4,3.5}) {
        a.box(xyz(x,22.16,c+2.),{2.3f,.2f,3.4f},wood,F::Boards,true,A::Furniture);
        for(double dz:{.7,3.3})a.box(xyz(x,21.77,c+dz),{1.7f,.7f,.18f},wood,F::Boards,true,A::Furniture);
        for(int i=0;i<5;++i)a.box(xyz(x-.5+i*.24,22.33,c+2.),{.21f,.2f,.7f},i%2?bronze:blue);
        a.cone(xyz(x+.55,22.30,c+2.9),.13,.5,.10,glass,6);
        a.cone(xyz(x-.5,22.30,c+2.5),.11,.08,.08,bronze,6);
        a.cone(xyz(x-.5,22.38,c+2.5),.045,.38,.04,ivory,6);
        a.cone(xyz(x-.5,22.76,c+2.5),.075,.13,.01,{1.f,.69f,.35f},5,F::Candle);
    }
    // Two source-corroborated bench/table roles, with an authored arrangement
    // outside the native library's center aisle and stair/bay paths.
    for(double x:{-3.15,5.25}) {
        a.slab(x,21.9,c+2.,.62,2.8,.15,wood,F::Boards,A::Furniture);
        for(double dz:{-1.,1.})a.box(xyz(x,21.62,c+2.+dz),{.47f,.52f,.18f},wood,F::Boards,true,A::Furniture);
        a.box(xyz(x,22.35,c+2.),{.11f,.73f,2.8f},wood,F::Boards);
    }
    for(const auto p:{xyz(-1.5,3.2,8.3),xyz(1.5,3.2,8.3),xyz(8.4,24.4,c),xyz(-8.4,24.4,c)})light(a,p[0],p[1],p[2]);
    a.room(xyz(0,10.55,c),{19.5f,21.f,19.5f});
    a.room(xyz(0,26.4,c),{28.4f,9.9f,27.8f});
    a.room({0,1.9f,5.2f},{3.9f,3.6f,6.8f});
    constexpr std::array bay_routes{std::array{0.,21.38,c-9.},std::array{0.,21.38,c-15.},
        std::array{7.,21.38,c-3.},std::array{12.,21.38,c-3.},std::array{12.,21.38,c},std::array{15.,21.38,c},
        std::array{0.,21.38,c+9.},std::array{0.,21.38,c+15.},std::array{0.,21.38,c-8.1},std::array{-6.,21.38,c-8.1},std::array{-9.,21.38,c-8.1},
        std::array{-9.,21.38,c},std::array{-15.,21.38,c}};
    a.route(archive_walk);a.route(bay_routes);a.put(catalog);lower.put(catalog);upper.put(catalog);
}
void elf(Catalog &catalog) {
    RecipeBuilder a("saffron",building_recipe_scale);
    disc(a,0,.28,7.1,elfstone);
    a.stair(0,3.1,-12.,.95,-7.,.28,elfstone);
    course(a,0,.28,4.8,7.5,.68,elfstone,true,false,16,-1,F::Mineral);
    course(a,0,4.8,7.3,7.5,.65,elfstone,false,false,16,-1,F::Mineral);
    // A subdued radial inlay and inner-wall panels articulate the existing
    // ground vestibule. They are surface decoration, not new collision or
    // evidence of an additional accessible upper floor.
    for(int i=0;i<12;++i) {
        const double t=i*pi/6., next=(i+1)*pi/6.;
        const auto radial=[](double r,double angle,double y) {
            return xyz(std::sin(angle)*r,y,-std::cos(angle)*r);
        };
        a.beam(radial(3.6,t,.31),radial(3.6,next,.31),.045,elfgold,F::Mineral);
        if(i%2==0)a.beam(radial(2.2,t,.31),radial(3.6,t,.31),.045,elfgold,F::Mineral);
        if(i==0||i==11)continue; // Keep the doorway visibly open.
        const double u=(i+.5)*pi/6.;
        const auto left=radial(7.02,u-.14,2.5),right=radial(7.02,u+.14,2.5);
        const auto high=radial(7.02,u,3.65),low=radial(7.02,u,1.35);
        a.triangle(left,high,right,violet).finish=F::Mineral;
        a.triangle(left,right,low,violet).finish=F::Mineral;
        a.beam(left,high,.055,elfgold,F::Mineral);
        a.beam(high,right,.055,elfgold,F::Mineral);
    }
    // Slender tapered waist and flared low ring; upper spire is not a room.
    a.cone({0,7.3f,0},8.1,6.5,5.1,elfstone,8,F::Mineral,true);
    a.cone({0,13.8f,0},5.1,14.4,3.58,elfstone,8,F::Mineral,true);
    a.cone({0,28.2f,0},3.58,4.45,5.65,elfstone,8,F::Mineral,true);
    a.cone({0,32.65f,0},5.65,.7,5.2,elfgold,8,F::Mineral);
    // Repeated low pilasters and recessed triangular panels are visible in
    // the source base. Keep them within the existing vestibule wall envelope.
    a.cone({0,.10f,0},8.1,.28,7.8,elfstone,12,F::Mineral);
    a.cone({0,5.65f,0},7.95,.32,7.65,elfgold,12,F::Mineral);
    for(int i=0;i<12;++i) {
        const double t=(i+.5)*pi/6.,x=std::sin(t),z=-std::cos(t);
        a.cone(xyz(x*7.78,.42,z*7.78),.31,4.70,.27,elfstone,6,F::Mineral,true);
        a.cone(xyz(x*7.75,5.12,z*7.75),.38,.43,.29,elfgold,6,F::Mineral);
        if(i==0||i==11)continue;
        const double q=(i+1)*pi/6.,u=std::sin(q),v=-std::cos(q);
        a.triangle(xyz(u*7.90,1.1,v*7.90),xyz(u*7.90+v*.68,4.8,v*7.90-u*.68),xyz(u*7.90-v*.68,4.8,v*7.90+u*.68),violet).finish=F::Mineral;
    }
    // Small open crown under the solid curved blade. The old fork left an
    // oversized rectangular hole and read as a different tower silhouette.
    for(int i=0;i<4;++i) {
        const double t=(i+.5)*pi*.5;
        a.cone(xyz(std::sin(t)*2.45,33.35,std::cos(t)*2.45),.35,2.05,.25,elfstone,5,F::Mineral);
    }
    a.cone({0,35.4f,0},3.2,9.1,.15,elfstone,8,F::Mineral);
    a.beam({0,44.3f,0},{0,46.5f,0},.09,elfgold,F::Mineral);
    // This blade lies along original model Y (native recipe Z), not X.
    constexpr std::array blade{std::array{37.8,.65,3.1},std::array{41.8,1.6,5.9},
        std::array{45.7,2.4,5.6},std::array{49.7,1.6,4.8},std::array{53.,.78,3.0},std::array{57.55,.45,.50}};
    for(std::size_t j=1;j<blade.size();++j)for(double face:{-.22,.22}) {
        const auto lo=blade[j-1],hi=blade[j];
        const auto a0=xyz(face,lo[0],lo[1]),b0=xyz(face,lo[0],lo[2]);
        const auto a1=xyz(face*.7,hi[0],hi[1]),b1=xyz(face*.7,hi[0],hi[2]);
        a.triangle(a0,a1,b1,elfstone).finish=F::Mineral;a.triangle(a0,b1,b0,elfstone).finish=F::Mineral;
        a.beam(b0,b1,.11,elfgold,F::Mineral);
    }
    for(int i=0;i<8;++i) {
        const double t=i*pi*.25,x=std::sin(t),z=std::cos(t);
        a.beam(xyz(x*7.8,1.0,z*7.8),xyz(x*5.4,11.0,z*5.4),.34,elfgold,F::Mineral);
        a.beam(xyz(x*5.4,11.0,z*5.4),xyz(x*3.6,27.8,z*3.6),.14,elfgold,F::Mineral);
        a.beam(xyz(x*3.7,28.2,z*3.7),xyz(x*5.2,32.8,z*5.2),.14,elfgold,F::Mineral);
    }
    for(double side:{-1.,1.}) {
        const auto outer=xyz(side*7.9,.12,1.2),high=xyz(side*6.8,6.8,2.8);
        a.triangle(xyz(side*6.8,.28,-2.3),outer,high,elfstone).finish=F::Mineral;
        a.triangle(outer,xyz(side*6.0,.28,5.0),high,elfstone).finish=F::Mineral;
        a.beam(outer,high,.16,elfgold,F::Mineral);
    }
    for(double x:{-2.3,2.3})light(a,x,3.4,-3.8);
    constexpr std::array entry_route{std::array{0.,1.2,-14.},std::array{0.,.95,-12.},std::array{0.,.55,-9.},
                                      std::array{0.,.28,-7.},std::array{0.,.28,-3.},std::array{0.,.28,1.}};
    a.route(entry_route);
    a.room({0,2.54f,0},{12.4f,4.5f,12.4f});a.put(catalog);
}
void ruins(Catalog &catalog) {
    RecipeBuilder a("shattercourt",building_recipe_scale);
    disc(a,0,1.82,7.3,elfstone);
    a.stair(0,3.2,-12.,1.65,-6.3,1.82,elfstone);
    course(a,0,1.82,5.9,8.2,.82,elfstone,true,false,16,-1,F::Mineral);
    course(a,0,5.9,11.5,7.7,1.05,elfstone,false,true,16,-1,F::Mineral);
    // Broad torn skin around the curved waist, with an open fracture and
    // broken eye. These control rings are authored from the measured sheet,
    // not copied model vertices. The upper shell has no playable support.
    struct Slice { double y,rx,rz,x,z; };
    constexpr std::array slices{Slice{10.5,4.7,5.1,1.6,0.},Slice{20.5,3.34,3.0,1.0,.25},Slice{26.5,3.,3.,1.,0.},
        Slice{30.0,2.65,3.35,1.23,0.},Slice{36.,4.28,4.77,2.49,0.},Slice{40.5,5.38,4.86,3.10,0.},
        Slice{43.5,5.58,4.70,1.87,0.}};
    for(std::size_t j=1;j<slices.size();++j)for(int i=0;i<12;++i) {
        const auto lo=slices[j-1],hi=slices[j];
        if(((hi.y==30.||hi.y==36.)&&(i==2||i==3||i==4))||(hi.y==40.5&&(i>=7||i==0))||
           (hi.y==43.5&&(i==0||i==1||i==5||i==6||i==7||i==11)))continue;
        const auto pt=[](Slice v,double t) { return xyz(v.x+std::sin(t)*v.rx,v.y,v.z-std::cos(t)*v.rz); };
        const double aa=(i-.5)*pi/6.,bb=(i+.5)*pi/6.;
        auto l=pt(lo,aa),r=pt(lo,bb),u=pt(hi,aa),v=pt(hi,bb);
        if((hi.y==30.||hi.y==36.)&&(i==1||i==6||i==10))u[1]-=.65f;
        a.triangle(l,u,v,elfstone).finish=F::Mineral;
        a.triangle(l,v,r,elfstone).finish=F::Mineral;
        if(i%3==0)a.beam(l,u,.19,elfgold,F::Mineral);
    }
    // The large arm curls back from positive X to the near-axis tip; the
    // short arm ends below46.5m. Ordinary source sections open the eye toward
    // +/-Z. The previous profile displaced the tip and opened the wrong plane.
    const auto arm=[&](const auto &controls) {
        for(std::size_t j=1;j<controls.size();++j)for(int i=0;i<8;++i) {
            const auto point=[](Slice v,double t){return xyz(v.x+std::sin(t)*v.rx,v.y,v.z-std::cos(t)*v.rz);};
            const auto l=point(controls[j-1],i*pi/4.),r=point(controls[j-1],(i+1)*pi/4.);
            const auto u=point(controls[j],i*pi/4.),v=point(controls[j],(i+1)*pi/4.);
            a.triangle(l,u,v,elfstone).finish=F::Mineral;a.triangle(l,v,r,elfstone).finish=F::Mineral;
            if(i%4==0)a.beam(l,u,j+1==controls.size()?.035:.13,elfgold,F::Mineral);
        }
    };
    constexpr std::array high_arm{Slice{43.5,2.05,4.70,5.4,0.},Slice{47.,2.38,4.60,4.525,0.},
        Slice{53.,2.49,2.87,2.436,.40},Slice{58.,1.065,1.388,.985,.02},Slice{60.30,.02,.02,-.084,0.}};
    constexpr std::array short_arm{Slice{41.6,1.5,3.0,-2.1,0.},Slice{44.,.88,2.1,-2.51,0.},
        Slice{45.,.58,1.3,-1.76,0.},Slice{46.15,.02,.02,-.12,0.}};
    arm(high_arm);arm(short_arm);
    for(int i=0;i<12;++i) {
        if(i==0||i==1||i==5||i==6||i==7||i==11)continue;
        const double a0=i*pi/6.,a1=(i+1)*pi/6.;
        a.beam(xyz(3.1+std::sin(a0)*5.1,40.8,-std::cos(a0)*4.8),
               xyz(3.1+std::sin(a1)*5.1,40.8,-std::cos(a1)*4.8),.14,elfgold,F::Mineral);
    }
    for(double side:{-1.,1.}) {
        a.triangle(xyz(side*5.9,9.,0),xyz(side*4.2,25.,-.8),xyz(side*7.4,17.,1.8),elfstone).finish=F::Mineral;
        a.triangle(xyz(side*5.9,9.,0),xyz(side*9.6,6.,3.4),xyz(side*7.4,17.,1.8),elfstone).finish=F::Mineral;
        const auto outer=xyz(side*3.4,0.,side*13.1),high=xyz(side*8.5,7.6,side*9.1);
        a.triangle(xyz(side*7.0,.8,side*3.1),outer,high,elfstone).finish=F::Mineral;
        a.triangle(outer,xyz(side*3.4,1.0,side*7.4),high,elfstone).finish=F::Mineral;
        a.triangle(high,xyz(side*3.4,1.0,side*7.4),xyz(side*6.2,10.,side*1.2),elfstone).finish=F::Mineral;
        a.beam(outer,high,.18,elfgold,F::Mineral);
    }
    for(int i=0;i<7;++i) {
        const double t=(i+.6)*pi/4.,x=std::sin(t),z=std::cos(t);
        if(z<-.5)continue;
        const auto foot=xyz(x*(8.5+i%3),1.2,z*(8.5+i%3));
        a.triangle(foot,xyz(foot[0]+1.5,2.0,foot[2]+1.1),xyz(foot[0]-.5,4.3+i%3,foot[2]-.6),elfstone).finish=F::Mineral;
    }
    a.route(ruins_walk);a.put(catalog);
    // The two separate measured huts. Helper faces above the visible ruins
    // are excluded. Floors and doorway gaps supply actual native access.
    for(int hut=0;hut<2;++hut) {
        RecipeBuilder h(hut==0?"ruined_hut_small":"ruined_hut_large",building_recipe_scale);
        const double floor=annex_plans[hut].floor,r=annex_plans[hut].radius,height=hut==0?14.5:19.97;
        disc(h,0,floor,r,elfstone);
        const int front_tile=static_cast<int>(std::floor(std::sqrt((r+.6)*(r+.6)-2.25)/3.-.5));
        const double front=-front_tile*3.-1.515;
        h.stair(0,3.1,-r-4.,floor-1.5,front,floor,elfstone);
        for(int i=3;i<21;++i) {
            const double aa=(i-.5)*2*pi/24.,bb=(i+.5)*2*pi/24.;
            const auto pt=[&](double t,double yy,double rr,double shift) { return xyz(std::sin(t)*rr+shift,yy,-std::cos(t)*rr); };
            const auto l=pt(aa,floor,r,0.),rr=pt(bb,floor,r,0.);
            const auto u=pt(aa,floor+height*.48,r*.79,-r*.10),v=pt(bb,floor+height*.48,r*.79,-r*.10);
            const double jagged=(i%4==0?-.18:i%4==1?.08:0.0)*height;
            const auto peak=pt((aa+bb)*.5,floor+height*.92+jagged,r*.25,-r*.34);
            h.triangle(l,u,v,elfstone).finish=F::Mineral;h.triangle(l,v,rr,elfstone).finish=F::Mineral;
            if(i%5!=0)h.triangle(u,peak,v,elfstone).finish=F::Mineral;
            const double x0=l[0],x1=rr[0],z0=l[2],z1=rr[2];
            h.box(xyz((x0+x1)*.5,floor+height*.20,(z0+z1)*.5),
                  xyz(std::abs(x1-x0)+.65,height*.40,std::abs(z1-z0)+.65),elfstone,F::Mineral,true).collision_only=true;
            if(i%4==0)h.beam(l,peak,.23,elfgold,F::Mineral);
        }
        // Fragmented base moulding follows the existing broken shell and
        // stops short of the entrance. It is visual, not an inferred wall.
        for(int i=4;i<20;++i) {
            const double aa=(i-.5)*2*pi/24.,bb=(i+.5)*2*pi/24.;
            h.beam(xyz(std::sin(aa)*(r-.15),floor+.35,-std::cos(aa)*(r-.15)),
                   xyz(std::sin(bb)*(r-.15),floor+.35,-std::cos(bb)*(r-.15)),.13,elfgold,F::Mineral);
        }
        h.room(xyz(0,floor+3.,1.),xyz(r*1.5,5.8,r*1.3));
        h.put(catalog);
    }
    RecipeBuilder f("ruined_fragment");
    f.rock({0,0,0},{4.1f,4.1f,3.3f},elfstone,5,true);
    f.beam({-3,1,0},{1,4,.5f},.38,elfgold);f.put(catalog);
    // Stable legacy wreck visual is now a small loose ground plate. The
    // actual Fel Reaver silhouette comes from measured component placements.
    RecipeBuilder wreck("copperwake");
    wreck.box({0,.02f,0},{1.2f,.04f,.9f},iron,F::Mineral);wreck.put(catalog);
}
} // namespace
void author_catalog_art(Catalog &catalog) {
    LandscapeEvaluation scope(catalog.landscape_content);
    mage(catalog);
    ruins(catalog);
    elf(catalog);
    author_field_props(catalog);
    author_reference_props(catalog);
}
} // namespace curved::stormglass
