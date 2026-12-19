#pragma once

namespace curved {

class AppRuntime;
class ContentInterface;
class MenuSounds;
struct Settings;

bool draw_graphics_settings(Settings &settings, AppRuntime &runtime, MenuSounds *sounds = nullptr);
void draw_fps(double frame_ms, float x_offset = 0, ContentInterface *interface = nullptr);

} // namespace curved
