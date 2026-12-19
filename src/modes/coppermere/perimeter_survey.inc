// Original 2.5.6.69546 ADT fans, resampled in the existing L=256 Fermi authoring chart.
// Only the outer terrain band consumes this table. Decimetre normal heights.
constexpr double outer_west = -474, outer_south = -303, outer_spacing = 3;
constexpr int outer_columns = 307, outer_rows = 203;
const LandscapeTable<std::array<std::int16_t,outer_columns>,203> outer_heights{"coppermere/perimeter_survey/outer_heights"};
