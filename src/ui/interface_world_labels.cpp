#include "ui/interface_world_labels.hpp"
#include "ui/content_interface.hpp"
#include "app/runtime.hpp"
namespace curved {
nlohmann::json draw_content_world_labels(AppRuntime &runtime,const nlohmann::json &observed) {
    runtime.content_ui().widgets("world-labels","world-labels",[&]{return observed;},[](const nlohmann::json &){return nlohmann::json{{"accepted",false}};});
    return runtime.content_ui().error().empty()?runtime.content_ui().widget_output("world-labels"):nlohmann::json::object();
}
}
