#pragma once
#include "immediate.hpp"
namespace curved::interface_ui {
void validate_immediate_table(const Json &);
void draw_immediate_table(const Json &,const ImmediateServices &);
}
