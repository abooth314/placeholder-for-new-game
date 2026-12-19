#pragma once
#include "modes/coppermere/grade_stations.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace curved::coppermere::survey {
constexpr double slope_tangent(double u, double v) {
    return u * v > 0 ? 2 * u * v / (u + v) : 0.;
}
inline double grade_interval(double b, double c, double left, double right, double t) {
    const double t2 = t * t, t3 = t2 * t;
    return std::lerp(b, c, 3 * t2 - 2 * t3) + (t3 - 2 * t2 + t) * left + (t3 - t2) * right;
}
inline double monotone_grade(double a, double b, double c, double d, double t) {
    return grade_interval(b,c,slope_tangent(b-a,c-b),slope_tangent(c-b,d-c),t);
}

inline constexpr auto station_tangents = [] {
    std::array<std::array<double,width>,rows> result{};
    for (std::size_t row=0; row<rows; ++row) {
        const auto &v=heights[row];
        for (std::size_t x=1; x+1<width; ++x)
            result[row][x]=slope_tangent(v[x]-v[x-1],v[x+1]-v[x]);
    }
    return result;
}();

inline double station_grade(int row, int col, double fraction) {
    const auto line=std::clamp(row,0,int(rows-1));
    const auto &v=heights[line];
    const auto &s=station_tangents[line];
    const auto end=std::min(col+1,int(width-1));
    return grade_interval(v[col],v[end],s[col],s[end],fraction);
}

// Only the static inner survey enters the two finite differences that
// control the rock folds. No authored roads, pads, shorelines or mutable
// catalog data are stored here. A false result always uses both differences.
class FlatExposure {
    struct Bounds { double lo,hi; };
    static constexpr int step=int(spacing);
    static constexpr int columns=int(width-1)*step, lines=int(rows-1)*step;
    static_assert(step==spacing && step>0 && west==int(west) && south==int(south));
    std::array<bool,columns*lines> flat_{};

    static Bounds hull(Bounds a, Bounds b) {
        return {std::min(a.lo,b.lo),std::max(a.hi,b.hi)};
    }
    static Bounds tangent(Bounds a, Bounds b, Bounds c) {
        // The limited harmonic mean is nondecreasing in both arguments.
        return {slope_tangent(b.lo-a.hi,c.lo-b.hi),slope_tangent(b.hi-a.lo,c.hi-b.lo)};
    }
    static double span(Bounds a, Bounds b) {
        return std::max(a.hi-b.lo,b.hi-a.lo);
    }
  public:
    FlatExposure() {
        // In either Hermite pass each tangent lies between zero and twice
        // the secant, in its direction. Each cubic is therefore monotone.
        // First enclose the four horizontal values over a one-metre strip.
        std::vector<Bounds> grid(columns*lines);
        for (int x=0; x<columns; ++x) {
            std::array<Bounds,rows+2> horizontal{};
            for (int i=-1; i<=int(rows); ++i) {
                const auto a=station_grade(i,x/step,(x%step)/spacing);
                const auto b=station_grade(i,x/step,(x%step+1)/spacing);
                horizontal[i+1]={std::min(a,b),std::max(a,b)};
            }
            for (int row=0; row<int(rows)-1; ++row) {
                const auto *s=horizontal.data()+row;
                const auto left=tangent(s[0],s[1],s[2]),right=tangent(s[1],s[2],s[3]);
                const auto at=[&](double t) -> Bounds {
                    // Endpoint heights and the left tangent have positive
                    // basis weights. The right tangent has a negative one.
                    return {grade_interval(s[1].lo,s[2].lo,left.lo,right.hi,t),
                            grade_interval(s[1].hi,s[2].hi,left.hi,right.lo,t)};
                };
                auto last=at(0.);
                for (int k=0; k<step; ++k) {
                    auto next=at((k+1)/spacing);
                    grid[(row*step+k)*columns+x]=hull(last,next);
                    last=next;
                }
            }
        }
        for (int y=3; y<lines-3; ++y) for (int x=3; x<columns-3; ++x) {
            const auto i=y*columns+x;
            const auto range=[&](int stride) {return hull(grid[i+2*stride],grid[i+3*stride]);};
            const double e=span(range(1),range(-1)),n=span(range(columns),range(-columns));
            // ±2.5 m probes touch at most two cells each. A .64 slope
            // corresponds to 32 decimetres over 5 m. cosh >= 1 can only
            // reduce the north slope. Leave a 1 mm numerical margin.
            flat_[i]=e*e+n*n < 31.99*31.99;
        }
    }
    bool operator()(double east, double north) const {
        if (!(east>=west && east<west+columns && north>=south && north<south+lines)) return false;
        const int x=int(std::floor(east))-int(west), y=int(std::floor(north))-int(south);
        return flat_[y*columns+x];
    }
};
} // namespace curved::coppermere::survey
