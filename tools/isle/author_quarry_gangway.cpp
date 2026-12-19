// Write ONLY the two new Quarry gangway visual recipes to standard output.
// This deliberately does not modify a pack, module, old visual or source
// reference.  See QUARRY-MAJOR-20261120.md for the coordinated build/run.
#include "content/catalog.hpp"
#include "modes/saltwake/battlefield.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace curved;
using namespace curved::saltwake;

namespace {
using Point = std::array<double, 3>;

std::string array(Point value) {
    std::ostringstream out;
    out << std::setprecision(17) << '[' << value[0] << ',' << value[1] << ',' << value[2] << ']';
    return out.str();
}

std::string box(Point center, Point size, bool solid, bool tread, double slope = 0.) {
    std::ostringstream out;
    out << std::setprecision(17)
        << "{\"primitive\":\"box\",\"center\":" << array(center)
        << ",\"size\":" << array(size) << ",\"color\":[0.39,0.28,0.19],"
           "\"finish\":\"boards\",\"material\":\"" << (tread ? "stairs" : "wood") << '"';
    if (solid) out << ",\"solid\":true";
    if (tread && solid) out << ",\"collision_only\":true";
    if (tread && !solid) out << ",\"rise_z\":[" << slope << ',' << slope << ']';
    out << '}';
    return out.str();
}

std::string beam(Point start, Point end) {
    return "{\"primitive\":\"beam\",\"center\":" + array(start) + ",\"end\":" + array(end) +
           ",\"size\":[0.09,0.03,0.03],\"color\":[0.39,0.28,0.19],"
           "\"finish\":\"boards\",\"sides\":6}";
}

struct Segment {
    h3::Vec a, b, mid, projected_a, projected_b;
    double yaw, za, ya, zb, yb, slope;
};

Segment segment(const h3::Space &space, h3::Vec a, h3::Vec b) {
    Segment s{.a=a, .b=b};
    s.mid = space.interpolate(a,b,.5);
    // Exactly the same midpoint, heading and normal/tangent projections as
    // Battlefield::build_landmarks()'s existing pier() placement lambda.
    s.yaw = heading(space,a,b);
    const auto frame = space.frame(s.mid,s.yaw);
    const auto da = space.log(s.mid,a), db = space.log(s.mid,b);
    s.za = space.dot(da,frame.north); s.ya = space.dot(da,frame.up);
    s.zb = space.dot(db,frame.north); s.yb = space.dot(db,frame.up);
    if (!(s.zb > s.za) || !std::isfinite(s.za) || !std::isfinite(s.zb))
        throw std::runtime_error("Gangway segment has an invalid longitudinal frame");
    s.slope = (s.yb-s.ya)/(s.zb-s.za);
    if (!std::isfinite(s.slope) || std::abs(s.slope) >= .8)
        throw std::runtime_error("Gangway slope is outside the authored walking allowance");
    s.projected_a = space.offset(s.mid,0,s.ya,s.za,s.yaw);
    s.projected_b = space.offset(s.mid,0,s.yb,s.zb,s.yaw);
    if (space.dist(s.a,s.projected_a) > .02 || space.dist(s.b,s.projected_b) > .02)
        throw std::runtime_error("Midpoint heading projected a gangway endpoint more than 2 cm sideways");
    return s;
}

std::string visual(const Segment &s, unsigned index) {
    // A 15 cm extension at either end overlaps neighbouring supports and
    // the shore/ship.  It follows the same native plane through s.a and s.b.
    constexpr double overlap = .15, width = 3.2;
    const double z0=s.za-overlap, z1=s.zb+overlap;
    const double y0=s.ya-s.slope*overlap, y1=s.yb+s.slope*overlap;
    const double zm=(z0+z1)*.5, ym=(y0+y1)*.5, length=z1-z0;
    if (length > 48 || std::abs(ym) > 20)
        throw std::runtime_error("Gangway visual is outside content coordinate limits");
    std::vector<std::string> parts;
    parts.push_back(box({0,ym-.16,zm},{width,.32,length},false,true,s.slope));
    const auto steps = std::max(1U,unsigned(std::ceil(std::abs(y1-y0)/.07)));
    if (steps > 600) throw std::runtime_error("Gangway tread budget exceeded");
    for (unsigned i=0;i<steps;++i) {
        const double t=(i+.5)/steps;
        parts.push_back(box({0,std::lerp(y0,y1,t)-.13,std::lerp(z0,z1,t)},
                            {width,.24,length/steps},true,true));
    }
    for (const double side : {-1.,1.}) {
        // Actual supporting posts stay below the midpoint of the deck.
        parts.push_back(box({side*1.45,ym-1.6,zm},{.45,3.2,.45},true,false));
        parts.push_back(beam({side*1.45,y0+.7,z0},{side*1.45,y1+.7,z1}));
    }
    std::ostringstream out;
    out << std::setprecision(17)
        << "{\"id\":\"saltwake:quarry_major_gangway_" << index << "\",\"parts\":[";
    for (std::size_t i=0;i<parts.size();++i) out << (i ? "," : "") << parts[i];
    out << "],\"surfaces\":[{\"center\":" << array({0,ym,zm})
        << ",\"size\":" << array({width,.32,length})
        << ",\"rise_x\":0,\"rise_z\":" << s.slope << ",\"material\":\"stairs\"}],"
           "\"route_points\":[" << array({0,s.ya,s.za}) << ',' << array({0,(s.ya+s.yb)*.5,(s.za+s.zb)*.5})
        << ',' << array({0,s.yb,s.zb}) << "]}";
    return out.str();
}
} // namespace

int main(int argc, char **argv) {
    try {
        const std::filesystem::path root = argc > 1 ? argv[1] : std::filesystem::current_path();
        auto catalog=load_catalog(root/"assets",{},root/"src/modes/saltwake/content",session);
        LandscapeEvaluation selected(catalog.landscape_content);
        Terrain terrain(evaluate_landscape(catalog, [] { return terrain_recipe(); }),728061,curvature);
        const auto &space=terrain.space();
        const auto ship_site=source_site(219.38737,-1175.15169);
        const auto ship=space.from_fermi(ship_site[0],ship_site[1],25.25979*.22);
        const auto from=terrain.surface(space.from_fermi(66.,-120.));
        const auto to=space.offset(ship,-2.95,-1.765,-9.6,2.28638);
        const auto distance=space.dist(from,to);
        const unsigned count=std::max(1U,unsigned(std::ceil(distance/11.)));
        if (count!=2) throw std::runtime_error("Expected two gangway segments; inspect terrain/anchors before updating integration");
        std::vector<Segment> segments;
        for (unsigned i=0;i<count;++i)
            segments.push_back(segment(space,space.interpolate(from,to,double(i)/count),
                                       space.interpolate(from,to,double(i+1)/count)));
        const double seam=space.dist(segments[0].projected_b,segments[1].projected_a);
        if (seam > .02) throw std::runtime_error("Projected gangway seam mismatch exceeds 2 cm");
        std::cerr << std::setprecision(12) << "quarry gangway distance=" << distance
                  << " segments=" << count << " shore_height=" << space.height(from)
                  << " ship_height=" << space.height(to) << " projected_seam_m=" << seam << '\n';
        for (unsigned i=0;i<count;++i) {
            const auto &s=segments[i];
            std::cerr << "segment " << i << " yaw=" << s.yaw << " z0=" << s.za << " y0=" << s.ya
                      << " z1=" << s.zb << " y1=" << s.yb << " slope=" << s.slope
                      << " endpoint_errors_m=" << space.dist(s.a,s.projected_a) << ','
                      << space.dist(s.b,s.projected_b) << '\n';
        }
        std::ostringstream document;
        document << "{\"schema\":1,\"visuals\":[";
        for (unsigned i=0;i<count;++i) document << (i ? "," : "") << visual(segments[i],i);
        document << "]}\n";
        std::cout << document.str() << std::flush;
        if (!std::cout) throw std::runtime_error("Failed to write gangway recipes to stdout");
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Quarry gangway authoring failed: " << e.what() << '\n';
        return 1;
    }
}
