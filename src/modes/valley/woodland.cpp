#include "modes/valley/scenery.hpp"

namespace curved::valley::scenery {
namespace {

constexpr Detail spruce{"valley:mature_spruce", "Old spruce", 3.05, .62};
constexpr Detail birches{"valley:silver_birches", "Frosted silver birches", 2.85, .51};
constexpr Detail stunted_pines{"valley:stunted_pines", "Wind-stunted pines", 2.85, .64};
constexpr Detail juniper{"valley:ground_juniper", "Snowy juniper", 1.64};
constexpr Detail dogwood{"valley:red_dogwood", "Red-stem dogwood", 1.11};
constexpr Detail amber_grass{"valley:amber_grass", "Amber tussocks", 1.04};
constexpr Detail blue_heath{"valley:blue_heath", "Winter heath", 1.39};
constexpr Detail frost_fern{"valley:frost_fern", "Frosted fern bed", 1.31};
constexpr Detail lichen_talus{"valley:lichen_talus", "Lichen and shale", 1.56};
constexpr Detail boulder{"valley:split_boulder", "Split slate boulders", 2.66};
constexpr Detail fallen_spruce{"valley:fallen_spruce", "Fallen spruce", 2.55};
constexpr Detail log_stack{"valley:log_stack", "Snow-capped cordwood", 2.0};
constexpr Detail shelter{"valley:woodcutters_shelter", "Woodcutters' shelter", 3.9};
constexpr Detail derrick{"valley:quarry_derrick", "Quarry lifting frame", 2.94};
constexpr Detail stone_stack{"valley:stone_stack", "Dressed stone blocks", 1.92};
constexpr Detail tent{"valley:trail_tent", "Canvas trail shelter", 3.25};
constexpr Detail crates{"valley:crate_stack", "Stacked winter supplies", 1.31};
constexpr Detail lantern{"valley:lantern_post", "Wayside lantern", .76};

struct YardPiece {
    Detail detail;
    double east, north, yaw, scale;
};

static const auto forestry = authored_landscape_table("valley/authored/woodland/forestry", [] { return std::array{
    YardPiece{shelter, 0., -1.1, .04, 1.07},
    YardPiece{log_stack, -5.1, -.4, -.26, 1.16},
    YardPiece{log_stack, 4.8, -1.4, .19, 1.12},
    YardPiece{log_stack, 4.9, 2.0, .27, .91},
    YardPiece{crates, -4.4, 3.2, .51, 1.09},
    YardPiece{fallen_spruce, -1.7, -5.3, -.66, 1.05},
    YardPiece{sled, -.8, 4.8, .43, .98},
    YardPiece{lantern, 2.8, 5.3, .10, 1.04},
    YardPiece{rail, -5.5, 5.9, .11, 1.03},
    YardPiece{rail, 5.3, 6.1, -.17, .93},
}; });
static const auto quarry = authored_landscape_table("valley/authored/woodland/quarry", [] { return std::array{
    YardPiece{derrick, 0., -1.4, -.06, 1.19},
    YardPiece{stone_stack, -4.2, .1, -.28, 1.15},
    YardPiece{stone_stack, 4.3, -1.9, .35, 1.12},
    YardPiece{stone_stack, 5.1, 1.4, .09, .95},
    YardPiece{boulder, -2.8, -5.0, -.45, 1.15},
    YardPiece{cart, -2.1, 4.1, .56, 1.01},
    YardPiece{crates, 4.7, 4.3, -.45, .92},
    YardPiece{lantern, 1.8, 4.9, .08, .99},
    YardPiece{wall, -5.7, -4.8, -.12, 1.04},
    YardPiece{wall, 4.5, -5.4, .19, 1.02},
}; });
static const auto camp = authored_landscape_table("valley/authored/woodland/camp", [] { return std::array{
    YardPiece{tent, 0., -1.1, .05, 1.15},
    YardPiece{tent, -5.6, -2.8, -.38, .88},
    YardPiece{crates, 3.4, 1.2, .20, 1.11},
    YardPiece{crates, -4.8, 2.2, -.53, .92},
    YardPiece{log_stack, 4.6, -2.5, .69, .91},
    YardPiece{sled, -.5, 4.4, .37, .97},
    YardPiece{lantern, 3.6, 4.1, -.21, 1.14},
    YardPiece{marker, -2.3, 5.4, .13, 1.0},
    YardPiece{wall, 1.9, -5.9, -.19, 1.03},
    YardPiece{wall, 5.0, -5.9, -.06, .93},
}; });

struct Yard {
    const char *name;
    double north, east;
    std::span<const YardPiece> pieces;
};

Yard landscape_record(std::type_identity<Yard>, const LandscapeValue &v) {
    if(v.kind!=LandscapeValue::Kind::Array||v.array.size()!=4)throw std::runtime_error("Invalid prepared yard plan");
    const auto group=landscape_detail::make<std::string>(v.array[3]);
    const auto pieces=group=="camp"?std::span<const YardPiece>(camp):group=="forestry"?std::span<const YardPiece>(forestry):group=="quarry"?std::span<const YardPiece>(quarry):std::span<const YardPiece>{};
    if(pieces.empty())throw std::runtime_error("Unknown prepared yard group");
    return {landscape_detail::make<const char*>(v.array[0]),landscape_detail::make<double>(v.array[1]),landscape_detail::make<double>(v.array[2]),pieces};
}
LandscapeValue landscape_observe(const Yard &v) {
    const char *group=v.pieces.data()==camp.data()?"camp":v.pieces.data()==forestry.data()?"forestry":v.pieces.data()==quarry.data()?"quarry":nullptr;
    if(!group)throw std::runtime_error("Unregistered native yard authoring group");
    return landscape_detail::observed_members(v.name,v.north,v.east,group);
}

const auto work_sites = authored_landscape_table("valley/authored/work-sites", [] { return std::array{
    Yard{"Frostbrook winter supply yard", 48., 30., camp},
    Yard{"Frostbrook cordwood yard", -52., -32., forestry},
    Yard{"Whitecap logging yard", 108., -29., forestry},
    Yard{"Lower Wood timber landing", 170., 29., forestry},
    Yard{"Lower Ashwood logging yard", -193., 27., forestry},
    Yard{"Pine Shelf woodcutters' yard", 246., -33., forestry},
    Yard{"Slatebank quarry", -282., 32., quarry},
    Yard{"Pine Shelf quarry", 346., 31., quarry},
    Yard{"Cinder Pass quarry", -430., -28., quarry},
    Yard{"High Pass supply camp", 456., -31., camp},
    Yard{"Emberpine trail camp", -563., 32., camp},
    Yard{"Snowline slate workings", 643., 29., quarry},
    Yard{"Ashen winter camp", -688., -30., camp},
    Yard{"Long Ridge survey camp", 788., -28., camp},
    Yard{"Long Ridge rescue supplies", -838., 29., camp},
    Yard{"Northwatch wall works", 873., 33., quarry},
    Yard{"Cinderhold quartermaster yard", -954., -34., camp},
}; });

static const auto sheltered_cover = authored_landscape_table("valley/authored/woodland/sheltered_cover", [] { return std::array{juniper, dogwood, frost_fern, heather, fern, brush, sedge}; });
static const auto open_cover = authored_landscape_table("valley/authored/woodland/open_cover", [] { return std::array{amber_grass, blue_heath, lichen_talus, drift, gravel, grass, scree}; });

struct StemClearance {
    double east, north, radius;
};

} // namespace

void DressPass::work_yards() {
    for (const auto &site : work_sites) {
        const double side = std::copysign(1., site.east);
        for (const double shift : {0., 7., -7., 14., -14., 21., -21.}) {
            const double north = site.north + shift;
            const auto base = field_.road_point(north, site.east);
            if (!footing(base, 9.6, 1.4, 1.12))
                continue;
            const double yaw = heading(base, field_.road_point(north, site.east - side * 15.));
            const auto place_piece = [&](const YardPiece &piece, const char *name) {
                const auto point = space_.offset(base, piece.east, 0, piece.north, yaw);
                const auto &detail = piece.detail;
                return plant({detail.visual, name, detail.radius}, point,
                             space_.transport_yaw(base, point, yaw + piece.yaw), piece.scale, .85, .57);
            };
            if (!place_piece(site.pieces.front(), site.name))
                continue;
            for (const auto &piece : site.pieces.subspan(1))
                place_piece(piece, piece.detail.name);
            reserve(base, yaw, 8.45, 8.2);
            break;
        }
    }
}

void DressPass::boulder_fields() {
    scatter(16., 177., [&](double east, double north) {
        const auto &cover = district(north);
        if (random() > .04 + .61 * cover.rock_density - .28 * grove(east, north))
            return;
        const double scale = .65 + random() * .72;
        plant(boulder, east, north, random() * 2 * pi, scale, 2., .64 * scale);
    });
}

void DressPass::woodland_infill() {
    // Existing trunks, pine stands and exposed rock are the centers to keep
    // clear. Canopies can meet above the forest floor.
    std::vector<StemClearance> stems;
    double widest = 0;
    for (const auto &object : field_.props) {
        const std::string_view visual = object.visual;
        double radius = 0;
        if (visual == shelf_fir.visual || visual == ridge_pine.visual || visual == rime_pine.visual ||
            visual == bare_tree.visual)
            radius = .84;
        else if (visual == pine_stand.visual)
            radius = 3.4;
        else if (visual == ledge.visual)
            radius = 3.6;
        else if (visual == boulder.visual)
            radius = 2.3;
        if (radius == 0)
            continue;
        const auto [east, north, height] = space_.fermi(object.position);
        radius *= object.scale;
        widest = std::max(widest, radius);
        stems.push_back({east, north, radius});
    }
    std::ranges::sort(stems, {}, &StemClearance::north);
    const auto clear_stems = [&](double east, double north, double radius) {
        const double reach = widest + radius;
        auto stem = std::ranges::lower_bound(stems, north - reach, {}, &StemClearance::north);
        for (; stem != stems.end() && stem->north <= north + reach; ++stem)
            if (std::hypot(east - stem->east, north - stem->north) < radius + stem->radius)
                return false;
        return true;
    };
    scatter(11.4, 226., [&](double east, double north) {
        const double width = std::abs(east);
        if (width < 25. && settled(north))
            return;
        const auto &cover = district(north);
        const double patch = grove(east, north);
        if (random() > .04 + .48 * cover.grove_density + .72 * patch)
            return;
        const double choice = random();
        const auto &tree = std::abs(north) < 585. && width < 86. && choice < .31 ? birches :
                           (width >= 85. || std::abs(north) > 610.) && choice < .67 ? stunted_pines : spruce;
        const double scale = (.80 + .54 * random()) * cover.pine_size;
        const double yaw = random() * 2 * pi;
        if (!clear_stems(road_center(north) + east, north, (&tree == &spruce ? 1.02 : 1.9) * scale))
            return;
        if (plant(tree, east, north, yaw, scale, 2.45, .83 * scale) && choice > .95)
            plant(fallen_spruce, east + std::copysign(4.5, east), north - 1.7, yaw - .48, scale * .88, 1.65, .49);
    });
}

void DressPass::understory() {
    scatter(4.15, 219., [&](double east, double north) {
        const auto &cover = district(north);
        const double patch = grove(east, north);
        const double thicket = std::clamp((patch + .12) / .67, 0., 1.);
        const double density = .145 + .16 * cover.grove_density + .54 * thicket * thicket;
        if (random() > density)
            return;
        const auto &palette = patch + .20 * cover.grove_density > .10 ? sheltered_cover : open_cover;
        const auto &detail = palette[static_cast<std::size_t>(random() * palette.size())];
        const double scale = (.72 + .81 * random()) * cover.brush_size;
        plant(detail, east, north, random() * 2 * pi, scale, .48, .55 * scale);
    });
    // Willow shoots and dry grass follow Frostbrook's actual wet bank.
    for (double east = -61.4; east <= 59.; east += 1.43) {
        const double center = frostbrook_channel_north(east);
        for (const double bank : {-1., 1.}) {
            const auto &detail = random() < .54 ? dogwood : amber_grass;
            const double yaw = random() * 2 * pi, scale = .72 + .45 * random();
            for (double off = 2.9; off < 13.; off += .73) {
                const auto base = space_.from_fermi(east, center + bank * off);
                const double elevation = terrain_.height(base);
                if (elevation > terrain_.water_level() + 1.64)
                    break;
                if (plant(detail, base, yaw, scale, .38, .58 * scale))
                    break;
            }
        }
    }
}

} // namespace curved::valley::scenery
