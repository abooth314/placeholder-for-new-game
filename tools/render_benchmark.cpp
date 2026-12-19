#include "view/renderer.hpp"
#include "world/landscape_data.hpp"
#ifdef CURVED_HAS_COPPERMERE
#include "modes/coppermere/battlefield.hpp"
#endif
#ifdef CURVED_HAS_TIDEGLASS
#include "modes/tideglass/battlefield.hpp"
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <nlohmann/json.hpp>
#include <numeric>
#include <numbers>
#include <stdexcept>

namespace {
using namespace curved;
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;

Json distribution(std::vector<double> values) {
    if (values.empty()) return nullptr;
    const double mean = std::accumulate(values.begin(), values.end(), 0.) / values.size();
    std::ranges::sort(values);
    return {{"samples", values.size()}, {"mean", mean}, {"p50", values[(values.size() - 1) / 2]},
            {"p95", values[(values.size() - 1) * 95 / 100]}, {"p99", values[(values.size() - 1) * 99 / 100]}};
}

void run(const fs::path &root, const fs::path &assets, const fs::path &output, std::string_view scene,
         std::string_view view, unsigned frames, bool moving) {
    const bool core_scene = scene == "sandbox" || scene == "flat" || scene == "sphere";
    const auto pack = core_scene ? fs::path{} : assets / scene;
    const auto scenario = scene == "coppermere" ? "coppermere:field" : scene == "tideglass" ? "tideglass:reach" : "";
    const auto catalog = load_catalog(assets, {}, pack, scenario);
    LandscapeEvaluation evaluation(catalog.landscape_content);
    std::unique_ptr<Terrain> sandbox;
    const Terrain *terrain = nullptr;
    std::vector<PropPlacement> props;
    h3::Vec focus{};
#ifdef CURVED_HAS_COPPERMERE
    std::unique_ptr<coppermere::Battlefield> field;
    if (scene == "coppermere") {
        field = std::make_unique<coppermere::Battlefield>(catalog);
        terrain = &field->terrain;
        props = field->props;
        focus = field->objectives[coppermere::forge].flag;
    }
#endif
#ifdef CURVED_HAS_TIDEGLASS
    std::unique_ptr<tideglass::Battlefield> gilneas;
    if (scene == "tideglass") {
        gilneas = std::make_unique<tideglass::Battlefield>(catalog);
        terrain = &gilneas->terrain;
        props = gilneas->props;
        focus = gilneas->posts[1].point;
    }
#endif
    if (core_scene) {
        auto recipe = catalog.maps.front();
        if (scene == "flat") recipe.geometry = h3::Geometry::Flat;
        if (scene == "sphere") {
            recipe.geometry = h3::Geometry::Spherical;
            recipe.curvature_radius = 48;
            recipe.radius = 48;
            recipe.area_scale = 1;
            recipe.closed_ground = true;
        }
        sandbox = std::make_unique<Terrain>(std::move(recipe), 8147, 48);
        terrain = sandbox.get();
        focus = terrain->surface(h3::origin());
    }
    if (!terrain) throw std::runtime_error("Scene is not available in this build");
    const auto placements = core_scene ? std::optional<std::span<const PropPlacement>>{} :
                                                std::optional<std::span<const PropPlacement>>{props};
    auto world = std::make_unique<World>(catalog, *terrain, false, 160, placements);
    world->ai = false;
    world->reinforce_rate = 0;
    const auto digest = world->digest();

    CameraRig rig;
    rig.map_radius = terrain->playable_radius();
    rig.far_distance = std::max(280., terrain->playable_radius() * 2.);
    rig.reflected_chart = scene == "coppermere" || scene == "tideglass";
    rig.focus(focus, view == "wide" ? 130. : view == "ground" ? 5. : 38.);
    rig.pitch = view == "ground" ? .12 : view == "wide" ? .85 : .52;
    rig.yaw = core_scene ? .35 : -1.6;
#ifdef CURVED_HAS_TIDEGLASS
    if (gilneas) {
        const auto &space = terrain->space();
        if (view == "ground") {
            const auto from = gilneas->ground(tideglass::from_source(990., 950.));
            const auto toward = gilneas->ground(tideglass::from_source(960.6, 977.7));
            rig.focus(space.offset(from, 0, 1.64, 0));
            rig.first_person = true;
            rig.yaw = gilneas->heading(from, toward) + std::numbers::pi;
            rig.pitch = -.10;
        } else if (view == "wide") {
            rig.focus(gilneas->ground({-5, 55}), 415);
            rig.yaw = std::numbers::pi;
            rig.pitch = 1.54;
        } else {
            rig.focus(space.offset(focus, 0, 1.15, 0), 76);
            rig.yaw = -.7;
            rig.pitch = .56;
        }
    }
#endif
    const double initial_yaw = rig.yaw;
    int width = 0, height = 0;
    auto *window = SDL_CreateWindow("Hidden renderer benchmark", 1440, 900, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!window) throw std::runtime_error(SDL_GetError());
    const auto context = SDL_GL_CreateContext(window);
    if (!context) throw std::runtime_error(SDL_GetError());
    SDL_GL_SetSwapInterval(0);
    SDL_GetWindowSizeInPixels(window, &width, &height);
    {
        Renderer renderer(catalog, *terrain, false, props);
        const SceneQuality quality{};
        std::vector<double> cpu, gpu, triangles, terrain_triangles, terrain_ranges, draws, props_cpu, batches_cpu, frame_ms;
        std::vector<double> full_scenery, submitted_scenery, lod_switches;
        std::array<std::vector<double>, 3> lod_instances;
        std::uint64_t gpu_samples = 0;
        const unsigned warmup = 24;
        for (unsigned frame = 0; frame < frames + warmup; ++frame) {
            SDL_PumpEvents();
            rig.yaw = initial_yaw + (moving ? .3 * std::sin((frame > warmup ? frame - warmup : 0) * .013) : 0.);
            const auto camera = rig.view(terrain->space(), double(width) / height);
            const auto start = Clock::now();
            renderer.draw(*world, camera, width, height, quality);
            const auto end = Clock::now();
            // Hidden-window swaps need not throttle GPU submission. Complete
            // each frame so asynchronous queries have a representative sample
            // per frame instead of measuring a growing driver command queue.
            glFinish();
            if (frame >= warmup) {
                const auto &stats = renderer.stats();
                cpu.push_back(std::chrono::duration<double, std::milli>(end - start).count());
                if (stats.gpu_samples != gpu_samples) gpu.push_back(stats.gpu_ms);
                triangles.push_back(stats.triangles);
                terrain_triangles.push_back(stats.terrain_triangles_submitted);
                terrain_ranges.push_back(stats.terrain_draw_ranges);
                draws.push_back(stats.draw_calls);
                props_cpu.push_back(stats.props_ms);
                batches_cpu.push_back(stats.batches_ms);
                frame_ms.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
                full_scenery.push_back(stats.scenery_triangles_full);
                submitted_scenery.push_back(stats.scenery_triangles_submitted);
                lod_switches.push_back(stats.scenery_lod_switches);
                for (unsigned level = 0; level < lod_instances.size(); ++level)
                    lod_instances[level].push_back(stats.scenery_lod_instances[level]);
            }
            gpu_samples = renderer.stats().gpu_samples;
            if (frame == frames + warmup - 1) Renderer::screenshot(output / "frame.bmp", width, height);
            SDL_GL_SwapWindow(window);
        }
        glFinish();
        if (glGetError() != GL_NO_ERROR) throw std::runtime_error("OpenGL error in benchmark");
        if (world->digest() != digest) throw std::runtime_error("Rendering changed the native world");
        const auto &stats = renderer.stats();
        Json result{{"schema", 1}, {"scene", scene}, {"view", view}, {"moving_camera", moving},
                    {"frames", frames}, {"resolution", {width, height}}, {"gpu", stats.gpu},
                    {"catalog_fingerprint", catalog.fingerprint}, {"world_digest", std::to_string(digest)},
                    {"simulation_ticks", world->stats().ticks}, {"cpu_submit_ms", distribution(cpu)},
                    {"completed_frame_ms", distribution(frame_ms)},
                    {"gpu_scene_ms", distribution(gpu)}, {"triangles", distribution(triangles)},
                    {"terrain_triangles", distribution(terrain_triangles)}, {"draw_calls", distribution(draws)},
                    {"terrain_total_triangles", stats.terrain_triangles_total},
                    {"terrain_chunk_triangles", stats.terrain_chunk_triangles}, {"terrain_draw_ranges", distribution(terrain_ranges)},
                    {"terrain_visibility_updates", stats.terrain_visibility_updates},
                    {"props_cpu_ms", distribution(props_cpu)}, {"batches_cpu_ms", distribution(batches_cpu)},
                    {"mesh_bytes", stats.mesh_bytes}, {"instance_bytes", stats.instance_bytes},
                    {"mesh_indexing", {{"enabled", stats.mesh_indexing_enabled},
                        {"vertices", stats.mesh_vertices}, {"indices", stats.mesh_indices}}},
                    {"scenery_lod", {{"enabled", stats.scenery_lod_enabled},
                        {"instances", {distribution(lod_instances[0]), distribution(lod_instances[1]), distribution(lod_instances[2])}},
                        {"full_triangles", distribution(full_scenery)}, {"submitted_triangles", distribution(submitted_scenery)},
                        {"switches", distribution(lod_switches)}}},
                    {"hidden_window", true}, {"audio_device_opened", false}, {"success", true}};
        std::ofstream(output / "receipt.json") << result.dump(2) << '\n';
        std::cout << result.dump(2) << '\n';
    }
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    (void)root;
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc < 6 || argc > 8)
            throw std::runtime_error("Expected repository, installed assets, output, sandbox|flat|sphere|coppermere|tideglass, overview|ground|wide, [frames], [moving]");
        if (std::string_view(argv[4]) != "sandbox" && std::string_view(argv[4]) != "flat" && std::string_view(argv[4]) != "sphere" &&
            std::string_view(argv[4]) != "coppermere" && std::string_view(argv[4]) != "tideglass")
            throw std::runtime_error("Unknown scene");
        if (std::string_view(argv[5]) != "overview" && std::string_view(argv[5]) != "ground" && std::string_view(argv[5]) != "wide")
            throw std::runtime_error("Unknown camera view");
        const auto root = fs::absolute(argv[1]).lexically_normal(), output = fs::absolute(argv[3]).lexically_normal();
        if (!output.generic_string().starts_with((root / "out").generic_string() + '/'))
            throw std::runtime_error("Evidence must stay inside this project's out directory");
        const unsigned frames = argc >= 7 ? static_cast<unsigned>(std::stoul(argv[6])) : 240;
        if (frames < 16 || frames > 3600) throw std::runtime_error("Frame count must be in [16,3600]");
        fs::create_directories(output);
        if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        run(root, fs::absolute(argv[2]), output, argv[4], argv[5], frames, argc == 8 && std::string_view(argv[7]) == "moving");
        SDL_Quit();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Renderer benchmark failed: " << error.what() << '\n';
        SDL_Quit();
        return 1;
    }
}
