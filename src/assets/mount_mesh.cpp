#include "assets/mount_mesh.hpp"
#include <cmath>
#include <numbers>

namespace curved {
namespace {
using Point = std::array<float, 3>;
using Color = MountColor;
Point point(double x, double y, double z) { return {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)}; }
void ellipsoid(VisualRecipe &recipe, Point center, Point radii, const std::array<float, 3> &color, int sides = 14) {
    PartRecipe part{Primitive::Ellipsoid, center, radii, color};
    part.sides = sides;
    part.latitude_bands = sides < 12 ? 5 : 8;
    recipe.parts.push_back(part);
}
void beam(VisualRecipe &recipe, Point from, Point to, double radius, const std::array<float, 3> &color, int sides = 8) {
    PartRecipe part{Primitive::Beam, from, point(radius, radius, radius), color};
    part.end = to;
    part.sides = sides;
    recipe.parts.push_back(part);
}
void box(VisualRecipe &recipe, Point center, Point size, const std::array<float, 3> &color) {
    recipe.parts.push_back({Primitive::Box, center, size, color});
}
void triangle(VisualRecipe &recipe, Point a, Point b, Point c, const std::array<float, 3> &color) {
    PartRecipe part{Primitive::Triangle, a, {}, color};
    part.end = b;
    part.tip = c;
    recipe.parts.push_back(part);
}
void tube(VisualRecipe &recipe, std::initializer_list<Point> points, double radius,
          const std::array<float, 3> &color, bool tapered = false) {
    const std::vector<Point> controls(points);
    // The workshop's curved horns, reins and tails remain editable curves.
    // Sample Catmull-Rom segments into native beams at construction time.
    for (std::size_t i = 0; i + 1 < controls.size(); ++i) {
        const auto &a = controls[i == 0 ? 0 : i - 1], &b = controls[i], &c = controls[i + 1];
        const auto &d = controls[std::min(i + 2, controls.size() - 1)];
        auto previous = b;
        for (unsigned step = 1; step <= 4; ++step) {
            const double t = step / 4., squared = t * t, cubed = squared * t;
            Point next{};
            for (unsigned axis = 0; axis < 3; ++axis)
                next[axis] = static_cast<float>(.5 * (2 * b[axis] + (-a[axis] + c[axis]) * t +
                    (2 * a[axis] - 5 * b[axis] + 4 * c[axis] - d[axis]) * squared +
                    (-a[axis] + 3 * b[axis] - 3 * c[axis] + d[axis]) * cubed));
            const double fraction = (i + t) / (controls.size() - 1);
            beam(recipe, previous, next, radius * (tapered ? 1 - .94 * fraction : 1), color, 7);
            previous = next;
        }
    }
}
void saddle(VisualRecipe &body, const MountDef &d) {
    const double w = d.body[0], y = d.seat_y;
    const auto &cloth = d.color(Color::Cloth), &trim = d.color(Color::Trim);
    const auto &leather = d.color(Color::Leather), &metal = d.color(Color::Metal);
    const bool long_cloth = std::ranges::find(d.details, "long-cloth") != d.details.end();
    ellipsoid(body, point(0, y - .18, -.03), point(w * .97, .12, .64), cloth);
    for (double side : {-1., 1.}) {
        const double x = side * w * .92, low = y - (long_cloth ? .63 : .45);
        const auto a = point(side * .12, y - .13, -.55), b = point(x, y - .23, -.58);
        const auto c = point(x * 1.02, low, -.50), e = point(side * .12, y - .13, .48);
        const auto f = point(x, y - .23, .48), g = point(x * 1.02, low, .38);
        triangle(body, a, b, e, cloth);
        triangle(body, e, b, f, cloth);
        triangle(body, b, c, f, cloth);
        triangle(body, f, c, g, cloth);
        beam(body, c, g, .016, trim);
        tube(body, {point(side * .20, y - .08, -.05), point(side * (w + .03), y - .31, -.05),
                    point(side * w * .80, d.body_y - .46, -.05)}, .035, leather);
        const double stirrup_x = side * (w + .13), stirrup_y = y - .78;
        beam(body, point(side * w * .64, y - .14, .16), point(stirrup_x, stirrup_y + .1, .16), .027, leather);
        tube(body, {point(stirrup_x, stirrup_y + .10, .03), point(stirrup_x, stirrup_y - .06, .03),
                    point(stirrup_x, stirrup_y - .08, .27), point(stirrup_x, stirrup_y + .10, .27)}, .025, metal);
        for (int j = 0; j < 5; ++j)
            ellipsoid(body, point(side * (w * .94 + .012), y - .28, -.42 + j * .20), point(.025, .025, .025), trim, 8);
        if (std::ranges::find(d.details, "bedroll") != d.details.end())
            beam(body, point(-w * .8, y + .04, -.52), point(w * .8, y + .04, -.52), .115, d.color(Color::Light), 12);
    }
    ellipsoid(body, point(0, y - .045, .02), point(.31, .105, .36), leather);
    ellipsoid(body, point(0, y + .015, -.30), point(.30, .12, .11), leather);
    ellipsoid(body, point(0, y + .025, .33), point(.24, .13, .10), leather);
    beam(body, point(0, y + .04, .31), point(0, y + .17, .34), .05, trim);
}

void face(VisualRecipe &head, const MountDef &d) {
    const auto &coat = d.color(Color::Coat), &light = d.color(Color::Light), &dark = d.color(Color::Dark);
    const auto &trim = d.color(Color::Trim), &leather = d.color(Color::Leather);
    const bool cat = d.feline(), ram = d.family == MountFamily::Ram, stag = d.family == MountFamily::Stag;
    const bool boar = d.family == MountFamily::Boar, drake = d.family == MountFamily::Drake;
    const double width = cat || boar ? .34 : drake || ram ? .31 : .25;
    ellipsoid(head, {}, point(width, cat ? .29 : .32, cat ? .34 : d.equine() ? .24 : .29), coat);
    if (d.equine()) {
        beam(head, point(0, -.05, .13), point(0, -.31, .43), width * .74, coat, 12);
        ellipsoid(head, point(0, -.31, .43), point(width * .60, .12, .14), light);
    } else {
        ellipsoid(head, point(0, -.15, .25), point(cat ? .29 : .25, ram ? .27 : .19, .25), ram ? dark : coat);
        ellipsoid(head, point(0, ram ? -.30 : -.19, cat ? .37 : .50), point(cat ? .19 : .23, .11, .16), cat ? dark : light);
    }
    for (double side : {-1., 1.}) {
        const double eye_x = side * width * .96, eye_z = cat ? .18 : .12;
        ellipsoid(head, point(eye_x, .055, eye_z), point(.055, .050, .040), dark, 10);
        ellipsoid(head, point(eye_x + side * .011, .060, eye_z + .016), point(.032, .031, .023), d.color(Color::Eye), 10);
        ellipsoid(head, point(eye_x + side * .025, .061, eye_z + .021), point(.012, .022, .012), dark, 8);
        ellipsoid(head, point(eye_x + side * .029, .073, eye_z + .028), point(.006, .006, .006), {1, 1, .95f}, 8);
        if (cat) {
            tube(head, {point(side * .23, .16, -.08), point(side * .30, .31, -.10), point(side * .35, .45, -.12)}, .11, coat, true);
            if (d.family == MountFamily::Lynx)
                beam(head, point(side * .34, .40, -.12), point(side * .39, .64, -.14), .021, dark);
            if (d.family == MountFamily::Panther)
                tube(head, {point(side * .16, -.17, .37), point(side * .16, -.34, .38)}, .038, light, true);
            for (int j = 0; j < 3; ++j)
                beam(head, point(side * .19, -.16, .36), point(side * (.45 + .025 * j), -.13 + .065 * j, .43), .006, light, 5);
        } else if (ram) {
            tube(head, {point(side * .22, .10, -.07), point(side * .43, .22, -.04), point(side * .57, .08, .07),
                        point(side * .55, -.16, .17), point(side * .40, -.24, .27), point(side * .29, -.12, .30)}, .13, trim, true);
        } else {
            tube(head, {point(side * .13, .23, -.05), point(side * .20, .51, -.10)}, .075, coat, true);
            if (boar)
                tube(head, {point(side * .22, -.22, .32), point(side * .37, -.16, .42),
                            point(side * .40, .02, .40), point(side * .34, .15, .32)}, .075, light, true);
            if (drake)
                tube(head, {point(side * .20, .20, -.06), point(side * .32, .40, -.16),
                            point(side * .34, .50, -.45)}, .095, trim, true);
        }
        if (stag) {
            tube(head, {point(side * .14, .28, -.08), point(side * .24, .55, -.08), point(side * .44, .80, -.13),
                        point(side * .62, 1.02, -.10)}, .065, trim, true);
            tube(head, {point(side * .27, .57, -.08), point(side * .53, .63, .09), point(side * .65, .76, .16)}, .036, trim, true);
            tube(head, {point(side * .41, .76, -.12), point(side * .42, .98, .10)}, .036, trim, true);
            tube(head, {point(side * .51, .88, -.11), point(side * .50, 1.12, -.08)}, .036, trim, true);
            tube(head, {point(side * .57, .95, -.10), point(side * .76, 1.10, -.17)}, .036, trim, true);
        }
        if (d.family == MountFamily::Lynx)
            tube(head, {point(side * .12, .18, -.04), point(side * .25, .58, -.13), point(side * .31, .70, -.18)}, .075, trim, true);
        tube(head, {point(side * width * .74, .17, .02), point(side * (width + .015), .06, .12),
                    point(side * width * .74, -.18, .31)}, .021, leather);
        ellipsoid(head, point(side * (width + .02), -.09, .24), point(.038, .038, .038), trim, 8);
    }
    if (d.family == MountFamily::Horse) {
        for (int i = 0; i < 9; ++i)
            tube(head, {point(0, .30 - i * .055, -.16 - i * .075), point(.03, .22 - i * .06, -.27 - i * .075),
                        point(.04, .10 - i * .055, -.32 - i * .075)}, .065, d.color(Color::Mane), true);
        ellipsoid(head, point(0, .13, .08), point(width * .85, .22, .19), d.color(Color::Metal));
        beam(head, point(0, .29, .08), point(0, -.14, .32), .03, trim);
        const bool sun = std::ranges::find(d.details, "sunburst") != d.details.end();
        for (int i = sun ? -2 : 0; i <= (sun ? 2 : 0); ++i)
            tube(head, {point(0, .28, -.03), point(i * .085, .53 - std::abs(i) * .035, -.05)}, .028, trim, true);
    }
}
} // namespace

std::array<VisualRecipe, static_cast<unsigned>(MountPart::Count)> mount_recipes(const MountDef &d) {
    std::array<VisualRecipe, static_cast<unsigned>(MountPart::Count)> result{};
    for (std::size_t i = 0; i < result.size(); ++i)
        result[i].id = "mount/" + d.id + "/" + std::to_string(i);
    auto &body = result[static_cast<unsigned>(MountPart::Body)];
    const auto &coat = d.color(Color::Coat), &light = d.color(Color::Light);
    const auto &dark = d.color(Color::Dark), &trim = d.color(Color::Trim), &metal = d.color(Color::Metal);
    const double y = d.body_y, w = d.body[0], height = d.body[1], length = d.body[2];
    ellipsoid(body, point(0, y, 0), point(w, height, length), coat, 18);
    ellipsoid(body, point(0, y + .04, .57), point(w * .92, height * 1.05, length * .43), coat);
    ellipsoid(body, point(0, y - .01, -.59), point(w * .98, height * .93, length * .43), coat);
    ellipsoid(body, point(0, y - .34, .07), point(w * .72, .18, length * .68), light);
    beam(body, point(0, y + .02, .54), point(0, d.head[1] - .13, d.head[0] - .20), d.equine() ? .31 : .30, coat, 14);
    saddle(body, d);
    if (d.family == MountFamily::Ram) {
        for (int row = 0; row < 5; ++row)
            for (int column = 0; column < 11; ++column)
                for (double side : {-1., 1.}) {
                    const double yy = y - .29 + row * .14;
                    const double x = side * w * std::sqrt(std::max(.1, 1 - std::pow((yy - y) / height, 2))) * .91;
                    ellipsoid(body, point(x, yy, -.76 + column * .16 + (row % 2) * .06), point(.078, .085, .085),
                              row % 2 ? light : d.color(Color::Mane), 8);
                }
    }
    for (double side : {-1., 1.}) {
        if (d.family == MountFamily::Stag || d.family == MountFamily::Panther) {
            for (int i = 0; i < 24; ++i) {
                const double yy = y - .20 + (i / 8) * .16;
                const double x = side * w * std::sqrt(std::max(.12, 1 - std::pow((yy - y) / height, 2))) * .99;
                ellipsoid(body, point(x, yy, -.69 + (i % 8) * .18), point(.012, .022 + (i % 3) * .005, .035),
                          d.family == MountFamily::Stag ? light : dark, 8);
            }
        }
        if (d.family == MountFamily::Horse) {
            ellipsoid(body, point(side * w * .83, y + .13, .57), point(.10, .40, .34), metal);
            ellipsoid(body, point(side * w * .89, y + .08, -.63), point(.08, .34, .28), metal);
            for (int i = 0; i < 4; ++i)
                ellipsoid(body, point(side * (w * .97), y - .13 + i * .09, .67), point(.022, .023, .023), trim, 8);
        }
        if (d.family == MountFamily::Lynx) {
            for (int i = 0; i < 5; ++i) {
                const auto at = point(side * (w + .016), y + .06 + (i % 2) * .15, -.62 + i * .27);
                ellipsoid(body, at, point(.026, .042, .042), trim, 8);
                if (i < 4)
                    beam(body, at, point(side * (w + .016), y + .06 + ((i + 1) % 2) * .15, -.62 + (i + 1) * .27),
                         .009, metal, 5);
            }
        }
        if (d.family == MountFamily::Ram) {
            beam(body, point(side * .37, y + .31, .44), point(side * .48, y - .16, .55), .025, d.color(Color::Leather));
            ellipsoid(body, point(side * .48, y - .18, .55), point(.07, .08, .07), trim, 10);
        }
        // Reins travel to the seated hand and remain attached to the body.
        tube(body, {point(side * .24, d.head[1] - .09, d.head[0] + .23),
                    point(side * .35, d.head[1] - .22, d.head[0] - .18),
                    point(side * .22, d.seat_y + .24, .38)}, .012, d.color(Color::Leather));
        if (d.family == MountFamily::Drake) {
            const auto a = point(side * .40, y + .30, .33), b = point(side * 1.04, y + .40, -.26);
            const auto c = point(side * 1.12, y + .02, -.86), e = point(side * .46, y + .13, -.68);
            triangle(body, a, b, c, light);
            triangle(body, a, c, e, light);
            beam(body, a, b, .035, dark);
            beam(body, b, c, .025, dark);
            beam(body, a, c, .025, dark);
        }
    }
    face(result[static_cast<unsigned>(MountPart::Head)], d);
    auto &tail = result[static_cast<unsigned>(MountPart::Tail)];
    if (d.family == MountFamily::Lynx)
        tube(tail, {point(0, 0, 0), point(.03, -.12, -.22), point(.08, -.14, -.43)}, .12, d.color(Color::Mane));
    else if (d.feline() || d.family == MountFamily::Drake)
        tube(tail, {point(0, 0, 0), point(0, -.13, -.38), point(.09, -.22, -.77),
                    point(.20, -.12, -1.08), point(.15, .08, -1.24)}, .065, coat, true);
    else if (d.family == MountFamily::Boar)
        tube(tail, {point(0, 0, 0), point(.04, -.10, -.23), point(.14, -.06, -.28),
                    point(.17, .04, -.22), point(.11, .08, -.16)}, .035, d.color(Color::Mane));
    else
        for (int i = -2; i <= 2; ++i)
            tube(tail, {point(i * .025, 0, 0), point(i * .045, -.18, -.22),
                        point(i * .06, -.55, -.40), point(i * .08, -.67, -.47)}, .055, d.color(Color::Mane));
    const bool slender = d.equine();
    ellipsoid(result[static_cast<unsigned>(MountPart::UpperLeg)], point(0, 0, .5),
              point(slender ? .12 : .15, slender ? .12 : .15, .54), coat);
    ellipsoid(result[static_cast<unsigned>(MountPart::LowerLeg)], point(0, 0, .5),
              point(slender ? .075 : .10, slender ? .075 : .10, .53), coat);
    auto &knee = result[static_cast<unsigned>(MountPart::Knee)];
    ellipsoid(knee, {}, point(slender ? .092 : .12, .105, .10), coat);
    if (d.family == MountFamily::Horse)
        ellipsoid(knee, {}, point(.11, .045, .11), metal);
    auto &foot = result[static_cast<unsigned>(MountPart::Foot)];
    ellipsoid(foot, point(0, 0, .045), point(d.feline() ? .18 : slender ? .105 : .135, .10, d.feline() ? .21 : .14), dark);
    if (d.feline() || d.family == MountFamily::Drake) {
        for (int i = -1; i <= 1; ++i)
            ellipsoid(foot, point(i * .095, -.018, .15), point(.06, .065, .09), coat, 10);
    } else {
        box(foot, point(0, -.085, .09), point(slender ? .19 : .24, .055, .20), dark);
        if (d.family != MountFamily::Horse)
            box(foot, point(0, -.075, .19), point(.018, .06, .06), light);
    }
    return result;
}
} // namespace curved
