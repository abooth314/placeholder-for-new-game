#pragma once
#include "view/camera.hpp"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
namespace curved {
class AppRuntime;
struct Catalog;
namespace kilnwater {
struct DetailGalleryFrame {std::string name,recipe;Camera camera;double scale;};
std::vector<DetailGalleryFrame> capture_detail_gallery(AppRuntime &runtime,const Catalog &catalog,
    const std::filesystem::path &output,int width,int height,const std::function<bool(const std::string &)> &selected);
}
}
