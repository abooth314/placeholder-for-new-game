#include "app/runtime.hpp"
#include "ui/character_hud.hpp"
#include "view/renderer.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <stdexcept>

using namespace curved;
namespace {
double bed(double x, double z) { return -4.5 + 6.5 * std::clamp((std::hypot(x, z) - 12.) / 10., 0., 1.); }
double trail(double, double) { return 0; }
double surface(double, double) { return 1.5; }
double region(double, double) { return 1; }
}
int main(int argc, char **argv) {
    try {
        if (argc != 3) throw std::runtime_error("Expected repository root and evidence directory");
        const std::filesystem::path root = argv[1], output = argv[2];
        std::filesystem::create_directories(output);
        const auto catalog = load_catalog(root / "assets", root / "user");
        auto recipe = catalog.maps.front();
        recipe.id = "test:water-presentation"; recipe.radius = 68; recipe.area_scale = 1;
        recipe.relief = 0; recipe.rivers = 1; recipe.water_level = 1.5;
        recipe.rolling_hills = recipe.crypt = false; recipe.keep_cellar.reset(); recipe.buildings.clear();
        TerrainLayout layout; layout.height = bed; layout.trail = trail;
        layout.water_elevation = surface; layout.water_region = region;
        for (int i = 0; i < 5; ++i) {
            const double angle = i * 1.2566370614;
            layout.homes.push_back({48 * std::cos(angle), 48 * std::sin(angle)});
        }
        recipe.layout = layout;
        Terrain terrain(recipe, 7401); const auto &space = terrain.space();
        World world(catalog, terrain, false, 160, std::span<const PropPlacement>{}, false);
        world.ai = world.combat = false; world.reinforce_rate = 0;
        const auto body = world.spawn("core:swordsman", 0, terrain.surface(space.from_fermi(27, 0, 0)));
        if (!body || !world.possess(body) || !world.relocate_actor(body, space.from_fermi(0, 0, -2.5)))
            throw std::runtime_error("Could not position native water render body");
        for (int i = 0; i < 2; ++i) {
            const auto other = world.spawn(i ? "core:archer" : "core:swordsman", i + 1);
            if (other) world.relocate_actor(other, space.from_fermi(i ? 3 : -2, 5 + i * 4, -2.5));
        }
        AppRuntime runtime;
        RuntimeOptions options; options.width = 1280; options.height = 800;
        options.hidden = options.silent_audio = true; options.fullscreen = false;
        runtime.initialize(options, root / "assets");
        runtime.set_presentation({}, true, true);
        Renderer renderer(catalog, terrain, false, {});
        Input input;
        std::ofstream receipt(output / "water-render-receipt.txt");
        for (int scenario = 0; scenario < 5; ++scenario) {
            const bool surfaced_body = scenario == 3;
            world.relocate_actor(body, space.from_fermi(0, 0, surfaced_body ? -.03 : -2.5));
            auto *actor = const_cast<Actor *>(world.inspect(body));
            actor->water.breath.remaining = scenario == 1 ? 0 : 45;
            SceneQuality quality;
            if (scenario == 4) quality.effects = Detail::Low;
            int width = 1280, height = 800;
            for (int frame = 0; frame < 32; ++frame) {
                SDL_Event event; while (runtime.poll(event)) {}
                world.step(); actor = const_cast<Actor *>(world.inspect(body));
                if (!actor) throw std::runtime_error("Native render swimmer died unexpectedly");
                Camera camera;
                camera.space = space;
                camera.position = space.lift(space.ground(actor->position), scenario == 2 ? 4.2 : space.height(actor->position) + 1.65);
                const auto axes = space.frame(camera.position);
                const double pitch = scenario == 2 ? -.3 : .06;
                camera.right = axes.east;
                camera.up = axes.up * std::cos(pitch) - axes.north * std::sin(pitch);
                camera.forward = axes.north * std::cos(pitch) + axes.up * std::sin(pitch);
                SDL_GetWindowSizeInPixels(runtime.window(), &width, &height);
                camera.aspect = double(width) / height;
                runtime.new_frame(); ImGui::NewFrame();
                renderer.draw(world, camera, width, height, quality, body, nullptr, 1, true);
                draw_character_hud(world, body, input, runtime.icons, false, false);
                ImGui::Render(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                if (frame == 31) {
                    const char *names[]{"underwater", "drowning", "dry-camera-wet-body", "breath-recovery", "reduced-effects"};
                    Renderer::screenshot(output / (std::string(names[scenario]) + ".bmp"), width, height);
                    receipt << names[scenario] << ": mouth_wet=" << actor->water.mouth_wet
                            << " breath=" << actor->water.breath.remaining << " health=" << actor->values.health() << '\n';
                }
                runtime.swap();
            }
            if (scenario == 2 && !actor->water.mouth_wet) throw std::runtime_error("Camera position changed native breathing");
            if (scenario == 3 && (actor->water.mouth_wet || actor->water.breath.remaining >= 180 || actor->water.breath.remaining <= 45))
                throw std::runtime_error("Native HUD recovery scenario did not retain partial breath");
        }
        std::cout << "PASS five native water/HUD render scenarios\n";
        return 0;
    } catch (const std::exception &e) { std::cerr << "FAIL water presentation: " << e.what() << '\n'; return 1; }
}
