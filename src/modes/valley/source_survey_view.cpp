#include "modes/valley/source_survey_view.hpp"
#include "modes/valley/source_survey.hpp"
#include "app/runtime.hpp"
#include "content/catalog.hpp"
#include "sim/world.hpp"
#include "view/camera.hpp"
#include "view/renderer.hpp"
#include <array>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace curved::valley {
void capture_source_survey(const Catalog &catalog, const std::filesystem::path &assets,
                           const std::filesystem::path &output) {
    constexpr int width = 1280, height = 720;
    constexpr double source_origin_x = -324.235, source_origin_y = -250.;
    struct View { const char *name; double x_north, y_west, yaw; };
    constexpr std::array views{
        View{"source-north-base.bmp", 693.095, -19.197, .25},
        View{"source-middle.bmp", -202.695, -112.569, .25},
        View{"source-south-base.bmp", -1369.010, -225.370, .25}};

    std::filesystem::create_directories(output);
    AppRuntime runtime;
    RuntimeOptions options;
    options.width = width;
    options.height = height;
    options.hidden = true;
    options.silent_audio = true;
    runtime.initialize(options, assets);

    const Terrain terrain(source_survey_recipe(catalog.landscape_content), 720083, source_survey_curvature);
    const auto &space = terrain.space();
    const std::array<PropPlacement, 0> props{};
    World world(catalog, terrain, false, 4, std::span<const PropPlacement>(props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    Renderer renderer(catalog, terrain, false, std::span<const PropPlacement>(props));
    renderer.set_weather(Weather::Snow);
    nlohmann::json frames = nlohmann::json::array();
    for (const auto &view : views) {
        const double east = source_origin_y - view.y_west;
        const double north = view.x_north - source_origin_x;
        const auto ground = terrain.surface(space.from_fermi(east, north));
        CameraRig camera;
        camera.focus(space.offset(ground, 0., 4., 0.), 190.);
        camera.yaw = view.yaw;
        camera.pitch = .85;
        camera.far_distance = 1200.;
        runtime.new_frame();
        ImGui::NewFrame();
        renderer.draw(world, camera.view(space, double(width) / height), width, height);
        ImGui::EndFrame();
        Renderer::screenshot(output / view.name, width, height);
        runtime.swap();
        frames.push_back({{"file", view.name}, {"source_x_north", view.x_north},
                          {"source_y_west", view.y_west}, {"fermi_east", east},
                          {"fermi_north", north}, {"camera_distance", 190.},
                          {"camera_yaw", view.yaw}, {"camera_pitch", .85}});
    }
    const nlohmann::json receipt{
        {"diagnostic", "valley source survey; not active battlefield"},
        {"source_build", "2.5.6.69546 map30"},
        {"source_origin_x_north", source_origin_x}, {"source_origin_y_west", source_origin_y},
        {"curvature_radius", source_survey_curvature}, {"seed", 720083},
        {"source_crop_x_north", {-1750., -1750. + (25. / 6.) * 697.}},
        {"source_crop_east", {-150., -150. + (25. / 6.) * 229.}},
        {"limitations", "Ground-only sampled heightfield; source terrain holes and underground supports remain unresolved. No structures, roads, actors or live collision evidence."},
        {"frames", frames}};
    std::ofstream file(output / "source-survey-frames.json");
    if (!file) throw std::runtime_error("Could not write source survey frame receipt");
    file << receipt.dump(2) << '\n';
    if (!file) throw std::runtime_error("Could not finish source survey frame receipt");
}
}
