#pragma once
#include <filesystem>
#include <imgui.h>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace curved {
struct Catalog;
struct VisualsContent;

class UiIcons {
  public:
    // Load once alongside the UI fonts. ImGui owns the pixels and GPU uploads.
    void load(ImFontAtlas &atlas, const std::filesystem::path &assets);
    // Call before NewFrame when a catalog is selected. Replacement is bounded,
    // and does not retain any loader or filesystem path in the active scene.
    void prepare(const Catalog &catalog) const;
    bool draw(ImDrawList &list, std::string_view subject, ImVec2 at, float side, const Catalog *catalog = nullptr) const;

  private:
    ImFontAtlas *atlas_ = nullptr;
    std::map<std::string, ImFontAtlasRectId, std::less<>> rects_;
    mutable std::shared_ptr<const VisualsContent> content_;
    mutable std::map<std::string, ImFontAtlasRectId, std::less<>> pack_rects_;
};

} // namespace curved
