#pragma once
#include "world/terrain.hpp"
#include <optional>
#include <span>

namespace curved::coppermere {
inline constexpr double main_water_level = -.005406856;

struct WaterBody {
    const char *name, *reference;
    double level, maximum_depth;
    std::array<double, 2> deep_probe;
    std::array<double, 4> bounds;
    bool exposed;
};

struct WaterSample {
    unsigned body = 0;
    double level = main_water_level, bed = 0, blend = 0;
};

// Survey east/north are authoring coordinates. Bed and water elevations are
// physical normal heights. No movement outcome is selected by this module.
std::optional<WaterSample> survey_water(double east, double north);
double water_bed(double east, double north, double existing_height);
double dry_bank_grade(double east, double north, double existing_height);
double water_detail(double native_east, double north);
double water_detail_with_profile(double native_east, double north, double steep_span, double bank_span,
                                  double seam_span, double seam_fraction);
// Observer experiment geometry in source-cell fractions, not physical distance
// or a gameplay feature. Zero lies on a cell edge or centre-fan seam.
double water_source_fan_seam_fraction(double native_east, double north);
double water_region(double native_east, double north);
double water_elevation(double native_east, double north);
std::span<const WaterBody> water_bodies();
std::vector<LiquidTriangle> water_surfaces(const h3::Space &space);
std::array<double, 2> source_to_survey(double north, double west);
} // namespace curved::coppermere
