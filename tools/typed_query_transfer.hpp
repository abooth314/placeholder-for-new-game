#pragma once
#include "typed_focus_routing.hpp"
#include <cmath>

namespace curved::activation_lab_native {
inline unsigned install_constant_focus_biases(std::span<float> destination,const combat_ai::TypedGraph &graph,
        std::span<const float> biases) {
    const auto &pointer=graph.matrices[graph.pointer_matrix];
    if(destination.size()!=2*graph.parameters||biases.size()!=2*(combat_ai::typed_object_columns+1))
        throw std::invalid_argument("Invalid constant focus-query capsule dimensions");
    for(float value:biases)if(!std::isfinite(value)||std::abs(value)>8)
        throw std::invalid_argument("Invalid constant focus-query capsule coefficient");
    const unsigned words=2*(combat_ai::typed_object_columns+1)*(pointer.columns+1);
    std::fill_n(destination.begin()+2*pointer.weights,words,0);
    for(unsigned row=0;row<=combat_ai::typed_object_columns;++row){
        const auto at=2*(pointer.weights+row*(pointer.columns+1)+pointer.columns);
        destination[at]=biases[2*row];destination[at+1]=biases[2*row+1];
    }
    return words;
}
// Tool-only transfer of a learned, state-independent candidate scorer. The
// destination body, action/value heads and goal query remain untouched.
inline unsigned copy_constant_focus_query(std::span<float> destination,const combat_ai::TypedGraph &to,
        std::span<const float> source,const combat_ai::TypedGraph &from) {
    const auto &a=from.matrices[from.pointer_matrix],&b=to.matrices[to.pointer_matrix];
    if(destination.size()!=2*to.parameters||source.size()!=2*from.parameters||
       a.rows!=b.rows||a.columns!=b.columns||!constant_focus_query(source,from))
        throw std::invalid_argument("Focus query transfer requires compatible graphs and an exactly state-independent source");
    const unsigned words=2*(combat_ai::typed_object_columns+1)*(a.columns+1);
    const auto values=source.subspan(2*a.weights,words);
    for(float value:values)if(!std::isfinite(value)||std::abs(value)>8)
        throw std::invalid_argument("Invalid transferred focus query coefficient");
    std::copy(values.begin(),values.end(),destination.begin()+2*b.weights);
    return words;
}
}
