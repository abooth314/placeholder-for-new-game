#pragma once
#include "math/hyperbolic.hpp"
#include "view/quality.hpp"
#include <array>
#include <span>
#include <vector>

namespace curved {

enum class Weather { Clear, Snow, Rain };

class World;
class Terrain;
struct Camera;

struct WeatherVertex {
    std::array<float, 4> clip;
    std::array<float, 3> shape; // Across, along, opacity.
};
struct WeatherParticle {
    h3::Vec position;
    double ceiling;
    std::array<WeatherVertex, 6> vertices;
};

void weather_candidates(const Terrain &terrain, const Camera &camera, double time, Weather weather, int width,
                        int height, Detail detail, std::vector<WeatherParticle> &particles);
void shelter_weather(const World &world, std::span<const WeatherParticle> particles,
                     std::vector<WeatherVertex> &vertices);
void sample_weather(const World &world, const Camera &camera, double time, Weather weather, int width,
                    int height, bool detailed, std::vector<WeatherVertex> &vertices);

} // namespace curved
