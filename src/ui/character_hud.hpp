#pragma once
#include <string_view>
struct ImDrawList;
struct ImVec2;

namespace curved {
class Input;
class UiIcons;
class World;
struct Handle;
struct Catalog;

// The player HUD is mounted by the shared world overlay, independently of
// which session supplied the world.
float character_hud_resource_height(float font_size);
void draw_character_hud(World &world, Handle viewed, const Input &input, const UiIcons &icons, bool gamepad, bool interactive);
double content_projection_height(const Catalog &, std::string_view id);
bool draw_content_projection(ImDrawList &, const Catalog &, std::string_view id, const ImVec2 &mark, float unit);
void draw_content_icon_fallback(ImDrawList &, const Catalog &, std::string_view id, const ImVec2 &at, float side, bool portrait=false);
}
