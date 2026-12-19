// Generated numeric authoring controls by author_survey.py. No source mesh topology.
namespace survey {
struct Wall { Point a, b; };
struct Liquid { double east, north, height, width; int kind; };
inline void landscape_validate_record(const Liquid &v) {
    if(v.width<=0||v.width>32||(v.kind!=5&&v.kind!=7)||std::abs(v.east)>2048||std::abs(v.north)>2048)
        throw std::runtime_error("Invalid bounded Cinderlock liquid control");
}
inline constexpr int nx=201, ny=183;
inline constexpr double x0=460.0, y0=-24.0, step=4.0;
inline const LandscapeTable<float,36783> floor_z{"cinderlock/survey/floor_z"};
inline const LandscapeTable<unsigned char,36783> floor_mask{"cinderlock/survey/floor_mask"};
inline const LandscapeTable<float,36783> ceiling_z{"cinderlock/survey/ceiling_z"};
inline const LandscapeTable<Point,14> north_stem{"cinderlock/survey/north_stem"};
inline const LandscapeTable<Point,24> north_west{"cinderlock/survey/north_west"};
inline const LandscapeTable<Point,40> north_east{"cinderlock/survey/north_east"};
inline const LandscapeTable<Point,10> east_stem{"cinderlock/survey/east_stem"};
inline const LandscapeTable<Point,15> east_south{"cinderlock/survey/east_south"};
inline const LandscapeTable<Point,33> east_north{"cinderlock/survey/east_north"};
inline const LandscapeTable<Point,26> south{"cinderlock/survey/south"};
inline const LandscapeTable<Point,56> overhead_0{"cinderlock/survey/overhead_0"};
inline const LandscapeTable<Point,39> overhead_1{"cinderlock/survey/overhead_1"};
inline const LandscapeTable<Point,31> overhead_2{"cinderlock/survey/overhead_2"};
inline const LandscapeTable<std::array<Point,16>,13> underfloor{"cinderlock/survey/underfloor"};
inline const LandscapeTable<Wall,330> walls{"cinderlock/survey/walls"};
inline const LandscapeTable<Liquid,9653> liquids{"cinderlock/survey/liquids"};
} // namespace survey
