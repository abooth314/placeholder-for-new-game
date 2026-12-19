#pragma once
#include "ui/ui.hpp"
#include "ui/interface/package.hpp"
#include <functional>
namespace curved {
struct SandboxPresentation { UiRequests requests;float top=0,side_width=0; nlohmann::json output=nlohmann::json::object(); };
SandboxPresentation draw_content_sandbox(UiState &,World &,CameraRig &,Settings &,Input &,AppRuntime &,
    nlohmann::json frame,const std::function<void(const nlohmann::json &)> &atlas);
}
