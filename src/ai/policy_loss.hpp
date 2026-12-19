#pragma once
#include <cmath>

namespace curved::combat_ai::policy_loss {
// The probability of the wrong label stays representable long after
// subtraction from the correct label rounds to zero. See binary_loss in HLSL.
template<class T> inline T binary_gradient(T score,bool positive) {
    const T signed_error=positive?-score:score;
    const T e=std::exp(-std::abs(signed_error));
    return (positive?T(-1):T(1))*(signed_error>0?T(1):e)/(1+e);
}

// Exclude exactly one maximum. Preserve the sampling order and RNG stream
// separately from this small residual used for the recorded likelihood.
template<class T> struct Categorical {
    unsigned peak;
    T maximum,tail=0;
    T add(unsigned index,T score) {
        const T weight=std::exp(score-maximum);
        if(index!=peak) tail+=weight;
        return weight;
    }
    T loss(T chosen) const { return (maximum-chosen)+std::log1p(tail); }
};
} // namespace curved::combat_ai::policy_loss
