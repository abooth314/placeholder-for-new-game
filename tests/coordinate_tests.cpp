#include "ui/console.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
using namespace curved;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}
void near(double actual, double expected, double tolerance, const char *message) {
    require(std::abs(actual - expected) <= tolerance, message);
}
template <class F> void rejects(F operation, const char *message) {
    bool rejected = false;
    try {
        operation();
    } catch (const std::exception &) {
        rejected = true;
    }
    require(rejected, message);
}
std::string number(double value) {
    std::ostringstream out;
    out << std::setprecision(17) << value;
    return out.str();
}
double read(const ConsoleResult &result) {
    require(result.success, "coordinate read succeeds through console dispatcher");
    const auto equal = result.text.find('=');
    require(equal != std::string::npos, "single-axis coordinate read contains a numeric value");
    return std::stod(result.text.substr(equal + 1));
}
void chart(double L) {
    const h3::Space h(L);
    for (double u : {-3.0 * L, -.3 * L, -1e-8, 0.0, 1e-8, .7 * L, 3.0 * L})
        for (double v : {-3.0 * L, -.4 * L, 0.0, 1.7 * L, 3.0 * L})
            for (double height : {-.4 * L, 0.0, 2.7, .6 * L}) {
                const auto p = h.from_fermi(u, v, height);
                require(h3::valid(p), "Fermi inverse produces authoritative unit-hyperboloid point");
                const auto coordinates = h.fermi(p);
                near(coordinates[0], u, 2e-10, "ground X round-trips in physical chart metres");
                near(coordinates[1], v, 2e-10, "ground Y round-trips in physical chart metres");
                near(coordinates[2], height, 2e-10, "normal Z round-trips independently of ground chart");
                near(h.dist(p, h.from_fermi(coordinates[0], coordinates[1], coordinates[2])), 0, 2e-8,
                     "native point round-trips through all console coordinates");
                const auto b = h.ground(p);
                near(coordinates[0], L * std::asinh(b.x), 2e-10,
                     "chart agrees with terrain's Fermi X definition");
                near(coordinates[1], L * std::atanh(b.z / b.t), 2e-9,
                     "stable chart agrees with terrain's Fermi Y definition");
            }
    for (double v : {-10.5 * L, 10.5 * L}) {
        const auto p = h.from_fermi(.2 * L, v, .3 * L);
        const auto coordinates = h.fermi(p);
        near(coordinates[1], v, 2e-9, "stable Fermi Y retains precision near finite chart boundary");
        near(h.dist(p, h.from_fermi(coordinates[0], coordinates[1], coordinates[2])), 0, 2e-6,
             "far finite chart point still round-trips as a native point");
    }
    const auto a = h.from_fermi(1.2 * L, 0, 0), b = h.from_fermi(1.2 * L, 1, 0);
    require(h.dist(a, b) > 1.7, "one ground Y chart metre is not a global Cartesian distance");
    const auto normal = h.from_fermi(.3 * L, -.2 * L, 7.5);
    near(h.dist(h.ground(normal), normal), 7.5, 1e-10, "console Z is actual normal metres");
    const double nan = std::numeric_limits<double>::quiet_NaN(),
                 inf = std::numeric_limits<double>::infinity();
    rejects([&] { h.fermi({}); }, "invalid raw point cannot become a console coordinate");
    rejects([&] { h.from_fermi(nan, 0, 0); }, "nonfinite chart X rejects");
    rejects([&] { h.from_fermi(0, inf, 0); }, "nonfinite chart Y rejects");
    rejects([&] { h.from_fermi(0, 0, nan); }, "nonfinite normal Z rejects");
    rejects([&] { h.from_fermi(1e308, 0, 0); }, "huge finite chart input rejects before cosh overflow");
    rejects([&] { h.from_fermi(8 * L, 8 * L, 0); }, "combined ground coordinates respect absolute H3 domain");
    rejects([&] { h.from_fermi(0, 0, 10.01 * L); }, "normal coordinate respects existing native lift bound");
}
void console(const Catalog &catalog, const Terrain &terrain) {
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = world->combat = false;
    world->reinforce_rate = 0;
    const auto &h = terrain.space();
    const auto start = terrain.surface(h3::origin());
    const auto player = world->spawn("core:swordsman", 0, start);
    require(player && world->teleport(player, start) && world->possess(player),
            "coordinate fixture uses a normal possessed native actor");
    auto coordinates = h.fermi(world->inspect(player)->position);
    const double original_z = coordinates[2];
    near(read(execute_console(*world, "player.getpos x")), coordinates[0], 1e-8,
         "getpos x exposes ground metres");
    near(read(execute_console(*world, "player.getpos y")), coordinates[1], 1e-8,
         "getpos y exposes ground metres");
    near(read(execute_console(*world, "player.getpos z")), coordinates[2], 1e-8,
         "getpos z exposes normal height");
    require(execute_console(*world, "getpos", player).text.find("Fermi ground X/Y") != std::string::npos,
            "full coordinate read explains its chart semantics");
    require(execute_console(*world, "PLAYER.SetPos X " + number(coordinates[0] + 1.25)).success,
            "case-insensitive player X edit uses native direct placement");
    coordinates = h.fermi(world->inspect(player)->position);
    near(coordinates[0], 1.25, 2e-8, "horizontal console edit lands at the requested ground X");
    require(execute_console(*world, "setpos y -1 selected", player).success,
            "positional selected target supports ground Y edits");
    const auto p = world->inspect(player)->position;
    coordinates = h.fermi(p);
    near(coordinates[1], -1, 2e-8, "ground Y edit does not edit raw hyperboloid normal component");
    near(h.height(p), original_z, 1e-9, "horizontal edits leave the native normal height untouched");
    near(read(execute_console(*world, "getposraw x", player)), p.x, 1e-10,
         "raw X retains original dimensionless hyperboloid component");
    near(read(execute_console(*world, "getposraw y", player)), p.y, 1e-10,
         "raw Y is explicitly distinct from ground chart Y");
    near(read(execute_console(*world, "getpos t", player)), p.t, 1e-10,
         "legacy getpos t remains a raw diagnostic alias");
    require(execute_console(*world, "getposraw", player).text.find("dimensionless") != std::string::npos,
            "raw four-vector output states its units");
    const auto saved_z = execute_console(*world, "player.getpos z");
    require(execute_console(*world, "player.setpos z " + number(read(saved_z))).success,
            "reported Z has enough precision to restore an exact chart position");
    const auto before_invalid = world->inspect(player)->position;
    for (const char *bad : {"nan", "inf", "1e999", "2oops", "+-2"})
        require(!execute_console(*world, std::string("player.setpos x ") + bad).success,
                "coordinate tokens require finite full numeric consumption");
    require(!execute_console(*world, "player.setpos t 2").success &&
                !execute_console(*world, "player.setpos x 1e308").success &&
                !execute_console(*world, "player.setpos x 1 extra").success,
            "raw writes, domain overflow and trailing arguments reject");
    near(h.dist(before_invalid, world->inspect(player)->position), 0, 1e-10,
         "rejected coordinate edits leave authoritative position unchanged");

    const auto occupied = terrain.surface(h.from_fermi(coordinates[0] + 5, coordinates[1]));
    const auto other = world->spawn("core:swordsman", 1, occupied);
    require(other && world->teleport(other, occupied),
            "coordinate fixture contains an actual occupied destination");
    const auto other_ref = std::to_string(other.ref);
    require(execute_console(*world, "player.setpos x " + number(h.fermi(occupied)[0])).success &&
                execute_console(*world, "player.setpos z " + number(h.height(occupied))).success,
            "setpos can write directly into an occupied position");
    near(h.dist(occupied, world->inspect(player)->position), 0, 1e-8,
         "direct placement does not search for another nearby point");
    require(execute_console(*world, "player.modpos z 1.75").success &&
                execute_console(*world, "player.modpos x -2.5").success,
            "modpos offsets a floating height and a ground axis");
    const auto player_edited = world->inspect(player)->position;
    near(h.height(player_edited), h.height(occupied) + 1.75, 1e-9,
         "relative Z preserves the exact requested floating height");
    near(h.fermi(player_edited)[0], h.fermi(occupied)[0] - 2.5, 1e-9,
         "relative X adds chart metres and leaves height unchanged");
    require(execute_console(*world, other_ref + ".getpos z", player).success &&
                execute_console(*world, "modpos " + other_ref + " y 1", player).success,
            "decimal prefix and target-first positional syntax resolve the live native actor");
    near(h.dist(player_edited, world->inspect(player)->position), 0, 1e-10,
         "another actor's positional edit does not mutate the selected player");
    world->step();
    require(world->inspect(player)->airborne && h.height(world->inspect(player)->position) < h.height(player_edited),
            "after a floating position edit the normal simulation owns falling");
    require(execute_console(*world, "player.setpos x " + number(terrain.playable_radius() + 9)).success &&
                !terrain.legal(world->inspect(player)->position),
            "direct placement also permits a numerically valid position outside the battlefield");
    const auto prop = world->objects().front().handle;
    const auto fortress = world->fortresses()[0].handle;
    require(execute_console(*world, "getpos", prop).success &&
                execute_console(*world, "getposraw", prop).success &&
                !execute_console(*world, "setpos x 0", prop).success &&
                !execute_console(*world, "setpos y 0", fortress).success,
            "general positioned objects expose coordinates and reject actor mobility writes");
    auto stale = player;
    ++stale.generation;
    require(!execute_console(*world, "setpos x 0", stale).success,
            "coordinate writes retain generation-validated selected handles");
    require(!console_suggestions(*world, "player.setpos x").empty() &&
                console_suggestions(*world, "player.modpos z ").empty() &&
                execute_console(*world, "help setpos").text.find("Ignores terrain") != std::string::npos,
            "coordinate completion and help distinguish direct writes, axes and numbers");

    const auto &castle = world->fortresses()[0].body;
    const auto foundation = h.offset(castle.position, 0, 0, 3.5, castle.yaw);
    require(world->teleport(player, foundation) && world->supported(world->inspect(player)->position, .58),
            "native coordinate fixture stands on actual curved castle foundation");
    auto old = h.fermi(world->inspect(player)->position);
    require(execute_console(*world, "player.setpos x " + number(old[0] + .65)).success,
            "horizontal editing near an actual curved foundation is permitted");
    near(h.fermi(world->inspect(player)->position)[0], old[0] + .65, 2e-8,
         "direct edit preserves requested ground coordinate");
    const auto hall = h.offset(castle.position, 0, 3.6 * castle.scale, -3.7 * castle.scale, castle.yaw);
    require(world->teleport(player, hall), "coordinate fixture reaches real supported upper hall");
    old = h.fermi(world->inspect(player)->position);
    require(execute_console(*world, "player.setpos x " + number(old[0] + .6)).success,
            "upper-storey X edit uses exact chart coordinates");
    const auto moved = world->inspect(player)->position;
    near(h.height(moved), old[2], 1e-9, "upper-storey edit leaves the requested height as written");
    auto floors = structure_supports(castle, h, moved);
    if (const auto &layout = terrain.recipe().keep_cellar)
        for (const auto &object : world->objects())
            if (object.faction == castle.faction && object.base == layout->cellar_visual) {
                const auto foundation_floors = structure_supports(object, h, moved);
                floors.insert(floors.end(), foundation_floors.begin(), foundation_floors.end());
            }
    const auto lower = std::find_if(floors.begin(), floors.end(), [&](h3::Vec floor) {
        return h.height(floor) < h.height(moved) - 3 && world->position_clear(floor, .58, player);
    });
    require(lower != floors.end(), "same normal ray contains a clear lower storey and the upper hall");
    require(execute_console(*world, "player.setpos z " + number(h.height(*lower))).success &&
                h.height(world->inspect(player)->position) < h.height(moved) - 3,
            "explicit Z can choose another actual clear supported storey");
    const auto final = world->inspect(player)->position;
    const auto distance = execute_console(*world, "getdistance " + other_ref);
    require(distance.success && distance.text.find("Ambient H3") != std::string::npos,
            "distance command continues to use native ambient H3 metres");
    near(h.dist(final, world->inspect(player)->position), 0, 1e-10,
         "coordinate and distance reads never move actors");
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        for (double L : {8.0, 48.0, 160.0})
            chart(L);
        const std::filesystem::path root = argv[1];
        const auto catalog = load_catalog(root / "assets", root / "user");
        Terrain terrain(catalog.maps[0], 8147);
        console(catalog, terrain);
        std::cout << "PASS coordinates (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL coordinates: " << e.what() << '\n';
        return 1;
    }
}
