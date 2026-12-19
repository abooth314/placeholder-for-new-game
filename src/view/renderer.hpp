#pragma once
#include "sim/world.hpp"
#include "view/camera.hpp"
#include "view/quality.hpp"
#include "view/weather.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
namespace curved {
class MotionHistory;
struct SkeletonPose;
struct ActorPoseOverride {
    Handle actor;
    const SkeletonPose *pose;
};
struct SceneVisual {
    std::string_view recipe;
    h3::Vec point;
    double yaw;
    std::array<float, 3> tint;
};
struct RenderStats {
    unsigned draw_calls = 0, triangles = 0, visible_actors = 0, models = 0, buffers = 0, textures = 0;
    unsigned grass_tufts = 0, visible_grass_tufts = 0;
    unsigned terrain_triangles_total = 0, terrain_triangles_submitted = 0, terrain_draw_ranges = 0;
    unsigned terrain_chunk_triangles = 0;
    unsigned loading_frames = 0;
    int scene_width = 0, scene_height = 0;
    unsigned simplified_actors = 0, precipitation_triangles = 0;
    std::array<unsigned, 3> scenery_lod_instances{};
    unsigned scenery_triangles_full = 0, scenery_triangles_submitted = 0, scenery_lod_switches = 0;
    bool scenery_lod_enabled = true;
    bool mesh_indexing_enabled = true;
    std::size_t mesh_vertices = 0, mesh_indices = 0;
    std::size_t mesh_bytes = 0, instance_bytes = 0;
    double submit_ms = 0;
    double terrain_ms = 0, props_ms = 0, actors_ms = 0, effects_ms = 0, batches_ms = 0, weather_ms = 0;
    double gpu_ms = 0;
    std::uint64_t gpu_samples = 0;
    std::uint64_t terrain_rebases = 0;
    std::uint64_t terrain_uploads = 0, terrain_camera_updates = 0;
    std::uint64_t terrain_visibility_updates = 0;
    bool gpu_terrain_rebase = false;
    std::string terrain_rebase_note;
    std::string gpu, version;
};
class Renderer {
  public:
    Renderer(const Catalog &catalog, const Terrain &terrain, bool cpu_terrain_rebase = false,
             std::span<const PropPlacement> props = {}, const std::function<void()> &loading = {});
    ~Renderer();
    void set_terrain(const Terrain &terrain, std::span<const PropPlacement> props = {},
                     const std::function<void()> &loading = {});
    void set_weather(Weather weather);
    void set_terrain_cut(std::optional<double> normal_height);
    void draw(const World &world, const Camera &camera, int width, int height, const SceneQuality &quality = {},
              Handle hidden = {}, const MotionHistory *motion = nullptr, double alpha = 1,
              bool first_person_equipment = false, std::span<const ActorPoseOverride> poses = {},
              int viewer_team = -1, std::span<const SceneVisual> scene_visuals = {});
    static void screenshot(const std::filesystem::path &path, int width, int height);
    unsigned atlas_texture() const;
    const RenderStats &stats() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace curved
