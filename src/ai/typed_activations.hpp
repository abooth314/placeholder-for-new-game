#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <stdexcept>

namespace curved::combat_ai {
enum class TypedActivation : unsigned { Linear, RadialTanh, SplitSiLU, CReLU, Cardioid, Mixed };
inline TypedActivation typed_activation_group(unsigned row, unsigned width) {
    // 1/4 radial, 1/4 SiLU, 1/4 CReLU, 1/8 cardioid, 1/8 linear.
    if (row < width / 4) return TypedActivation::RadialTanh;
    if (row < width / 2) return TypedActivation::SplitSiLU;
    if (row < 3 * width / 4) return TypedActivation::CReLU;
    if (row < 7 * width / 8) return TypedActivation::Cardioid;
    return TypedActivation::Linear;
}
// Validation-only homogeneous dense ablation; recurrent nonlinearities retain
// their independently specified sigmoid/radial functions.
inline TypedActivation typed_dense_activation(unsigned row,unsigned width,TypedActivation mode) {
    return mode==TypedActivation::Mixed?typed_activation_group(row,width):mode;
}
// Subset bits use canonical RadialTanh, SplitSiLU, CReLU, Cardioid,
// Linear order, retaining relative row weights2/2/2/1/1. Integer cumulative
// floor boundaries reproduce the original full mixture exactly at widths divisible8.
inline TypedActivation typed_masked_activation_group(unsigned row,unsigned width,std::uint32_t mask) {
    if(mask==0 || (mask&~31U)!=0 || width==0 || row>=width) throw std::invalid_argument("Invalid typed activation subset/row");
    constexpr std::array<TypedActivation,5> kinds{TypedActivation::RadialTanh,TypedActivation::SplitSiLU,TypedActivation::CReLU,TypedActivation::Cardioid,TypedActivation::Linear};
    constexpr std::array<unsigned,5> proportions{2,2,2,1,1};unsigned total=0,cumulative=0;
    for(unsigned i=0;i<5;++i) if(mask&(1U<<i)) total+=proportions[i];
    for(unsigned i=0;i<5;++i) if(mask&(1U<<i)) {cumulative+=proportions[i];if(row<(std::uint64_t(width)*cumulative)/total) return kinds[i];}
    return TypedActivation::Linear;
}
inline float typed_sigmoid(float x) {
    return x >= 0 ? 1.f / (1.f + std::exp(-x)) : std::exp(x) / (1.f + std::exp(x));
}
inline std::complex<float> typed_activate(std::complex<float> z, TypedActivation kind) {
    const float r = std::abs(z);
    switch (kind) {
    case TypedActivation::RadialTanh: return r > 1.e-6f ? z * (std::tanh(r) / r) : z * (1.f - r*r/3.f);
    case TypedActivation::SplitSiLU: return {z.real()*typed_sigmoid(z.real()), z.imag()*typed_sigmoid(z.imag())};
    case TypedActivation::CReLU: return {std::max(0.f,z.real()),std::max(0.f,z.imag())};
    case TypedActivation::Cardioid: {
        // A documented smooth origin regularization avoids an undefined arg(0).
        const float radius = std::sqrt(std::norm(z) + 1.e-8f);
        return .5f * (1.f + z.real()/radius) * z;
    }
    default: return z;
    }
}
inline std::complex<float> typed_activation_backward(std::complex<float> z, std::complex<float> dy,
                                                     TypedActivation kind) {
    const float r2 = std::norm(z), r = std::sqrt(r2);
    switch (kind) {
    case TypedActivation::RadialTanh: {
        const float a = r > 1.e-4f ? std::tanh(r)/r : 1.f-r2/3.f;
        const float b = r > 1.e-4f ? ((1.f-std::pow(std::tanh(r),2))*r-std::tanh(r))/(r*r*r) : -2.f/3.f;
        return a*dy + b*std::real(std::conj(z)*dy)*z;
    }
    case TypedActivation::SplitSiLU: {
        const auto derivative=[](float x) { const float s=typed_sigmoid(x); return s+x*s*(1.f-s); };
        return {dy.real()*derivative(z.real()),dy.imag()*derivative(z.imag())};
    }
    case TypedActivation::CReLU: return {z.real()>0?dy.real():0.f,z.imag()>0?dy.imag():0.f};
    case TypedActivation::Cardioid: {
        const float radius=std::sqrt(r2+1.e-8f), inv=1.f/radius, inv3=inv*inv*inv;
        const float scale=.5f*(1.f+z.real()*inv), dot=std::real(std::conj(z)*dy);
        return scale*dy+.5f*dot*std::complex<float>(inv-z.real()*z.real()*inv3,-z.real()*z.imag()*inv3);
    }
    default: return dy;
    }
}
} // namespace curved::combat_ai
