#include "modes/valley/source_hall_view.hpp"
#include "modes/valley/source_bridge.hpp"
#include "modes/valley/source_towers.hpp"
#include "modes/valley/source_north.hpp"
#include "modes/valley/source_south.hpp"
#include "app/runtime.hpp"
#include "content/catalog.hpp"
#include "sim/world.hpp"
#include "view/camera.hpp"
#include "view/renderer.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <span>
#include <stdexcept>

namespace curved::valley {
namespace {
constexpr int width = 1280, height = 720;
Camera aim_at(const h3::Space &space, h3::Vec eye, h3::Vec target) {
    const auto frame = space.frame(eye);
    const auto tangent = space.log(eye, target);
    const double east = space.dot(tangent, frame.east);
    const double north = space.dot(tangent, frame.north);
    const double up = space.dot(tangent, frame.up);
    CameraRig rig;
    rig.target = eye;
    rig.first_person = true;
    // CameraRig first-person forward is negative its horizontal yaw axis.
    rig.yaw = std::atan2(-east, -north);
    rig.pitch = std::atan2(up, std::hypot(east, north));
    rig.far_distance = 1000.;
    return rig.view(space, double(width) / height);
}
void capture_pair(AppRuntime &runtime, const Catalog &catalog, const Terrain &terrain,
                  const std::vector<PropPlacement> &props, const std::filesystem::path &output,
                  const char *exterior, const char *interior, h3::Vec eye1, h3::Vec target1,
                  h3::Vec eye2, h3::Vec target2) {
    const std::span<const PropPlacement> placements(props);
    World world(catalog, terrain, false, 4, placements, false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    Renderer renderer(catalog, terrain, false, placements);
    // Match Valley's winter presentation while inspecting the source terrain.
    renderer.set_weather(Weather::Snow);
    const auto draw = [&](const char *name, h3::Vec eye, h3::Vec target) {
        const auto camera = aim_at(terrain.space(), eye, target);
        runtime.new_frame();
        ImGui::NewFrame();
        renderer.draw(world, camera, width, height);
        ImGui::EndFrame();
        Renderer::screenshot(output / name, width, height);
        runtime.swap();
    };
    draw(exterior, eye1, target1);
    draw(interior, eye2, target2);
}
}
void capture_source_halls(const Catalog &catalog, const std::filesystem::path &assets,
                          const std::filesystem::path &output) {
    std::filesystem::create_directories(output);
    AppRuntime runtime;
    RuntimeOptions options;
    options.width = width;
    options.height = height;
    options.hidden = true;
    options.silent_audio = true;
    runtime.initialize(options, assets);
    {
        const SourceNorthSlice north(catalog.landscape_content);
        capture_pair(runtime, catalog, north.terrain, north.props, output,
                     "source-north-hall-exterior.bmp", "source-north-hall-interior.bmp",
                     north.local(75., 54., 110.), north.local(0., 14., 0.),
                     north.local(0., 2.2, 12.), north.local(0., 4., -10.));
    }
    {
        const SourceSouth south(catalog.landscape_content);
        capture_pair(runtime, catalog, south.terrain, south.props, output,
                     "source-south-hall-exterior.bmp", "source-south-hall-interior.bmp",
                     south.hall_point(75., 54., 110.), south.hall_point(0., 14., 0.),
                     south.hall_point(0., 2.2, 12.), south.hall_point(0., 4., -10.));
    }
    {
        const SourceBridgeSlice bridge(catalog.landscape_content);
        const auto &space = bridge.terrain.space();
        const auto eye = space.offset(bridge.deck(-46.), 0., 1.7, 0.);
        const auto target = space.offset(bridge.deck(42.), 0., 1.7, 0.);
        capture_pair(runtime, catalog, bridge.terrain, bridge.props, output,
                     "source-bridge-exterior.bmp", "source-bridge-deck.bmp",
                     bridge.local(135., 95., 55.), bridge.local(0., -10., 0.), eye, target);
    }
    {
        const SourceTowers towers(catalog.landscape_content);
        // West tower (index 0): camera and lookout positions are physical
        // offsets from its source-derived native frame.
        capture_pair(runtime, catalog, towers.terrain, towers.props, output,
                     "source-west-tower-exterior.bmp", "source-west-tower-lookout.bmp",
                     towers.local(0, 40., 30., 45.), towers.local(0, 0., 15., 0.),
                     towers.local(0, 7., 23.5, 8.), towers.local(0, 7., 23.5, -20.));
    }
    const nlohmann::json receipt{
        {"diagnostic", "isolated source structure fixtures; not the active battlefield"},
        {"source_build", "2.5.6.69546 map30"},
        {"north_floor_centroid_source_x_y_z", {709.026, -14.511, 50.621}},
        {"south_floor_centroid_source_x_y_z", {-1367.225653, -228.435648, 99.369557}},
        {"bridge_pivot_source_x_y_z", {627.98307, -211.07943, 37.90369}},
        {"west_tower_pivot_source_x_y_z", {-1297.74544, -266.70052, 92.35382}},
        {"east_tower_pivot_source_x_y_z", {-1302.72201, -316.77279, 92.06971}},
        {"images", {"source-north-hall-exterior.bmp", "source-north-hall-interior.bmp",
                    "source-south-hall-exterior.bmp", "source-south-hall-interior.bmp",
                    "source-bridge-exterior.bmp", "source-bridge-deck.bmp",
                    "source-west-tower-exterior.bmp", "source-west-tower-lookout.bmp"}},
        {"limitations", "Local terrain pads, bridge deck and approach grading are adaptations; the tower entrance orientation is provisional. Fixtures omit actors, other structures, authentic roads and source-hole reconstruction; images do not verify movement or collision."}};
    std::ofstream file(output / "source-hall-frames.json");
    if (!file) throw std::runtime_error("Could not write source hall frame receipt");
    file << receipt.dump(2) << '\n';
    if (!file) throw std::runtime_error("Could not finish source hall frame receipt");
}
}
