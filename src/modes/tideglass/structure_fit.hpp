#pragma once
namespace curved::tideglass {
// Physical authoring heights from build-70783 large horizontal interior faces.
// These are geometry fits, independent of current live access/queue rules.
inline constexpr double house_a_floor = 0.8979984283447265;
inline constexpr double house_e_floor = 1.5843133163452148;
inline constexpr double house_c_floor = 1.3726787853240967;
inline constexpr double hall_floor = 1.3835470104217529;
inline constexpr double compound_house_floor = 0.8987130546569824;
inline constexpr double house_gallery_rise = 6.588991670608521;
// Occupied low rooms, distinct from the much wider swept roof envelopes.
// The small-house door planes are about 4.79 / 5.89 m forward of their roots.
inline constexpr double house_a_width = 10.4;
inline constexpr double house_a_depth = 10.1;
inline constexpr double house_e_width = 10.2;
inline constexpr double house_e_depth = 12.2;
inline constexpr double house_c_width = 13.4;
inline constexpr double house_c_depth = 13.5;
// House C's low room is smaller than its projecting roof/bay envelope.
// Z is native forward (-client local Y); the source placement stays fixed.
inline constexpr double house_c_body_z = 1.2;
inline constexpr double house_stair_x = 5.0;
inline constexpr double house_stair_head_z = 7.2;
inline constexpr double house_stair_top_z = -4.1;
inline constexpr double house_gallery_z = -4.8;
inline constexpr double house_rear_floor = 4.4;
inline constexpr double house_rear_stair_head_z = -3.4;
inline constexpr double house_rear_stair_foot_z = -9.3;
inline constexpr double mine_house_floor = 4.68;
// Native stair apron joins the surveyed terrain; the source floor stays fixed.
inline constexpr double mine_house_stair_foot = .80;
}
