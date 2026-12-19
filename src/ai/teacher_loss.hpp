#pragma once
#include "ai/policy_loss.hpp"
#include <algorithm>
#include <span>
#include <stdexcept>

namespace curved::combat_ai::policy_loss {
// Soft-label counterpart to the hard choices in ActorCritic. Pass matching
// eligible classes in the same order, with the original logits on both sides.
// There is no need to put a rounded probability vector into combat replay.
inline double teacher_cross_entropy(std::span<const float> student,std::span<const float> teacher,
                                    std::span<float> gradient) {
    if(student.empty() || teacher.size()!=student.size() || gradient.size()!=student.size())
        throw std::invalid_argument("Teacher and student need the same nonempty set of choices");
    const auto distribution=[](std::span<const float> scores) {
        const auto peak=std::max_element(scores.begin(),scores.end());
        Categorical<double> result{static_cast<unsigned>(peak-scores.begin()),*peak};
        for(unsigned i=0;i<scores.size();++i) {
            if(!std::isfinite(scores[i])) throw std::invalid_argument("Nonfinite distillation logit");
            result.add(i,scores[i]);
        }
        return result;
    };
    const auto q=distribution(student),p=distribution(teacher);
    // Remove a common shift by anchoring the logit differences at the
    // teacher's maximum. Near agreement, compute log(E_p[exp(delta)])
    // from its residual around 1. This preserves even sub-ulp changes.
    const double anchor=double(student[p.peak])-teacher[p.peak];
    const auto delta=[&](unsigned i) { return (double(student[i])-teacher[i])-anchor; };
    bool close=true;
    double residual=0;
    for(unsigned i=0;i<student.size();++i) {
        const auto d=delta(i);
        if(std::abs(d)>.5) { close=false;break; }
        residual+=std::exp(teacher[i]-p.maximum)*std::expm1(d);
    }
    const double normalizer=close?std::log1p(residual/(1+p.tail)):0;
    double loss=0,others=0;
    for(unsigned i=0;i<student.size();++i) {
        const double student_loss=q.loss(student[i]),teacher_loss=p.loss(teacher[i]);
        const double target=std::exp(-teacher_loss);
        loss+=target*student_loss;
        if(i==q.peak) continue;
        const double ratio=close?delta(i)-normalizer:teacher_loss-student_loss;
        // Both expm1 arguments are nonpositive, including for distant logits.
        const double g=ratio>=0?-std::exp(-student_loss)*std::expm1(-ratio):target*std::expm1(ratio);
        gradient[i]=static_cast<float>(g);
        others+=gradient[i];
    }
    gradient[q.peak]=static_cast<float>(-others);
    return loss;
}
} // namespace curved::combat_ai::policy_loss
