#pragma once
#include "ai/typed_policy.hpp"
#include <array>
#include <cmath>
#include <span>
#include <stdexcept>
#include <vector>
#include <nlohmann/json.hpp>

namespace curved::activation_lab {
// Explicit laboratory architecture: fixed training-only feature coordinates,
// FP32 learned heads, CPU double accumulation over captured GPU features.
// The underlying GPU bank is never rewritten into incompatible coordinates.
struct StandardizedReadout {
    static constexpr unsigned width=2*combat_ai::typed_width;
    struct Head {unsigned row=0;std::array<float,width+1> coefficients{};};
    std::array<float,width> mean{},scale{};
    std::vector<Head> heads;
    static StandardizedReadout load(const nlohmann::json &data) {
        if(data.at("schema")!="typed-standardized-readout-v1"||data.at("mean").size()!=width||data.at("scale").size()!=width||
           data.at("heads").empty()||data.at("heads").size()>combat_ai::typed_head_rows-1)
            throw std::invalid_argument("Invalid standardized readout schema or dimensions");
        StandardizedReadout out;data.at("mean").get_to(out.mean);data.at("scale").get_to(out.scale);
        for(unsigned j=0;j<width;++j)if(!std::isfinite(out.mean[j])||!std::isfinite(out.scale[j])||out.scale[j]<=0)
            throw std::invalid_argument("Invalid standardized readout coordinates");
        std::array<bool,combat_ai::typed_head_rows> seen{};
        for(const auto &row:data.at("heads")) {
            Head head;head.row=row.at("head_row").get<unsigned>();
            if(head.row>=combat_ai::typed_head_rows-1||seen[head.row]||row.at("coefficients").size()!=width+1)
                throw std::invalid_argument("Invalid or duplicate standardized action head");
            seen[head.row]=true;row.at("coefficients").get_to(head.coefficients);
            for(float value:head.coefficients)if(!std::isfinite(value)||std::abs(value)>8)
                throw std::invalid_argument("Standardized learned coefficients exceed the existing bound");
            out.heads.push_back(head);
        }
        return out;
    }
    void apply(std::span<const float> features,combat_ai::AutonomousOutput &out) const {
        if(features.size()!=width)throw std::invalid_argument("Incorrect standardized GPU feature count");
        std::array<double,width> coordinates{};
        for(unsigned j=0;j<width;++j){coordinates[j]=(double(features[j])-mean[j])/scale[j];
            if(!std::isfinite(coordinates[j]))throw std::runtime_error("Nonfinite standardized GPU feature");}
        for(const auto &head:heads){double value=head.coefficients[0];
            for(unsigned j=0;j<width;++j)value+=head.coefficients[1+j]*coordinates[j];
            const float projected=static_cast<float>(value);
            if(!std::isfinite(projected))throw std::runtime_error("Nonfinite standardized head output");
            if(head.row<4){if(head.row%2)out.heads[head.row/2].imag(projected);else out.heads[head.row/2].real(projected);}
            else out.request_logits[head.row-4]=projected;
        }
    }
};
} // namespace curved::activation_lab
