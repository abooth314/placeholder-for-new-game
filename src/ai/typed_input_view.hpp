#pragma once
#include "ai/typed_observation.hpp"
#include <string_view>
namespace curved::combat_ai {
// Laboratory input ablation only; the public observation ABI is unchanged.
enum class TypedInputView { Full, ArcherMinimal, ArcherContacts };
struct TypedGraph;
struct TypedViewExpansion {unsigned input_complex_coefficients=0,pointer_complex_coefficients=0;};
// Add observed focus/velocity cues with zero initial contribution. The same
// 25 object slots and pointer legality masks remain selected in both views.
TypedViewExpansion expand_typed_input_view(std::span<float>,const TypedGraph &,TypedInputView,TypedInputView);
std::string_view typed_input_view_name(TypedInputView);
const std::vector<unsigned> &typed_input_view_columns(TypedInputView);
void apply_typed_input_view(std::span<std::complex<float>>,TypedInputView);
} // namespace curved::combat_ai
