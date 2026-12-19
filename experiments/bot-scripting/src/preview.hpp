#pragma once
#include <filesystem>
namespace curved { class World; }
namespace curved::bots { class Runtime;
void render_preview(const World &, const Runtime &, const std::filesystem::path &, unsigned width=1120, unsigned height=760);
}
