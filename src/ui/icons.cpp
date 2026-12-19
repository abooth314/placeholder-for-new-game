#include "ui/icons.hpp"
#include "content/catalog.hpp"
#include "content/visual_icon.hpp"
#include "content/visuals_content.hpp"
#include "core/path.hpp"
#include <SDL3/SDL_log.h>
#include <fstream>
#include <memory>
#include <nanosvg.h>
#include <nanosvgrast.h>
#include <stdexcept>

namespace curved {
namespace {
constexpr int icon_pixels = 96;
std::string read_icon_file(const std::filesystem::path &path, std::streamoff limit) {
    std::ifstream file(filesystem_io_path(path), std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size <= 0 || size > limit)
        throw std::runtime_error("Cannot read " + utf8_path(path));
    std::string content(static_cast<std::size_t>(size), '\0');
    file.seekg(0);
    if (!file.read(content.data(), static_cast<std::streamsize>(content.size())))
        throw std::runtime_error("Cannot read " + utf8_path(path));
    return content;
}


ImFontAtlasRectId upload(ImFontAtlas &atlas, std::string svg) {
    const std::unique_ptr<NSVGrasterizer, decltype(&nsvgDeleteRasterizer)> rasterizer(nsvgCreateRasterizer(),nsvgDeleteRasterizer);
    const std::unique_ptr<NSVGimage, decltype(&nsvgDelete)> art(nsvgParse(svg.data(),"px",96),nsvgDelete);
    if (!rasterizer || !art || !art->shapes || art->width != 100 || art->height != 100 || atlas.TexDesiredFormat != ImTextureFormat_RGBA32)
        throw std::runtime_error("Cannot rasterize prepared icon");
    ImFontAtlasRect rect;
    const auto result = atlas.AddCustomRect(icon_pixels,icon_pixels,&rect);
    if (result == ImFontAtlasRectId_Invalid) throw std::runtime_error("Ran out of icon atlas space");
    auto &texture = *atlas.TexData;
    nsvgRasterize(rasterizer.get(),art.get(),0,0,icon_pixels/100.f,
                  static_cast<unsigned char *>(texture.GetPixelsAt(rect.x,rect.y)),icon_pixels,icon_pixels,texture.GetPitch());
    atlas.TexPixelsUseColors = texture.UseColors = true;
    return result;
}
} // namespace

void UiIcons::load(ImFontAtlas &atlas, const std::filesystem::path &assets) {
    atlas_ = &atlas; rects_.clear(); pack_rects_.clear(); content_.reset();
    const auto recipes = assets / "icons" / "icon_recipes.json";
    try {
        if (!std::filesystem::exists(filesystem_io_path(recipes))) return;
        const auto book = prepare_icon_book(read_icon_file(recipes,1024*1024),read_icon_file(recipes.parent_path()/"frame.svg.in",4096));
        for (const auto &[subject,svg] : book) rects_.emplace(subject,upload(atlas,svg));
    } catch (const std::exception &error) { SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,"HUD icon art: %s",error.what()); }
}

void UiIcons::prepare(const Catalog &catalog) const {
    if (!atlas_ || content_ == catalog.visuals_content) return;
    std::map<std::string,ImFontAtlasRectId,std::less<>> candidate;
    try {
        if (catalog.visuals_content)
            for (const auto &[subject,svg] : catalog.visuals_content->icons) candidate.emplace(subject,upload(*atlas_,svg));
    } catch (...) {
        for (const auto &[subject,rect] : candidate) { (void)subject; atlas_->RemoveCustomRect(rect); }
        throw;
    }
    for (const auto &[subject,rect] : pack_rects_) { (void)subject; atlas_->RemoveCustomRect(rect); }
    pack_rects_ = std::move(candidate); content_ = catalog.visuals_content;
}

bool UiIcons::draw(ImDrawList &list, std::string_view subject, ImVec2 at, float side, const Catalog *catalog) const {
    if (!atlas_) return false;
    const auto *book = &rects_;
    if (catalog && catalog->visuals_content) {
        subject = catalog->visuals_content->icon(visual_binding_id(*catalog,subject));
        if (content_ == catalog->visuals_content) book = &pack_rects_;
    }
    const auto entry = book->find(subject);
    ImFontAtlasRect rect;
    if (entry == book->end() || !atlas_->GetCustomRect(entry->second,&rect)) return false;
    list.AddImage(atlas_->TexRef,at,{at.x+side,at.y+side},rect.uv0,rect.uv1,IM_COL32_WHITE);
    return true;
}
} // namespace curved
