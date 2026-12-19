#pragma once
#include "ai/field_query.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <istream>
#include <memory>
#include <span>

namespace curved::combat_ai::field {
inline constexpr unsigned roles[] = {0,1,2,3,5,6};
inline constexpr unsigned version = 26;
inline constexpr float idle_radius = .19f;
template<std::size_t N> using Vec = std::array<float,N>;
template<std::size_t I, std::size_t O> struct Linear {
    std::array<Vec<I>,O> weights{};
    Vec<O> bias{};
    Vec<O> operator()(const Vec<I> &x) const {
        auto r = bias;
        for (std::size_t i=0;i<O;++i) {
            // Four independent partial sums keep the small dense maps portable.
            Vec<4> a{};
            for (std::size_t j=0;j<I;++j) a[j%4]+=weights[i][j]*x[j];
            r[i]+=(a[0]+a[1])+(a[2]+a[3]);
        }
        return r;
    }
};
template<std::size_t N> Vec<N> silu(Vec<N> x) {
    for (auto &v:x) v/=1.f+std::exp(-v);
    return x;
}
template<std::size_t I, std::size_t A, std::size_t B, std::size_t O> struct Head {
    Linear<I,A> l1;
    Linear<A,B> l2;
    Linear<B,O> out;
    Vec<O> operator()(const Vec<I> &x) const {
        auto y=out(silu(l2(silu(l1(x)))));
        if constexpr(O==23 || O==25) {
            // Limit saturation of the independent Bernoulli logits. This
            // leaves every frozen sign intact before the residual readout.
            for(unsigned i=O-21;i<O;++i)
                if(std::isfinite(y[i]))y[i]=std::clamp(y[i],-16.f,16.f);
        }
        return y;
    }
};
struct History {
    Linear<8,16> input;
    std::array<Linear<16,16>,2> hidden;
    std::array<Linear<32,40>,3> cells;
    Linear<48,16> fuse;
    Linear<16,3> out;
    Vec<2> theta{};
    Vec<3> step(const Vec<8> &,const AutonomousMemory &, AutonomousOutput &) const;
};
struct Weights {
    Head<32,64,48,2> rank;
    Head<12,64,48,2> track;
    Head<36,48,32,3> plan;
    Head<32,64,48,25> travel;
    Head<48,128,96,23> fight;
    Head<12,32,16,4> scan;
    Head<20,48,32,6> probe;
    Head<64,64,48,15> skill;
    History history;
    // Native outcome training adjusts the skip connections on the same
    // observed features plus recurrent phases and measured motion.
    Linear<32,1> priority;
    Linear<64,25> response;
    Linear<64,25> maneuver;
    Linear<24,2> coordination;
    Linear<32,1> tactics;
    Linear<16,11> utility;
    Linear<32,25> pursuit;
    Linear<32,25> navigation;
    Linear<24,2> trajectory;
    Linear<24,1> strategy;
    Linear<32,25> adaptation;
    Linear<16,2> survey;
    Linear<64,2> formation;
    Linear<32,25> posture;
    Linear<32,1> opportunity;
    Linear<32,1> commitment;
    Linear<192,25> exchange;
    Linear<32,4> relay;
    Linear<32,3> escort;
    Linear<32,8> departure;
    Linear<64,4> dispatch;
    Linear<16,1> consult;
    Linear<48,4> balance;
    Linear<48,8> detour;
    Linear<40,9> footing;
    Linear<40,2> recovery;
    Linear<56,3> patrol;
    Linear<32,2> stabilize;
    Linear<64,2> release;
    Head<48,64,40,10> attention;
    Head<24,32,16,1> retention;
    Head<32,48,32,9> bearing;
    Head<40,64,40,3> support;
    Linear<16,2> incantation;
};
static_assert(sizeof(Weights)==87935*sizeof(float) && std::is_trivially_copyable_v<Weights>);
std::uint64_t parameter_digest(const Weights &);
struct Bank {
    Weights weights;
    unsigned role=0,seed=0;
    std::uint64_t digest=0;
    static std::shared_ptr<const Bank> load(const std::filesystem::path &,unsigned role);
    static std::shared_ptr<const Bank> read(std::istream &,unsigned role);
};
} // namespace curved::combat_ai::field
