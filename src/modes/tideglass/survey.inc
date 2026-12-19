// Generated numeric terrain/water controls. See survey.json; no client mesh.
namespace survey {
inline constexpr int columns=220, rows=235;
inline constexpr double west=-333.000000000, south=-275.400000000, spacing=3.000000000;
inline const LandscapeTable<std::array<std::int16_t,columns>,235> heights{"tideglass/survey/heights"};
inline const LandscapeTable<std::array<std::int16_t,columns>,235> height_centers{"tideglass/survey/height_centers"};
inline const LandscapeTable<std::array<std::uint8_t,columns>,235> water_regions{"tideglass/survey/water_regions"};
inline const LandscapeTable<std::array<std::array<std::int16_t,4>,columns>,235> water_corners{"tideglass/survey/water_corners"};
} // namespace survey
