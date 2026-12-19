#include "modes/tideglass/match.hpp"
#include "modes/tideglass/mine.hpp"
#include "modes/tideglass/buildings.hpp"
#include "modes/tideglass/ship.hpp"
#include "world/structure.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>

using namespace curved;
using namespace curved::tideglass;
namespace fs = std::filesystem;

namespace {

void check(bool value, std::string_view message) {
    if (!value)
        throw std::runtime_error(std::string(message));
}

void scoring() {
    Rules rules;
    check(rules.finish_channel(0, 0, 0) == Change::Claimed, "Neutral claim");
    check(rules.bases(0) == 0 && !rules.can_channel(0, 0, 0), "A claim is contested");
    check(!rules.can_channel(site_count, 0, 0) && !rules.can_channel(0, -1, 0), "Invalid channel rejected");
    for (Tick tick = 1; tick <= seconds(324); ++tick) {
        if (tick == seconds(4))
            check(rules.finish_channel(1, 0, tick) == Change::Claimed, "Second claim");
        if (tick == seconds(292))
            check(rules.finish_channel(2, 0, tick) == Change::Claimed, "Third claim");
        const auto r = rules.advance(tick);
        if (tick == seconds(30) - 1)
            check(rules.scores()[0] == 0, "No early capture or income");
        if (tick == seconds(30))
            check(r.changes[0] == Change::Secured && r.awards[0] == 2, "One post pays 2");
        if (tick == seconds(34))
            check(r.changes[1] == Change::Secured && r.awards[0] == 5, "Two posts pay 5");
        if (tick == seconds(321))
            check(rules.scores()[0] == 1448, "Two-base lead reaches 1448");
        if (tick == seconds(322))
            check(r.changes[2] == Change::Secured && r.awards[0] == 30 && rules.scores()[0] == 1478,
                  "Three posts pay 30");
        if (tick == seconds(323))
            check(r.awards[0] == 22 && rules.scores()[0] == 1500, "Final tick clamps to a 22 point award");
    }
    check(rules.end() == End::Score && rules.winner() == 0 && rules.scores()[1] == 0, "Cap result");

    Rules timeout;
    for (Tick tick = 1; tick <= battle_limit; ++tick)
        timeout.advance(tick);
    check(timeout.end() == End::Time && timeout.winner() == -1, "Empty match times out as a draw");
    std::cout << "Rule trace: 1448 -> 1478 -> 1500; awards 0/2/5/30 and final +22.\n";
}

void step(Match &match, Tick ticks);
void alignment(const Catalog &catalog,const Battlefield &field) {
    const auto &space=field.terrain.space();
    check(catalog.factions[0].id=="tideglass:keelward"&&catalog.factions[1].id=="tideglass:kilnward",
          "Stable faction indices agree with blue Stronghold / red Landing");
    check(catalog.factions[0].color[2]>catalog.factions[0].color[0]&&
          catalog.factions[1].color[0]>catalog.factions[1].color[2],"Faction color ownership");
    constexpr std::array expected{
        std::array{1057.79,1278.285},std::array{980.0446,948.7411},std::array{1251.01,958.2685}};
    constexpr std::array names{"Lighthouse","Waterworks","Mines"};
    for(std::size_t i=0;i<site_count;++i) {
        const auto p=space.fermi(field.posts[i].point);
        check(std::abs(p[1]/.72+1120-expected[i][0])<1e-6&&std::abs(p[0]/.72+1100-expected[i][1])<1e-6,
              "Flag numeric source coordinates and objective index");
        check(std::string_view(districts[i].name)==names[i],"Objective index is resolved by XY, not ambiguous source comments");
    }
    check(space.dist(field.bases[0].start.gate,field.posts[0].point)<space.dist(field.bases[1].start.gate,field.posts[0].point),
          "Alliance-side blue Stronghold is nearest Lighthouse");
    check(space.dist(field.bases[1].start.gate,field.posts[2].point)<space.dist(field.bases[0].start.gate,field.posts[2].point),
          "Horde-side red Landing is nearest Mines");
    // Independent portal-normal audit values, rather than the helper's formula.
    constexpr std::array yaws{-2.33311777,-1.95922013,-2.49421463,-1.34306051,-.52813704,-1.99309305,-.24672929,-.96447739};
    for(std::size_t i=0;i<buildings.size();++i)
        check(std::abs(std::remainder(buildings[i].yaw-yaws[i],2*pi))<.002,"Physical house heading agrees with source portal-normal projection");
    check(std::abs(crossings[0].yaw+2.14347923)<.0001&&std::abs(crossings[1].yaw-.65526482)<.0001,
          "Both bridge axes use physical tangent headings");
    // Model 308869's long local +Y transforms to (-cos theta, +sin theta)
    // in native (u,v) chart axes before transport into each rigid prop frame.
    constexpr std::array ruins{std::pair{"Overlook ruined cottage",125.5},
                               std::pair{"Northeast rear ruin",157.},
                               std::pair{"Northeast cliff ruin",85.}};
    for (const auto &[name, degrees] : ruins) {
        const auto found = std::ranges::find_if(field.props, [&](const auto &prop) { return prop.name == name; });
        check(found != field.props.end(), "Each source ruin retains its own placement");
        const auto q = space.fermi(found->position);
        const double theta = degrees*pi/180.;
        const auto source_axis = space.log(found->position,space.from_fermi(q[0]-.01*std::cos(theta),q[1]+.01*std::sin(theta),q[2]));
        check(space.dot(source_axis,space.frame(found->position,found->yaw).north)/space.norm(source_axis) > .99999,
              "Ruin long axis follows the transformed source model, including curvature");
    }
    Match match(catalog,field);
    std::array<unsigned,team_count> counts{};
    for(const auto handle:match.world().actors()) {
        const auto *actor=match.world().inspect(handle);const auto team=std::size_t(actor->faction);++counts[team];
        check(team==0 ? space.dist(actor->position,field.bases[0].start.gate)<20.
                      : match.world().indoors(actor->position) && space.dist(actor->position,field.bases[1].start.gate)<60.,
              "Each initial roster starts at its compound or inside its landing ship");
        check(space.dist(match.resurrection_site(int(team),actor->position),field.bases[team].yard)<.01,
              "Unowned map uses matching faction's fallback graveyard");
    }
    check(counts==std::array{8u,8u},"Both faction rosters contain eight actors");
    for(std::size_t team=0;team<team_count;++team)
        check(match.world().objects()[field.bases[team].start.barrier].faction==int(team),"Gate ownership follows base and roster indices");
    match.watch();step(match,battleground_preparation_ticks+2);
    for(const auto handle:match.world().actors()) {
        const auto *actor=match.world().inspect(handle);
        if(match.world().externally_controlled(handle)) {
            const auto observed=match.world().controller_objects(handle);
            for(std::size_t i=0;i<site_count;++i)
                check(std::ranges::any_of(observed,[&](const auto &object) {
                    return object.object.id==autonomous_object_id(AutonomousKind::Site,i+1) &&
                           object.state_known && space.dist(object.object.point,field.posts[i].point)<.01;
                }),"Scripted pilot observes each actual indexed flag");
        } else {
            check(actor->tactical_order&&actor->tactical_order->look_at,"Opening AI has a named objective to observe");
            const auto goal=*actor->tactical_order->look_at;
            check(std::ranges::any_of(field.posts,[&](const auto &post){return space.dist(goal,post.point)<.01;}),
                  "AI objective arrays point at an actual indexed flag");
        }
    }
    std::cout<<"Audited source coordinates, physical headings, faction colors, gates, both rosters, fallback graveyards and all opening AI objectives.\n";
}

void step(Match &match, Tick ticks) {
    for (Tick tick = 0; tick < ticks; ++tick)
        match.step();
}

void dressing_fixture(const Catalog &catalog,const Battlefield &field,const fs::path &output={}) {
    Match match(catalog,field);
    const auto &space=field.terrain.space();const auto &objects=match.world().objects();
    nlohmann::json rows=nlohmann::json::array();
    std::size_t checked=0,rails=0;double worst=0.,worst_rail=0.;
    std::vector<std::array<h3::Vec,2>> rail_ends;
    for(const auto &entry:field.dressing_supports) {
        const auto &prop=field.props[entry.prop];
        if(!prop.enabled)continue;
        if(prop.visual!="tideglass:barrel"&&prop.visual!="tideglass:crate"&&
           prop.visual!="tideglass:wagon"&&prop.visual!="tideglass:minecart")continue;
        const auto colliders=recipe_colliders(catalog.visuals.at(prop.visual),prop.scale);
        check(!colliders.empty(),"Grounded cargo has physical contact geometry");
        double bottom=1e6;
        for(const auto &collider:colliders)bottom=std::min(bottom,collider.center[1]-collider.half[1]);
        const auto foot=space.offset(prop.position,0,bottom,0,prop.yaw);
        double gap=std::abs(space.height(foot)-space.height(field.terrain.surface(foot)));
        for(std::size_t index=0;index<objects.size();++index) {
            if(index==entry.prop||space.dist(objects[index].position,foot)>75.)continue;
            for(const auto support:structure_supports(objects[index],space,foot))
                gap=std::min(gap,std::abs(space.height(foot)-space.height(support)));
        }
        rows.push_back({{"reference",entry.reference},{"visual",prop.visual},{"gap_m",gap},
                        {"adjustment_m",entry.adjustment},{"carrier",entry.carrier}});
        worst=std::max(worst,gap);++checked;
    }
    for(const auto &prop:field.props) {
        if(!prop.visual.starts_with("tideglass:track_grade_"))continue;
        ++rails;
        const auto &rail=catalog.visuals.at(prop.visual).parts.front();
        std::array<h3::Vec,2> ends;
        for(unsigned side=0;side<2;++side) {
            const double z=(side?1.:-1.)*rail.size[2]*.5;
            ends[side]=space.offset(prop.position,0,(rail.center[1]+rail.rise_z[0]*z)*prop.scale,z*prop.scale,prop.yaw);
        }
        rail_ends.push_back(ends);
        for(const auto &part:catalog.visuals.at(prop.visual).parts) {
            if(part.primitive!=Primitive::Box||part.finish!=Finish::Boards)continue;
            const auto foot=space.offset(prop.position,part.center[0]*prop.scale,
                (part.center[1]-part.size[1]*.5)*prop.scale,part.center[2]*prop.scale,prop.yaw);
            worst_rail=std::max(worst_rail,std::abs(space.height(foot)-space.height(field.terrain.surface(foot))));
        }
    }
    // Detect repeated gaps between original M2 placements, even when every
    // individual short section happens to be properly seated on the ground.
    std::vector<bool> visited(rail_ends.size());std::size_t longest=0;
    for(std::size_t first=0;first<rail_ends.size();++first) {
        if(visited[first])continue;
        std::vector<std::size_t> pending{first};visited[first]=true;std::size_t connected=0;
        while(!pending.empty()) {
            const auto index=pending.back();pending.pop_back();++connected;
            for(std::size_t next=0;next<rail_ends.size();++next) {
                if(visited[next])continue;
                bool touches=false;
                for(const auto a:rail_ends[index])for(const auto b:rail_ends[next])touches|=space.dist(a,b)<.18;
                if(touches){visited[next]=true;pending.push_back(next);}
            }
        }
        longest=std::max(longest,connected);
    }
    if(!output.empty()) {
        fs::create_directories(output);
        std::ofstream(output/"dressing-support.json")<<nlohmann::json({{"cargo_checked",checked},
            {"maximum_cargo_gap_m",worst},{"rail_sections",rails},{"maximum_rail_sleeper_gap_m",worst_rail},
            {"longest_connected_rail_sections",longest},
            {"dressing",rows}}).dump(2)<<'\n';
    }
    std::cout<<"Dressing contacts: "<<checked<<" cargo props, maximum physical gap "<<worst
             <<" m; "<<rails<<" rail sections, maximum sleeper gap "<<worst_rail<<" m; connected run "<<longest<<" sections.\n";
    check(checked>20&&rails>20,"Placement regression covers cargo and complete authored track spans");
    check(worst<.085,"Cargo rests on real terrain or structural support");
    check(worst_rail<.24,"Short railroad sleepers follow the physical terrain grade");
    check(longest>=48,"Main railroad run stays connected across source placement boundaries");
}

h3::Vec eye(const h3::Space &space, h3::Vec feet) {
    return space.offset(feet, 0, 1.32, 0);
}

void place(Match &match, Handle body, h3::Vec dest, std::string_view label) {
    const auto &space = match.world().terrain().space();
    auto supported_dest=dest;double support_gap=.20;
    for(const auto &object:match.world().objects()) {
        if(!object.enabled||object.walk_surfaces.empty()||space.dist(object.position,dest)>object.collision_bound+2.)continue;
        for(const auto foot:structure_supports(object,space,dest)) {
            const double gap=space.dist(foot,dest);
            if(gap<support_gap){support_gap=gap;supported_dest=foot;}
        }
    }
    if(!match.world().teleport(body,supported_dest)) {
        const auto p=space.fermi(dest);
        std::cerr<<label<<" rejected feet "<<p[0]<<' '<<p[1]<<' '<<p[2]<<" boundary "<<match.world().terrain().within_boundary(dest)<<" supported "<<match.world().supported(dest,.58)<<'\n';
        for(const auto &object:match.world().objects())if(object.enabled&&object_body_overlap(object,space,dest,.58,1.9))std::cerr<<"Placement obstruction "<<object.name<<'\n';
        check(false,std::string(label)+" accepts validated placement");
    }
    const auto actual=match.world().inspect(body)->position;
    if(space.dist(actual,dest)>=.21) {
        const auto a=space.fermi(actual),d=space.fermi(dest);
        std::cerr<<label<<" placement actual "<<a[0]<<' '<<a[1]<<' '<<a[2]<<" desired "<<d[0]<<' '<<d[1]<<' '<<d[2]<<'\n';
    }
    check(space.dist(actual, dest) < .21, std::string(label) + " exact supported feet");
}

void walk(Match &match, h3::Vec destination, unsigned limit, std::string_view label, bool *swam = nullptr,
          std::vector<h3::Vec> *trace = nullptr) {
    const auto &space = match.world().terrain().space();
    for (unsigned tick = 0; tick < limit; ++tick) {
        const auto *actor = match.world().inspect(match.world().possessed());
        check(actor != nullptr, "Walking fixture retained possession");
        if (trace)
            trace->push_back(actor->position);
        if (swam && actor->water.swimming())
            *swam = true;
        if (space.dist(actor->position, destination) < .62) {
            match.player_intent({.target = {}, .cancelled = true});
            return;
        }
        const auto frame = space.frame(actor->position);
        const auto ray = space.log(actor->position, destination);
        const double x = space.dot(ray, frame.east), z = space.dot(ray, frame.north);
        const double length = std::hypot(x, z);
        if (length < 1e-4)
            break;
        match.player_intent({.east = x / length, .north = z / length, .target = {},
                             .facing_yaw = std::atan2(x, z), .facing = true});
        match.step();
    }
    const auto *actor = match.world().inspect(match.world().possessed());
    const auto actual = actor ? space.fermi(actor->position) : std::array{0., 0., 0.};
    const auto goal = space.fermi(destination);
    std::cerr << label << " actual " << actual[0] << ' ' << actual[1] << ' ' << actual[2]
              << " goal " << goal[0] << ' ' << goal[1] << ' ' << goal[2] << '\n';
    if(actor) {
        const auto delta=space.log(actor->position,destination);
        const auto near=space.exp(actor->position,delta*(.25/space.norm(delta)));
        for(const auto &object:match.world().objects())
            if(object.enabled&&object_body_overlap(object,space,near,.36,1.8))std::cerr<<"Obstruction "<<object.name<<" ["<<object.base<<"]\n";
        std::cerr<<"Terrain solid "<<match.world().terrain().solid_at(space.offset(near,0,.8,0))<<"\n";
        for(const auto other:match.world().actors())if(other!=actor->handle&&space.dist(match.world().inspect(other)->position,near)<3.) {
            const auto p=space.fermi(match.world().inspect(other)->position);
            std::cerr<<"Nearby actor "<<match.world().inspect(other)->faction<<' '<<p[0]<<' '<<p[1]<<' '<<p[2]<<'\n';
        }
        for(const auto &object:match.world().objects())if(object.enabled&&object_body_overlap(object,space,near,.58,1.9))std::cerr<<"Full body obstruction "<<object.name<<'\n';
        if(label.starts_with("Ship hold to shore")) {
            for(const auto &object:match.world().objects())if(object.name=="Staging ship deck and hold") {
                const auto frame=space.frame(object.position,object.yaw);const auto local=space.log(object.position,actor->position);
                std::cerr<<"Ship local feet "<<space.dot(local,frame.east)<<' '<<space.dot(local,frame.up)<<' '<<space.dot(local,frame.north)<<'\n';
                for(const auto &collider:object.colliders) {
                    auto one=object;one.colliders={collider};one.geometry.valid=false;
                    if(object_body_overlap(one,space,near,.42,2.2))std::cerr<<"Ship collider "<<collider.center[0]<<' '<<collider.center[1]<<' '<<collider.center[2]<<" half "<<collider.half[0]<<' '<<collider.half[1]<<' '<<collider.half[2]<<'\n';
                }
            }
        }
        if(label=="Waterworks upper gallery") {
            const auto &b=buildings[5];const auto origin=space.from_fermi(-b.site.east,b.site.north,b.height);
            const auto axes=space.frame(origin,b.yaw);const auto local=space.log(origin,actor->position);
            std::cerr<<"House C local feet "<<space.dot(local,axes.east)<<' '<<space.dot(local,axes.up)<<' '<<space.dot(local,axes.north)<<'\n';
            for(const auto &object:match.world().objects())if(object.enabled&&object_body_overlap(object,space,near,.42,2.2))std::cerr<<"Expanded obstruction "<<object.name<<'\n';
            for(const auto &object:match.world().objects())if(object.name=="Waterworks south house") {
                for(const auto &collider:object.colliders) {
                    auto one=object;one.colliders={collider};one.geometry.valid=false;
                    if(object_body_overlap(one,space,near,.42,2.2))std::cerr<<"Collider "<<collider.center[0]<<' '<<collider.center[1]<<' '<<collider.center[2]<<" half "<<collider.half[0]<<' '<<collider.half[1]<<' '<<collider.half[2]<<'\n';
                }
            }
        }
    }
    check(false, std::string(label) + " native walking route");
}

// Walk the approaches, not just a pair of supports at the ends of the deck.
// Sample the actual actor trajectory so a swim underneath cannot masquerade
// as a successful crossing. Distances are accumulated native H3 steps.
void infrastructure_fixture(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    const auto &space = field.terrain.space();
    world.ai = false;
    check(match.join(0, 1), "Infrastructure fixture deploys a player");
    const auto player = world.possessed();
    for (const auto &camp : field.bases) {
        const auto &gate=camp.start;
        const auto behind=space.offset(gate.gate,0.,1.32,-2.5,gate.yaw);
        const auto ahead=space.offset(gate.gate,0.,1.32,2.5,gate.yaw);
        check(!world.visible_at(behind,ahead),"Both closed starting barriers block the lane");
    }
    step(match, battleground_preparation_ticks + 1);
    for (const auto &camp : field.bases) {
        const auto &gate=camp.start;
        const auto behind=space.offset(gate.gate,0.,1.32,-2.5,gate.yaw);
        const auto ahead=space.offset(gate.gate,0.,1.32,2.5,gate.yaw);
        check(world.visible_at(behind,ahead),"Both released starting barriers clear the lane");
    }

    for (std::size_t bridge = 0; bridge < crossings.size(); ++bridge) {
        const auto origin = field.bridge_point(bridge, 0., 0.);
        const auto axes = space.frame(origin, crossings[bridge].yaw);
        for (const double lane : {-3., 0., 3.}) {
            const auto a = field.terrain.surface(field.bridge_point(bridge, lane, -20.));
            const auto b = field.terrain.surface(field.bridge_point(bridge, lane, 20.));
            place(match, player, a, crossings[bridge].name);
            for (int direction = 0; direction < 2; ++direction) {
                bool swam = false;
                std::vector<h3::Vec> trace;
                walk(match, direction == 0 ? b : a, 650, crossings[bridge].name, &swam, &trace);
                check(!swam, std::string(crossings[bridge].name) + " crossing remains above water");
                double length = 0.;
                unsigned on_deck = 0;
                for (std::size_t i = 0; i < trace.size(); ++i) {
                    if (i) length += space.dist(trace[i - 1], trace[i]);
                    const auto local = space.log(origin, trace[i]);
                    const double x = space.dot(local, axes.east);
                    const double y = space.dot(local, axes.up);
                    const double z = space.dot(local, axes.north);
                    if (std::abs(z) < 12.) {
                        ++on_deck;
                        const double deck = -1.15 * std::abs(z) / crossings[bridge].half_span;
                        check(std::abs(x) < 4.1 && y > deck - .4,
                              std::string(crossings[bridge].name) + " actor remains on the raised deck");
                    }
                }
                check(on_deck > 20, std::string(crossings[bridge].name) + " samples actual deck traversal");
                std::cout << crossings[bridge].name << " lane " << lane << " direction " << direction
                          << " walked " << length << " m, " << on_deck << " deck samples, no swimming.\n";
            }
        }
    }
}

void approach_fixture(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    const auto &space = field.terrain.space();
    world.ai = false;
    check(match.join(0, 1), "Approach fixture deploys a player");
    const auto player = world.possessed();
    step(match, battleground_preparation_ticks + 1);
    for (std::size_t team = 0; team < team_count; ++team) {
        const auto &base = field.bases[team].start;
        const auto start = team == 0 ? base.point(field.terrain, 0., -4.3)
                                     : space.offset(base.gate, 5.2, 0., -6., base.yaw);
        const auto post = field.posts[team == 0 ? 0 : 2].point;
        const auto goal = field.terrain.surface(space.offset(post, 0., 0., 3.));
        place(match, player, start, camps[team].name);
        const auto supported_start = world.inspect(player)->position;
        for (int direction = 0; direction < 2; ++direction) {
            const auto target = direction == 0 ? goal : supported_start;
            if (!world.move_to(player, target)) {
                const auto at = space.fermi(target);
                std::cerr << camps[team].name << " route rejected target " << at[0] << ' ' << at[1] << ' ' << at[2]
                          << " supported " << world.supported(target, .36)
                          << " clear " << world.position_clear(target, .36, player) << '\n';
                check(false, std::string(camps[team].name) + " route admitted");
            }
            double walked = 0.; bool swam = false; unsigned ticks = 0;
            while (ticks++ < 6000 && space.dist(world.inspect(player)->position, target) > .6) {
                const auto before = world.inspect(player)->position;
                world.step();
                const auto *actor = world.inspect(player);
                check(actor != nullptr, "Approach fixture retains the player");
                walked += space.dist(before, actor->position);
                swam |= actor->water.swimming();
            }
            const auto remaining = space.dist(world.inspect(player)->position, target);
            std::cout << camps[team].name << " to " << districts[team == 0 ? 0 : 2].name
                      << " direction " << direction << " native walked " << walked << " m, "
                      << ticks << " ticks, remaining " << remaining << " m, swam " << swam << ".\n";
            check(remaining <= .6 && !swam, std::string(camps[team].name) + " dry walking approach");
        }
    }
}

void mine_entry_fixture(const Catalog &catalog,const Battlefield &field) {
    Match match(catalog,field);auto &world=match.world();const auto &space=field.terrain.space();
    world.ai=false;check(match.join(0,1),"Mine entry fixture deploys a player");
    const auto player=world.possessed();step(match,battleground_preparation_ticks+1);
    const auto found=std::ranges::find_if(field.props,[](const auto &p){return p.visual=="tideglass:mine_entrance";});
    check(found!=field.props.end(),"Source mine House is present");
    const auto at=[&](double x,double y,double z){return space.offset(found->position,x,y,z,found->yaw);};
    const auto foot=at(4.65,mine_house_stair_foot+.05,13.9),head=at(4.65,mine_house_floor+.02,3.65),inside=at(4.65,mine_house_floor+.02,-4.4);
    place(match,player,foot,"Mine raised stair foot");
    std::vector<h3::Vec> trace;bool swam=false;
    walk(match,head,600,"Mine raised front stair",&swam,&trace);
    walk(match,inside,450,"Mine raised work room",&swam,&trace);
    check(world.indoors(world.inspect(player)->position),"Mine upper work room is enclosed");
    walk(match,head,450,"Mine work room to landing",&swam,&trace);
    walk(match,foot,600,"Mine raised stair descent",&swam,&trace);
    check(!swam,"Mine upper stair remains dry");
    const auto entry=mine_entry(space);
    const auto ramp=[&](double y,double z){return space.offset(entry.center,0,y,z,entry.yaw);};
    place(match,player,ramp(1.3,-10.),"Mine undercroft threshold");
    walk(match,ramp(-1.3,10.),400,"Mine undercroft into portal loop",&swam,&trace);
    walk(match,field.fixed(mine_stations[1],mine_floor),1800,"Mine throat into first covered gallery",&swam,&trace);
    walk(match,field.fixed(mine_stations[0],mine_floor),1800,"Mine first gallery to rock throat",&swam,&trace);
    walk(match,ramp(1.3,-10.),400,"Mine undercroft return",&swam,&trace);
    double length=0.;for(std::size_t i=1;i<trace.size();++i)length+=space.dist(trace[i-1],trace[i]);
    check(!swam,"Mine lower passage remains dry");
    std::cout<<"Mine raised front stairs, work room and lower undercroft walked in both directions; "<<length<<" m sampled physical motion.\n";
}

void ship_start_fixture(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog,field);
    auto &world=match.world();
    const auto &space=field.terrain.space();
    world.ai=false;
    check(match.join(1,1),"Join the Landing crew in the ship hold");
    const auto player=world.possessed();
    const auto start=world.inspect(player)->position;
    check(world.indoors(world.inspect(player)->position),"Possessed Landing soldier starts inside the ship");
    step(match,battleground_preparation_ticks+1);
    const auto ship=field.fixed(ship_fit::site,camps[1].grade);
    const auto aboard=[&](double x,double y,double z){return space.offset(ship,x,y,z,ship_fit::yaw());};
    const auto &landing=field.bases[1].start;
    const auto dock=[&](double x,double z){return space.offset(landing.gate,x,0,z,landing.yaw);};
    const auto shore=field.terrain.surface(dock(5.2,34.));
    const std::array route{aboard(0,-4.75,6.),aboard(0,.025,-7.),aboard(5.,.025,-9.),
                           aboard(7.3,.025,-8.5),aboard(8.05,.025,0.),dock(-19.,-13.),dock(-12.5,-13.),dock(-10.,-14.5),
                           dock(-5.2,-15.8),dock(5.2,-15.8),dock(5.2,-6.),shore};
    std::vector<h3::Vec> trace;bool swam=false;
    for(std::size_t i=0;i<route.size();++i)
        walk(match,route[i],650,"Ship hold to shore leg "+std::to_string(i),&swam,&trace);
    double length=0.;for(std::size_t i=1;i<trace.size();++i)length+=space.dist(trace[i-1],trace[i]);
    check(!swam,"Ship hold exit reaches shore without swimming");
    std::vector<h3::Vec> reverse;swam=false;
    for(std::size_t i=route.size()-1;i>0;--i)
        walk(match,route[i-1],650,"Shore to ship hold leg "+std::to_string(i),&swam,&reverse);
    walk(match,start,650,"Shore to ship hold muster",&swam,&reverse);
    double returned=0.;for(std::size_t i=1;i<reverse.size();++i)returned+=space.dist(reverse[i-1],reverse[i]);
    check(!swam&&world.indoors(world.inspect(player)->position),"Ship return reaches the supported hold without swimming");
    std::cout<<"Landing player walked "<<length<<" m hold-to-shore and "<<returned<<" m back, without swimming.\n";
}

void water_fixture(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog,field);
    auto &world=match.world();const auto &space=field.terrain.space();
    world.ai=false;
    check(match.join(0,1),"Join a Tideglass swimmer");
    const auto player=world.possessed();
    step(match,battleground_preparation_ticks+1);

    // Enter from dry terrain using the same directional commands as a player;
    // the source ocean bed falls rapidly beyond this shallow coastal shelf.
    const auto bank=field.ground({-150.,-21.});
    const auto shallows=field.ground({-159.,-24.});
    const auto ocean=field.fixed({-168.,-21.},-1.53);
    place(match,player,bank,"Western dry bank");
    walk(match,shallows,500,"Dry bank to coastal shallows");
    check(world.inspect(player)->water.mode==water::Mode::Wade,"Walked into the surveyed coastal shallows");
    bool swam=false;std::vector<h3::Vec> coast;
    walk(match,ocean,500,"Coastal shallows to sea",&swam,&coast);
    check(swam&&world.inspect(player)->water.swimming(),"Walked from coastal shallows into swimming");
    const auto before=world.inspect(player)->water.breath.remaining;
    // Descend under player control to the surveyed seabed, sampling the real
    // water column on every tick. This catches an invisible shelf or a swimmer
    // passing through the bottom even when a surface crossing succeeds.
    match.player_intent({.target={},.swim_vertical=-1.});
    double nearest_bed=1e9, deepest=0.;
    for(Tick t=0;t<seconds(8);++t) {
        match.step();
        const auto *actor=world.inspect(player);
        const auto column=world.water_column(actor->position);
        check(column.present,"Coastal dive stays inside a real liquid column");
        const double height=space.height(actor->position), clearance=height-column.bed;
        nearest_bed=std::min(nearest_bed,clearance);
        deepest=std::max(deepest,column.surface-height);
        check(clearance>=-.02,"Coastal dive does not pass through the seabed");
        if(clearance<=.08)break;
    }
    match.player_intent({.target={}});step(match,seconds(1));
    std::cout<<"Coastal player reached "<<deepest<<" m below the surface, nearest seabed clearance "
             <<nearest_bed<<" m.\n";
    check(deepest>6.&&nearest_bed<=.12,"Coastal swimmer reaches the deep seabed");
    check(world.inspect(player)->water.mouth_wet&&world.inspect(player)->water.breath.remaining<before-1.,
          "Coastal dive submerges the mouth and consumes breath");
    match.player_intent({.target={},.swim_vertical=1.});step(match,seconds(8));
    match.player_intent({.target={}});
    check(!world.inspect(player)->water.mouth_wet&&world.inspect(player)->water.swimming(),
          "Coastal swimmer resurfaces");
    walk(match,bank,600,"Coastal swim to dry bank",&swam,&coast);
    check(world.inspect(player)->water.mode==water::Mode::Dry,"Coastal swimmer exits onto dry ground");

    const auto landing_bank=field.ground({141.,216.});
    const auto landing_shallows=field.ground({135.,216.});
    const auto landing_sea=field.fixed({126.,216.},-1.53);
    place(match,player,landing_bank,"Landing coastal bank");
    walk(match,landing_shallows,500,"Landing bank to shallows");
    check(world.inspect(player)->water.mode==water::Mode::Wade,"Walked into the Landing shallows");
    bool landing_swam=false;
    walk(match,landing_sea,600,"Landing shallows to sea",&landing_swam);
    check(landing_swam&&world.inspect(player)->water.swimming(),"Landing shallows lead into swimming");
    walk(match,landing_bank,600,"Landing swim to dry bank",&landing_swam);
    check(world.inspect(player)->water.mode==water::Mode::Dry,"Landing swimmer exits onto dry ground");

    // Stage in separate columns, then move the actual actor in both directions.
    // These probes include the channel beneath the west bridge and deep water
    // beneath the Landing vessel. No per-frame teleport or support substitute.
    const auto crossing=[&](h3::Vec first,h3::Vec second,std::string_view label,unsigned region) {
        const auto source=world.water_column(first),dest=world.water_column(second);
        check(source.present&&dest.present&&source.region==region&&dest.region==region,
              std::string(label)+" has the expected source liquid columns");
        check(world.relocate_actor(player,first),std::string(label)+" admits a swimmer");
        step(match,1);check(world.inspect(player)->water.swimming(),std::string(label)+" starts in swimming mode");
        std::vector<h3::Vec> trace;bool ever_swam=false;
        walk(match,second,700,std::string(label)+" outbound",&ever_swam,&trace);
        walk(match,first,700,std::string(label)+" return",&ever_swam,&trace);
        double length=0.,minimum_clearance=1e9,maximum_depth=0.;
        for(std::size_t i=0;i<trace.size();++i) {
            const auto col=world.water_column(trace[i]);
            check(col.present&&col.region==region,std::string(label)+" remains in its liquid region");
            const auto height=space.height(trace[i]);
            minimum_clearance=std::min(minimum_clearance,height-col.bed);
            maximum_depth=std::max(maximum_depth,col.surface-col.bed);
            if(i)length+=space.dist(trace[i-1],trace[i]);
        }
        check(ever_swam&&minimum_clearance>=-.02,std::string(label)+" stayed above the measured bed");
        std::cout<<label<<" swam "<<length<<" m out and back, maximum column depth "<<maximum_depth
                 <<" m, minimum feet clearance "<<minimum_clearance<<" m.\n";
    };
    const auto bridge_side=[&](double side) {
        const auto at=field.bridge_point(0,side,0.);
        return space.lift(space.ground(at),field.terrain.water_level_at(at)-1.53);
    };
    crossing(bridge_side(-8.),bridge_side(8.),"Waterworks west bridge channel",2);
    crossing(field.fixed({60.,225.},-3.),field.fixed({84.,225.},-3.),"Landing ship underwater",1);
    std::cout<<"Walked both coastal banks through wading and swimming and back; dived and resurfaced in the western sea.\n";
}

// Exercise the surveyed lower waterway itself, rather than merely sampling
// its bed or teleporting between the waterfall and Waterworks. The initial
// relocation stages one swimmer; all subsequent positions come from native
// player movement and collision on the sloping liquid surface.
void waterfall_fixture(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog,field);
    auto &world=match.world();const auto &space=field.terrain.space();
    world.ai=false;
    check(match.join(0,1),"Join a waterfall swimmer");
    const auto player=world.possessed();
    step(match,battleground_preparation_ticks+1);
    constexpr std::array channel{Site{150.,-72.},Site{162.,-93.},Site{165.,-105.},
                                 Site{168.,-111.},Site{171.,-126.},Site{168.,-135.},
                                 Site{168.,-141.},Site{171.,-147.},Site{175.5,-147.}};
    const auto swimmer=[&](Site site) {
        const auto base=field.fixed(site,0.);
        const auto column=world.water_column(base);
        check(column.present&&column.region==2&&column.surface-column.bed>1.9,
              "Waterfall waypoint is a deep freshwater column");
        return field.fixed(site,column.surface-1.53);
    };
    std::array<h3::Vec,channel.size()> points;
    for(std::size_t i=0;i<channel.size();++i)points[i]=swimmer(channel[i]);
    check(world.relocate_actor(player,points.front()),"Stage a swimmer in the lower waterfall channel");
    step(match,1);
    bool swam=false;std::vector<h3::Vec> trace;
    const auto dive=[&] {
        const auto column=world.water_column(world.inspect(player)->position);
        const double target=column.surface-3.5;
        match.player_intent({.target={},.swim_vertical=-1.});
        for(Tick tick=0;tick<seconds(3)&&space.height(world.inspect(player)->position)>target;++tick) {
            trace.push_back(world.inspect(player)->position);match.step();
        }
        check(space.height(world.inspect(player)->position)<=target+.15,"Dive below the waterfall footbridge");
    };
    const auto surface=[&] {
        match.player_intent({.target={},.swim_vertical=1.});
        for(Tick tick=0;tick<seconds(5);++tick) {
            trace.push_back(world.inspect(player)->position);match.step();
            if(!world.inspect(player)->water.mouth_wet)break;
        }
        check(!world.inspect(player)->water.mouth_wet&&world.inspect(player)->water.swimming(),
              "Surface in the waterfall channel");
    };
    // The measured wooden bridge crosses the channel. Dive below its deck,
    // then resurface on the upstream side rather than passing through it.
    dive();
    walk(match,field.fixed(channel[1],space.height(world.inspect(player)->position)),1100,
         "Under waterfall footbridge upstream",&swam,&trace);
    surface();
    for(std::size_t i=2;i<points.size();++i)
        walk(match,points[i],1100,"Waterfall channel upstream "+std::to_string(i),&swam,&trace);
    for(std::size_t i=points.size()-1;i>1;--i)
        walk(match,points[i-1],1100,"Waterfall channel downstream "+std::to_string(i),&swam,&trace);
    dive();
    walk(match,field.fixed(channel[0],space.height(world.inspect(player)->position)),1100,
         "Under waterfall footbridge downstream",&swam,&trace);
    surface();
    double length=0.,minimum_clearance=1e9,maximum_depth=0.;
    for(std::size_t i=0;i<trace.size();++i) {
        const auto column=world.water_column(trace[i]);
        check(column.present&&column.region==2,"Waterfall swimmer remains in the freshwater channel");
        minimum_clearance=std::min(minimum_clearance,space.height(trace[i])-column.bed);
        maximum_depth=std::max(maximum_depth,column.surface-column.bed);
        if(i)length+=space.dist(trace[i-1],trace[i]);
    }
    check(swam&&minimum_clearance>=-.02,"Waterfall channel is swum above its real bed");
    std::cout<<"Waterfall channel swam "<<length<<" m upstream and back, maximum column depth "
             <<maximum_depth<<" m, minimum feet clearance "<<minimum_clearance<<" m.\n";

    // Check a real dry-bank connection near Waterworks as well as the deep
    // channel. A swimmer must be able to enter and leave the sloping shore.
    const auto bank=field.ground({138.,-90.});
    place(match,player,bank,"Waterworks waterfall bank");
    bool bank_swim=false;std::vector<h3::Vec> bank_trace;
    const auto bank_water=swimmer({153.,-90.});
    walk(match,bank_water,900,"Waterworks bank into waterfall channel",&bank_swim,&bank_trace);
    check(bank_swim&&world.inspect(player)->water.swimming(),"Waterworks bank reaches swimming water");
    walk(match,points[1],900,"Waterworks bank to main waterfall channel",&bank_swim,&bank_trace);
    walk(match,bank_water,900,"Main waterfall channel to Waterworks bank",&bank_swim,&bank_trace);
    walk(match,bank,900,"Waterfall channel to Waterworks bank",&bank_swim,&bank_trace);
    check(world.inspect(player)->water.mode==water::Mode::Dry,"Waterfall swimmer returns to the dry bank");
    double bank_length=0.;
    for(std::size_t i=1;i<bank_trace.size();++i)bank_length+=space.dist(bank_trace[i-1],bank_trace[i]);
    std::cout<<"Waterworks bank traversed "<<bank_length<<" m into the channel and back.\n";

    const auto yard=field.ground({114.,-96.});
    place(match,player,yard,"Waterworks objective approach");
    bool yard_swim=false;std::vector<h3::Vec> yard_trace;
    walk(match,bank,1200,"Waterworks objective to waterfall bank",&yard_swim,&yard_trace);
    walk(match,yard,1200,"Waterfall bank to Waterworks objective",&yard_swim,&yard_trace);
    check(!yard_swim,"Waterworks objective approach remains on dry land");
    double yard_length=0.;
    for(std::size_t i=1;i<yard_trace.size();++i)yard_length+=space.dist(yard_trace[i-1],yard_trace[i]);
    std::cout<<"Waterworks objective approach walked "<<yard_length<<" m to the bank and back.\n";

    // Both in-bounds instances of this source bridge have independent decks.
    // Stage on each deck, walk off onto both banks and return across both ways.
    struct StreamBridge {const char *name;Site site;double height,scale,bearing;};
    const std::array bridges{
        StreamBridge{"Western stream footbridge",from_source(976.08952,1141.58073),12.6521*.72,.72,12.},
        StreamBridge{"Waterfall footbridge",from_source(1004.92448,883.72428),12.13648*.72,2.1425781*.72,13.}};
    for(const auto &fit:bridges) {
        const double yaw=fitted_heading(fit.site,fit.bearing*std::numbers::pi/180.+std::numbers::pi/2,fit.height);
        const auto bridge=field.fixed(fit.site,fit.height);
        const auto end=[&](double z){return space.offset(bridge,0,.32*fit.scale,z*fit.scale,yaw);};
        const auto a=end(-8.),b=end(8.);
        const auto shore=[&](double z){return world.terrain().surface(space.offset(bridge,0,0,z*fit.scale,yaw));};
        const auto shore_a=shore(-11.),shore_b=shore(11.);
        place(match,player,a,std::string(fit.name)+" deck");
        bool fell_into_water=false;std::vector<h3::Vec> bridge_trace;
        walk(match,shore_a,800,std::string(fit.name)+" first bank",&fell_into_water,&bridge_trace);
        walk(match,b,800,std::string(fit.name)+" outbound",&fell_into_water,&bridge_trace);
        walk(match,shore_b,800,std::string(fit.name)+" far bank",&fell_into_water,&bridge_trace);
        walk(match,a,800,std::string(fit.name)+" return",&fell_into_water,&bridge_trace);
        check(!fell_into_water,std::string(fit.name)+" remains above water in both directions");
        double bridge_length=0.;
        for(std::size_t i=1;i<bridge_trace.size();++i)bridge_length+=space.dist(bridge_trace[i-1],bridge_trace[i]);
        std::cout<<fit.name<<" walked "<<bridge_length<<" m across and back without swimming.\n";
    }

    // The broad lower boulder has an explicitly approximated standing patch.
    // Stage on that supported patch and walk across it; this does not claim
    // that a swimmer can climb onto the boulder from every side.
    const auto rock_site=from_source(905.47135,848.25749);
    constexpr double rock_height=13.41907*.72,rock_scale=13.3496094*.72/4.;
    const double rock_yaw=fitted_heading(rock_site,323.*std::numbers::pi/180.,rock_height);
    const auto rock=field.fixed(rock_site,rock_height);
    const auto rock_point=[&](double x){return space.offset(rock,(x-.008)*rock_scale,
        (.359+2.13*.5)*rock_scale,.104*rock_scale,rock_yaw);};
    // The second source boulder overlaps the eastern half of this patch;
    // use the clear western section instead of placing a body inside it.
    const auto rock_a=rock_point(.65),rock_b=rock_point(1.25);
    place(match,player,rock_a,"Waterfall boulder standing patch");
    bool rock_swim=false;std::vector<h3::Vec> rock_trace;
    walk(match,rock_b,360,"Waterfall boulder crossing",&rock_swim,&rock_trace);
    walk(match,rock_a,360,"Waterfall boulder return",&rock_swim,&rock_trace);
    check(!rock_swim,"Waterfall boulder patch remains above water");
    double rock_length=0.;
    for(std::size_t i=1;i<rock_trace.size();++i)rock_length+=space.dist(rock_trace[i-1],rock_trace[i]);
    std::cout<<"Waterfall boulder patch walked "<<rock_length<<" m across and back.\n";
}

// The source shows a character above the lower pool. Stage on the fitted rock
// and use an ordinary jump, swim and shore walk to get back to Waterworks;
// no relocation is used after the initial placement on the rock.
void waterfall_rock_exit_fixture(const Catalog &catalog,const Battlefield &field) {
    Match match(catalog,field);auto &world=match.world();const auto &space=field.terrain.space();
    world.ai=false;
    check(match.join(0,1),"Join the waterfall rock exit fixture");
    const auto player=world.possessed();step(match,battleground_preparation_ticks+1);
    const auto rock_site=from_source(905.47135,848.25749);
    constexpr double rock_height=13.41907*.72,rock_scale=13.3496094*.72/4.;
    const double yaw=fitted_heading(rock_site,323.*std::numbers::pi/180.,rock_height);
    const auto root=field.fixed(rock_site,rock_height);
    const auto top=space.offset(root,(1.25-.008)*rock_scale,(.359+2.13*.5)*rock_scale,.104*rock_scale,yaw);
    const auto column=world.water_column(root);
    std::cout<<"Lower rock root height "<<space.height(root)<<" m, bed "<<column.bed
             <<" m, water surface "<<column.surface<<" m, standing height "<<space.height(top)<<" m.\n";
    check(column.present,"Lower rock sits over the fitted freshwater pool");
    place(match,player,top,"Waterfall boulder exit");
    const auto swim=[&](Site site) {
        const auto point=field.fixed(site,0.);const auto water=world.water_column(point);
        check(water.present&&water.surface-water.bed>1.9,"Rock exit waypoint is swimming water");
        return field.fixed(site,water.surface-1.53);
    };
    const std::array channel{Site{176.,-150.},Site{174.,-150.},Site{171.,-149.},Site{171.,-147.},Site{168.,-141.},Site{168.,-135.},
        Site{171.,-126.},Site{168.,-111.},Site{165.,-105.},Site{162.,-93.},Site{153.,-90.}};
    // Jump into the narrow channel-side opening. The direct line from the
    // middle of the patch crosses a separate source-fitted boulder.
    const double direction=0.;
    const auto target=space.offset(top,9*std::sin(direction),0,9*std::cos(direction));
    const auto axes=space.frame(top);const auto ray=space.log(top,target);
    const double x=space.dot(ray,axes.east),z=space.dot(ray,axes.north),length=std::hypot(x,z);
    check(length>0.,"Rock exit has a horizontal direction");
    match.player_intent({.east=x/length,.north=z/length,.target={},.facing_yaw=std::atan2(x,z),.facing=true});
    check(match.player_jump(),"Jump from the supported waterfall boulder");
    bool swam=false;std::vector<h3::Vec> trace;
    for(Tick tick=0;tick<seconds(5);++tick) {
        trace.push_back(world.inspect(player)->position);match.step();
        swam|=world.inspect(player)->water.swimming();
    }
    check(swam,"Boulder jump reaches the water through the clear side");
    for(const auto point:channel)walk(match,swim(point),1200,"Waterfall boulder to bank",&swam,&trace);
    walk(match,field.ground({138.,-90.}),1200,"Waterfall water to dry bank",&swam,&trace);
    check(swam&&world.inspect(player)->water.mode==water::Mode::Dry,"Rock exit reaches the dry bank after swimming");
    walk(match,field.ground({114.,-96.}),1200,"Waterfall bank to Waterworks",&swam,&trace);
    double distance=0.;for(std::size_t i=1;i<trace.size();++i)distance+=space.dist(trace[i-1],trace[i]);
    std::cout<<"Jumped from the boulder and travelled "<<distance<<" m through the pool to Waterworks.\n";
}

void play_fixture(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    const auto &h = field.terrain.space();
    world.ai = false;
    check(world.actors().size() == 16, "Eight actors per crew");
    for(const auto actor:world.actors())if(world.inspect(actor)->faction==1)
        check(world.indoors(world.inspect(actor)->position),"Landing roster starts inside the supported hold");
    check(match.phase() == Phase::Deployment, "Deployment phase");
    check(match.join(0, 1), "Join selected crew and Archer role");
    const auto player = world.possessed();
    const auto &start = field.bases[0].start;
    const auto inside_gate = start.point(field.terrain, 0, -4.3), outside_gate = start.point(field.terrain, 0, 4.3);
    check(!world.visible_at(eye(h, inside_gate), eye(h, outside_gate)), "Closed gate blocks LOS");
    check(!match.request_channel(player, site_count) && !match.interact(), "Preparation prevents tuning");
    step(match, battleground_preparation_ticks - 1);
    check(match.phase() == Phase::Preparation && !world.combat, "Whole preparation before release");
    match.step();
    check(match.phase() == Phase::Battle && world.combat, "Native release enables the battle");
    check(world.visible_at(eye(h, inside_gate), eye(h, outside_gate)), "Gate clears LOS after release");
    place(match, player, inside_gate, "Starting yard");
    walk(match, outside_gate, 140, "Released starting gate");
    check(match.player_mount(), "Outdoor mount input queued");
    step(match, limits::mount_cast_ticks + 1);
    check(world.inspect(player)->mount.riding(), "Native class mount completes outdoors");
    check(match.player_mount(), "Dismount input queued");
    match.step();
    check(!world.inspect(player)->mount.riding(), "Dismount ends the ride immediately");
    step(match, seconds(3));
    check(world.inspect(player)->mount.phase == MountPhase::Foot, "Native dismount completes");

    for (std::size_t bridge = 0; bridge < crossings.size(); ++bridge) {
        const auto from = field.terrain.surface(field.bridge_point(bridge, 0., -15.2));
        const auto toward = field.terrain.surface(field.bridge_point(bridge, 0., 15.2));
        check(world.supported(field.bridge_point(bridge, 0, 0), .36), "Bridge midspan is supported");
        place(match, player, from, crossings[bridge].name);
        walk(match, toward, 385, crossings[bridge].name);
        walk(match, from, 385, crossings[bridge].name);
    }
    // Source-aligned cottages have real apertures, recessed rooms and steps.
    for (const auto &prop : field.props) {
        if (prop.visual != "tideglass:cottage" && prop.visual != "tideglass:house_e" &&
            prop.visual != "tideglass:house_c" && prop.visual != "tideglass:stronghold_hall") continue;
        if(!field.terrain.within_boundary(prop.position))continue;
        const auto found=std::ranges::find(buildings,prop.name,&Building::name);
        check(found!=buildings.end(),"Playable building has an authoring record");
        const double front=found->depth*.5+found->body_z,door=found->door;
        const auto at=[&](double x,double y,double z){return h.offset(prop.position,x,y,z,prop.yaw);};
        const auto porch=at(door,-.84,front+4.0);
        place(match,player,porch,prop.name+" stair foot");
        walk(match,at(door,.035,front-.9),260,prop.name+" entry");
        walk(match,at(door,.035,found->body_z),280,prop.name+" interior");
        check(world.indoors(world.inspect(player)->position),prop.name+" native indoor volume");
        walk(match,porch,320,prop.name+" exit");
    }
    check(water_region(48.,-132.)==2&&std::abs(elevation(48.,-132.)-surveyed_elevation(48.,-132.))<.1,
          "House C's projecting roof leaves the measured riverbed and liquid mask intact");
    for(const auto sample:std::array{Site{48.,-132.},Site{102.,-75.},Site{105.,-72.},Site{108.,-69.}})
        check(water_region(sample.east,sample.north)==2&&
              surveyed_elevation(sample.east,sample.north)<water_level(sample.east,sample.north)&&
              std::abs(elevation(sample.east,sample.north)-surveyed_elevation(sample.east,sample.north))<.001,
              "Bridge/house aprons preserve submerged source river sections");
    const auto gallery_top=field.loft_point(house_stair_x,house_gallery_rise+.01,house_gallery_z);
    const double house_front=buildings[5].depth*.5+buildings[5].body_z;
    const auto house_porch=field.loft_point(0,-.84,house_front+4.0);
    place(match,player,house_porch,"House C connected attic route");
    walk(match,field.loft_point(0,.035,house_front-.9),260,"House C from porch to room");
    walk(match,field.loft_point(house_stair_x,.04,house_stair_head_z),260,"House C room to stair foot");
    walk(match,gallery_top,340,"Waterworks upper gallery");
    check(world.indoors(world.inspect(player)->position),"Source-height gallery remains inside the hollow high attic");
    walk(match,field.loft_point(2.5,house_gallery_rise+.01,-4.3),180,"House C upper landing");
    walk(match,field.loft_point(2.2,house_gallery_rise+.01,-3.2),180,"House C gallery turn");
    walk(match,field.loft_point(0,house_gallery_rise+.01,house_rear_stair_head_z),180,"House C rear bay stair head");
    walk(match,field.loft_point(0,house_rear_floor+.01,house_rear_stair_foot_z),260,"House C supported rear bay");
    walk(match,field.loft_point(0,house_rear_floor+.01,-13.5),180,"House C rear bay window");
    check(world.indoors(world.inspect(player)->position),"Projecting rear bay has a real indoor volume");
    walk(match,field.loft_point(0,house_rear_floor+.01,house_rear_stair_foot_z),180,"House C rear bay return");
    walk(match,field.loft_point(0,house_gallery_rise+.01,house_rear_stair_head_z),260,"House C rear bay ascent");
    walk(match,field.loft_point(2.2,house_gallery_rise+.01,-3.2),180,"House C gallery return turn");
    walk(match,field.loft_point(2.5,house_gallery_rise+.01,-4.3),180,"House C upper landing return");
    walk(match,gallery_top,180,"House C upper stair return");
    walk(match,field.loft_point(house_stair_x,.04,house_stair_head_z),340,"House C attic descent");
    walk(match,field.loft_point(0,.035,house_front-.9),240,"House C room return");
    walk(match,house_porch,260,"House C connected route exit");
    std::cout << "Walked both bridges and every authored cottage entry/interior; climbed House C.\n";

    const auto &landing=field.bases[1];
    const auto dock_inside=h.offset(landing.start.gate,5.2,0,-6.,landing.start.yaw);
    const auto shore=field.terrain.surface(h.offset(landing.start.gate,5.2,0,34.,landing.start.yaw));
    place(match,player,dock_inside,"Landing dock");
    walk(match,shore,500,"Landing gate and shore gangway");
    walk(match,dock_inside,500,"Shore return to landing");
    const auto ship=field.fixed(ship_fit::site,camps[1].grade);
    const auto aboard=[&](double x,double y,double z){return h.offset(ship,x,y,z,ship_fit::yaw());};
    walk(match,h.offset(landing.start.gate,5.2,0,-15.8,landing.start.yaw),300,"Dock side-pier approach around staging roster");
    walk(match,aboard(8.05,.025,0),400,"Side dock to ship boarding aperture");
    walk(match,aboard(5.,.025,-7.),300,"Ship starboard deck");
    walk(match,aboard(0,.025,-7.),240,"Ship hold stair head");
    walk(match,aboard(0,-4.75,6.),300,"Ship hold descent");
    check(world.indoors(world.inspect(player)->position),"Ship hold is an enclosed native volume");
    walk(match,aboard(0,.025,-7.),300,"Ship hold ascent");
    walk(match,aboard(5.,.025,-9.),240,"Ship hatch to side deck");
    walk(match,aboard(5.,.025,17.),400,"Ship foredeck side aisle");
    walk(match,aboard(3.,.025,25.),240,"Ship foredeck around foremast");
    walk(match,aboard(0,.025,29.),200,"Ship shortened measured bow deck");
    walk(match,aboard(3.,.025,25.),200,"Ship bow deck return");
    walk(match,aboard(5.,.025,17.),240,"Ship foremast return aisle");
    walk(match,aboard(7.,.025,8.),240,"Ship outer deck return");
    walk(match,aboard(7.,.025,-7.),300,"Ship return around source cargo");
    const double cabin_yaw=h.transport_yaw(ship,landing.room,ship_fit::yaw());
    const auto cabin=[&](double x,double y,double z){return h.offset(landing.room,x,y,z,cabin_yaw);};
    walk(match,aboard(5.,.025,-12.),260,"Ship aft deck approach");
    walk(match,cabin(0,.025,11.),240,"Ship aft stairs");
    walk(match,cabin(0,ship_fit::upper_floor,-7.),400,"Ship upper cabin and quarterdeck");

    const auto entry=mine_entry(h);
    const auto ramp=[&](double x,double y,double z){return h.offset(entry.center,x,y,z,entry.yaw);};
    place(match,player,ramp(0,1.3,-10.),"Mine entry threshold");
    walk(match,ramp(0,-1.3,10.),300,"Mine ramp descent");
    for(std::size_t i=1;i<std::size(mine_stations);++i) {
        walk(match,field.fixed(mine_stations[i],mine_floor),1800,"Mine portal loop leg "+std::to_string(i));
        check(field.terrain.enclosed(field.fixed(mine_stations[i],mine_floor)),"Mine portal has real covering terrain");
    }
    std::cout<<"Walked the landing shore route, ship hold/upper cabin and the covered mine portal loop.\n";

    const auto approach = [&](std::size_t site, double x) {
        return field.terrain.surface(h.offset(field.posts[site].point, x, 0, 0));
    };
    place(match, player, approach(0, 2.7), "Windlight approach");
    check(match.interact(), "Player can tune a nearby neutral site");
    step(match, channel_time - 1);
    check(match.channel_site() == 0 && match.rules().sites()[0].challenger == -1, "No early tuning");
    match.player_intent({.north = 1., .target = {}});
    match.player_intent({.target = {}});
    check(!match.channel_site() && match.rules().sites()[0].challenger == -1, "Movement interrupts tuning");
    check(match.interact(), "Can retune after moving");
    check(world.damage_actor(player, 4., 1), "Native hostile damage");
    match.step();
    check(!match.channel_site() && match.stats().interrupted == 2, "Damage interrupts tuning");
    step(match, seconds(1));
    check(match.interact(), "Can tune again after damage");
    step(match, channel_time);
    check(match.rules().sites()[0].challenger == 0 && match.rules().bases(0) == 0, "Claim enters contention");
    step(match, contention_time - 1);
    check(match.rules().bases(0) == 0, "No early ownership");
    match.step();
    check(match.rules().bases(0) == 1, "Ownership after 30 seconds");
    check(world.objects()[field.posts[0].prism].faction==0,"Held flag observes blue faction identity");
    check(h.dist(match.resurrection_site(0, field.posts[0].point), field.posts[0].yard) < .01,
          "Owned objective serves as crew graveyard");

    Handle enemy{};
    for (const auto body : world.actors())
        if (world.inspect(body)->faction == 1) { enemy = body; break; }
    place(match, enemy, approach(0, -2.7), "Enemy Windlight approach");
    check(match.request_channel(enemy, 0), "Non-possessed actor uses same channel");
    step(match, channel_time);
    check(match.rules().bases(0) == 0 && match.stats().assaults == 1, "Assault suspends held income");
    check(world.objects()[field.posts[0].contention].faction==1,"Assault indicator observes red challenger identity");
    check(h.dist(match.resurrection_site(0, field.posts[0].point), field.bases[0].yard) < .01,
          "Contested graveyard selects fallback");
    check(match.interact(), "Defender can retune the post");
    step(match, channel_time);
    check(match.rules().bases(0) == 1 && match.stats().defenses == 1, "Defense restores ownership immediately");

    for (std::size_t i = 0; i < site_count; ++i) {
        place(match, player, field.posts[i].supply, supply_names[i]);
        match.step();
        check(!match.pickup_available(i) && match.remaining_buffs()[i] > 0., supply_names[i]);
    }
    check(world.kill(player), "Native casualty");
    match.step();
    check(!world.possessed() && match.waiting_at() && match.respawn_remaining() > 0., "Player waits for wave");
    step(match, wave_period);
    const auto reborn = world.possessed();
    check(reborn && reborn != player && match.stats().respawns >= 1, "Wave restores player possession");
    if(h.dist(world.inspect(reborn)->position,field.posts[0].yard)>=6.) {
        const auto p=h.fermi(world.inspect(reborn)->position),q=h.fermi(field.posts[0].yard);
        std::cerr<<"Wave actual "<<p[0]<<' '<<p[1]<<' '<<p[2]<<" expected "<<q[0]<<' '<<q[1]<<' '<<q[2]<<'\n';
    }
    check(h.dist(world.inspect(reborn)->position, field.posts[0].yard) < 6., "Wave spawned at controlled yard");
    step(match, seconds(100));
    for (std::size_t i = 0; i < site_count; ++i)
        check(match.pickup_available(i) && match.stats().pickups[i] == 1, "Pickup reappears on schedule");

    const auto shallows=field.ground({-159.,-24.}),dry_bank=field.ground({-150.,-21.});
    place(match,reborn,shallows,"Western source-mask shallows");
    match.step();
    check(world.inspect(reborn)->water.mode==water::Mode::Wade,"Source-mask shallows admit native wading");
    check(world.relocate_actor(reborn,field.fixed({-171.,-30.},-3.)),"Admit swimmer in native coastal water");
    match.step();
    check(world.inspect(reborn)->water.swimming()&&world.inspect(reborn)->water.mouth_wet,
          "Native source-mask deep water submerges the swimmer");
    const double breath=world.inspect(reborn)->water.breath.remaining;
    step(match,seconds(2));
    check(world.inspect(reborn)->water.breath.remaining<breath-1.8,"Submerged mouth drains native breath");
    match.player_intent({.target={},.swim_vertical=1.});
    step(match,seconds(3));
    match.player_intent({.target={}});
    check(!world.inspect(reborn)->water.mouth_wet&&world.inspect(reborn)->water.swimming(),
          "Native ascend reaches the breathable coastal surface");
    walk(match,field.fixed({-168.,-21.},-1.53),300,"Coastal swim around the source rowboat");
    walk(match,dry_bank,500,"Western coastal swim and shore exit");
    check(world.inspect(reborn)->water.mode==water::Mode::Dry,"Native shoreline returns the player to dry walking");

    const auto void_placement=field.fixed({400,0},20.);
    check(!field.terrain.within_boundary(void_placement)&&!world.teleport(reborn,void_placement),
          "Native perimeter excludes background terrain");
    check(world.relocate_actor(reborn,void_placement),"Stage outside admission perimeter");
    step(match,2);
    check(!world.possessed()&&match.stats().recoveries==1,"Boundary recovery uses a casualty and wave");
    check(match.rules().sites()[0].held_by() == 0, "Holding a post has no automatic expiry");
    std::cout << "Checked mounts, 4-second claiming, interruption, 30-second contention, assault/defense, "
                 "3 pickups and respawns, ownership-based wave, wading/swimming/breath and shore/perimeter recovery.\n";
}

void launch_fixture(const Catalog &catalog, const Battlefield &field, bool handoff=false) {
    Match match(catalog,field);
    if(handoff)check(match.join(1,1),"Take control of a Landing soldier in the hold");
    match.watch();const auto initial=match.world().actors();
    std::vector<bool> departed(initial.size());const auto &space=field.terrain.space();
    for(Tick tick=0;tick<seconds(100);++tick) {
        match.step();
        for(std::size_t i=0;i<initial.size();++i)if(const auto *a=match.world().inspect(initial[i]))
            departed[i]=departed[i]||field.bases[std::size_t(a->faction)].start.progress(field.terrain,a->position)>5.;
        if(std::ranges::all_of(departed,[](bool value){return value;}))break;
    }
    for(std::size_t i=0;i<initial.size();++i)if(!departed[i])if(const auto *a=match.world().inspect(initial[i])) {
        const auto &base=field.bases[std::size_t(a->faction)].start;const auto axes=space.frame(base.gate,base.yaw);
        const auto local=space.log(base.gate,a->position);
        std::cerr<<"Undeparted team/slot "<<a->faction<<'/'<<i%roster_size<<" gate-local "<<space.dot(local,axes.east)<<' '<<space.dot(local,axes.up)<<' '<<space.dot(local,axes.north)
                 <<" moving "<<a->moving<<" route "<<a->waypoint<<'/'<<a->route.size()<<" blocked "<<a->blocked_at<<" traffic "<<a->traffic_until<<'\n';
        if(const auto report=match.world().actor_control_report(a->handle))
            std::cerr<<"Policy "<<report->policy<<" reason "<<report->reason<<" error "<<report->error
                     <<" plans "<<report->plans<<" failures "<<report->failures<<'\n';
        if(const auto *command=match.world().actor_controls(a->handle);command&&command->destination) {
            const auto ship=field.fixed(ship_fit::site,camps[1].grade);
            const auto axes=space.frame(ship,ship_fit::yaw());
            const auto pos=space.log(ship,a->position),dest=space.log(ship,*command->destination);
            const auto floor=match.world().walking_surface(*command->destination,a->position,catalog.units.at(a->base).radius);
            std::cerr<<"Ship-local position "<<space.dot(pos,axes.east)<<' '<<space.dot(pos,axes.up)<<' '<<space.dot(pos,axes.north)
                     <<" requested "<<space.dot(dest,axes.east)<<' '<<space.dot(dest,axes.up)<<' '<<space.dot(dest,axes.north)
                     <<" movement "<<static_cast<int>(command->movement)<<" floor "<<bool(floor)<<'\n';
            for(const auto &object:match.world().objects())
                if(object.enabled&&object_body_overlap(object,space,*command->destination,catalog.units.at(a->base).radius,1.9))
                    std::cerr<<"Requested-step obstruction "<<object.name<<'\n';
        }
        const auto ray=space.log(a->position,a->move_goal);const auto next=space.exp(a->position,ray*(.3/space.norm(ray)));
        for(const auto &o:match.world().objects())if(o.enabled&&object_body_overlap(o,space,next,.58,1.9))std::cerr<<"Launch obstruction "<<o.name<<" ["<<o.base<<"]\n";
        for(const auto p:match.world().combat_route_drawing(a->handle).points) {
            const auto q=space.log(base.gate,p);
            std::cerr<<"Launch route point "<<space.dot(q,axes.east)<<' '<<space.dot(q,axes.up)<<' '<<space.dot(q,axes.north)<<'\n';
        }
    }
    check(std::ranges::all_of(departed,[](bool value){return value;}),"All sixteen bots leave the two staging areas through native navigation");
    std::cout<<"All sixteen initial bots departed in "<<match.now()*limits::step<<" seconds"
             <<(handoff?" after a hold-to-AI handoff":"")<<".\n";
}

void bot_match(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    match.watch();
    std::array<std::array<bool,roster_size>,team_count> departed{};
    const auto initial=match.world().actors();
    std::size_t traced_failures=0;
    const bool trace_failures=std::getenv("CURVED_TIDEGLASS_TRACE_FAILURES")!=nullptr;
    for (Tick tick = 0; tick <= battleground_preparation_ticks + battle_limit &&
                        match.phase() != Phase::Complete; ++tick) {
        match.step();
        if(trace_failures) {
            const auto &world=match.world();const auto &space=field.terrain.space();
            const auto &failures=world.path_failure_details();
            while(traced_failures<failures.size()) {
                const auto &failure=failures[traced_failures++];
                const auto position=space.fermi(failure.requested);
                const auto column=world.water_column(failure.requested);
                std::cout<<"Failure trace tick "<<failure.tick<<" reason "<<failure.reason
                         <<" goal "<<position[0]<<' '<<position[1]<<' '<<position[2]
                         <<" terrain "<<field.terrain.height(failure.requested)
                         <<" supported "<<world.supported(failure.requested,failure.radius)
                         <<" local_floor "<<bool(world.walking_surface(failure.requested,failure.requested,failure.radius))
                         <<" water "<<column.present<<" surface "<<column.surface<<" bed "<<column.bed;
                for(const auto handle:world.actors()) {
                    const auto *actor=world.inspect(handle);
                    if(handle.ref==failure.actor) {
                        if(const auto report=world.actor_control_report(handle))
                            std::cout<<" policy_reason ["<<report->reason<<"]";
                    } else if(space.dist(actor->position,failure.requested)<.3)
                        std::cout<<" contact [team "<<actor->faction<<" airborne "<<actor->airborne
                                 <<" swimming "<<actor->water.swimming()<<"]";
                }
                std::cout<<'\n';
            }
        }
        for(std::size_t i=0;i<initial.size();++i)if(const auto *a=match.world().inspect(initial[i])) {
            const auto team=std::size_t(a->faction),slot=i%roster_size;
            if(field.bases[team].start.progress(field.terrain,a->position)>5.)departed[team][slot]=true;
        }
    }
    const auto &stats = match.stats();
    const auto &world = match.world().stats();
    bool all_departed=true;
    for(const auto &crew:departed)for(const bool left:crew)all_departed&=left;
    check(match.phase() == Phase::Complete, "Bounded bot match completed");
    std::cout << "Bot match at " << match.now() * limits::step << " s: " << match.rules().scores()[0] << '-'
              << match.rules().scores()[1] << ", " << stats.bot_channels << " bot channels, "
              << stats.secured << " captures, " << world.route_completions << " native routes, "
              << world.hits << " hits, " << stats.respawns << " respawns, "<<world.path_failures<<" failed paths; all initial bots departed "<<all_departed<<".\n";
    if(world.path_failures||!all_departed)for(const auto handle:match.world().actors()) {
        const auto *actor=match.world().inspect(handle);const auto p=field.terrain.space().fermi(actor->position);
        const auto goal=field.terrain.space().fermi(actor->move_goal);
        std::cout<<"Bot "<<actor->faction<<" at "<<p[0]<<' '<<p[1]<<' '<<p[2]
                 <<" goal "<<goal[0]<<' '<<goal[1]<<' '<<goal[2]<<" route "<<actor->route.size()
                 <<" failed "<<actor->path_failed<<" queued "<<actor->route_queued<<'\n';
    }
    for(const auto &failure:match.world().path_failure_details())
    {
        const auto from=field.terrain.space().fermi(failure.from),to=field.terrain.space().fermi(failure.admitted);
        std::cout<<"Path failure "<<failure.reason<<" radius "<<failure.radius<<" from "<<from[0]<<' '<<from[1]
                 <<" to "<<to[0]<<' '<<to[1]<<" starts "<<failure.search.starts.size()<<" finishes "<<failure.search.finishes.size()<<'\n';
    }
    check(stats.bot_channels >= 3 && stats.secured >= 2, "Bots reached and tuned several objectives");
    check(world.route_completions > 0 && world.hits > 0, "Bots used paths and native combat");
    check(match.rules().scores()[0] > 0 && match.rules().scores()[1] > 0, "Both crews controlled territory");
    check(std::ranges::none_of(match.world().path_failure_details(),[](const auto &failure) {
        return failure.reason=="goal_admission";
    }),"The sampled bot route failures contain no rejected destination");
    check(all_departed,"Every initial bot left its released staging area");
    Match restarted(catalog, field);
    check(restarted.phase() == Phase::Deployment && restarted.rules().scores() == std::array{0u, 0u} &&
              restarted.world().actors().size() == 16 &&
              restarted.world().objects()[field.bases[0].start.barrier].enabled, "Fresh deployment resets the round");
}

} // namespace

int main(int argc, char **argv) try {
    check(argc >= 2, "Pass the source directory");
    const fs::path root(argv[1]);
    scoring();
    const auto catalog = load_catalog(root / "assets", {}, root / "src/modes/tideglass/content", scenario_id);
    const Battlefield field(catalog);
    alignment(catalog,field);
    if(argc>2&&std::string_view(argv[2])=="--mine-entry") {mine_entry_fixture(catalog,field);return 0;}
    if(argc>2&&std::string_view(argv[2])=="--dressing") {dressing_fixture(catalog,field,argc>3?fs::path(argv[3]):fs::path{});return 0;}
    if(argc>2&&std::string_view(argv[2])=="--infrastructure") {infrastructure_fixture(catalog,field);return 0;}
    if(argc>2&&std::string_view(argv[2])=="--approaches") {approach_fixture(catalog,field);return 0;}
    if(argc>2&&std::string_view(argv[2])=="--ship-start") {ship_start_fixture(catalog,field);return 0;}
    if(argc>2&&std::string_view(argv[2])=="--water") {water_fixture(catalog,field);return 0;}
    if(argc>2&&std::string_view(argv[2])=="--waterfall") {waterfall_fixture(catalog,field);return 0;}
    if(argc>2&&std::string_view(argv[2])=="--waterfall-rock-exit") {waterfall_rock_exit_fixture(catalog,field);return 0;}
    if(argc>2&&std::string_view(argv[2])=="--launch") {launch_fixture(catalog,field);return 0;}
    if(argc>2&&std::string_view(argv[2])=="--launch-handoff") {launch_fixture(catalog,field,true);return 0;}
    if(argc>2 && std::string_view(argv[2])=="--survey") {
        using Json=nlohmann::json;
        std::cout<<"Terrain nodes "<<field.terrain.nodes().size()<<", props "<<field.props.size()<<", decisions "<<field.placement_decisions.size()<<'\n';
        Match survey_match(catalog,field);auto &world=survey_match.world();
        const auto &space=field.terrain.space();
        Json receipt={{"build","12.1.5.70783"},{"curvature_m",curvature},{"terrain_nodes",field.terrain.nodes().size()},{"props",field.props.size()}};
        for(std::size_t i=0;i<team_count;++i) {
            receipt["bases"].push_back({{"team",i},{"native_name",catalog.factions[i].name},{"faction",catalog.factions[i].id},
                {"source_side",i==0?"Alliance / Gilnean Stronghold":"Horde / Horde Landing"},{"color",catalog.factions[i].color},
                {"gate_native_fermi_m",space.fermi(field.bases[i].start.gate)},{"yard_native_fermi_m",space.fermi(field.bases[i].yard)},
                {"gate_yaw",field.bases[i].start.yaw},{"exit_native_fermi_m",space.fermi(field.bases[i].exit)}});
        }
        for(const auto handle:world.actors()) {
            const auto *actor=world.inspect(handle);
            receipt["initial_roster"].push_back({{"team",actor->faction},{"position",space.fermi(actor->position)},{"yaw",actor->yaw}});
        }
        for(std::size_t i=0;i<site_count;++i) {
            const auto p=field.posts[i].point;const auto q=space.fermi(p);
            receipt["anchors"].push_back({{"id",districts[i].key},{"name",districts[i].name},{"native_fermi_m",q},{"supported",world.supported(p,.36)}});
        }
        for(std::size_t i=0;i<site_count;++i)for(std::size_t j=i+1;j<site_count;++j) {
            const auto a=field.posts[i].point,b=field.posts[j].point;
            const double de=districts[i].post.east-districts[j].post.east,dn=districts[i].post.north-districts[j].post.north;
            receipt["anchor_pairs"].push_back({{"from",districts[i].name},{"to",districts[j].name},{"source_plan_fit_m",std::hypot(de,dn)},
                {"native_ground_geodesic_m",space.dist(space.ground(a),space.ground(b))},{"ambient_native_m",space.dist(a,b)}});
        }
        const std::array landmarks{
            std::pair{"Stronghold gate",field.bases[0].start.gate},std::pair{"Landing gate",field.bases[1].start.gate},
            std::pair{"Lighthouse",field.posts[0].point},std::pair{"Waterworks",field.posts[1].point},
            std::pair{"Mines",field.posts[2].point},std::pair{"Overlook",field.ground(from_source(1120,1100))},
            std::pair{"Island lighthouse",field.ground(from_source(1213,1358))}};
        for(std::size_t i=0;i<landmarks.size();++i)for(std::size_t j=i+1;j<landmarks.size();++j) {
            const auto a=landmarks[i].second,b=landmarks[j].second;
            const auto af=space.fermi(a),bf=space.fermi(b);
            const double chart=std::hypot(af[0]-bf[0],af[1]-bf[1]);
            receipt["landmark_pairs"].push_back({{"from",landmarks[i].first},{"to",landmarks[j].first},
                {"source_plan_units",chart/source_scale},{"source_plan_fit_m",chart},
                {"native_ground_geodesic_m",space.dist(space.ground(a),space.ground(b))},
                {"native_ambient_geodesic_m",space.dist(a,b)}});
        }
        for(const auto &decision:field.placement_decisions)receipt["placement_decisions"].push_back({{"reference",decision.reference},{"decision",decision.reason}});
        for(const auto &entry:field.dressing_supports)receipt["dressing_supports"].push_back({{"prop",entry.prop},{"reference",entry.reference},{"carrier",entry.carrier},{"adjustment_m",entry.adjustment}});
        for(const auto &prop:field.props)receipt["placements"].push_back({{"visual",prop.visual},{"name",prop.name},{"native_fermi_m",space.fermi(prop.position)},{"yaw",prop.yaw},{"scale",prop.scale},{"faction",prop.faction}});
        if(argc>3) {
            const fs::path output(argv[3]);fs::create_directories(output);
            std::ofstream(output/"native-metrics.json")<<receipt.dump(2)<<'\n';
            std::ofstream csv(output/"terrain-comparison.csv");
            csv<<"east,north,survey_height,native_height,water_region,water_level,inside\n";
            for(double n=-276;n<=426;n+=3.)for(double e=-333;e<=324;e+=3.)
                csv<<e<<','<<n<<','<<surveyed_elevation(e,n)<<','<<elevation(e,n)<<','<<water_region(e,n)<<','<<water_level(e,n)<<','<<inside(e,n)<<'\n';
        }
        return 0;
    }
    if (argc < 3 || std::string_view(argv[2]) != "--bots") {
        play_fixture(catalog, field);
        infrastructure_fixture(catalog, field);
        approach_fixture(catalog, field);
        ship_start_fixture(catalog, field);
        water_fixture(catalog, field);
    }
    if (argc < 3 || std::string_view(argv[2]) == "--bots")
        bot_match(catalog, field);
} catch (const std::exception &error) {
    std::cerr << "Tideglass Reach: " << error.what() << '\n';
    return 1;
}
