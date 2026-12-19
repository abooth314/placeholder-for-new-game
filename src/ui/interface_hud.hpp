#pragma once
#include "sim/entities.hpp"
namespace curved {
class AppRuntime;class World;class Input;struct Settings;
void draw_content_character_hud(AppRuntime &,World &,Handle,const Input &,const Settings &,bool gamepad,bool interactive,Handle target={});
}
