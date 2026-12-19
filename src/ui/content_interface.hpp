#pragma once
#include <SDL3/SDL.h>
#include <filesystem>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace curved {
namespace interface_ui { struct ImmediateServices; struct ReportDefinition; }
class RmlHost;
// A reusable per-view interface bridge. Particular pages and widgets belong to
// the package. Observe/admit are valid only during frame(), never during input.
class ContentInterface {
  public:
    using Json = nlohmann::json;
    using Observe = std::function<Json()>;
    using Admit = std::function<Json(const Json &)>;
    ContentInterface(RmlHost &graphics, SDL_Window *window, const std::filesystem::path &package);
    ~ContentInterface();
    void begin_frame();
    void cancel_input();
    void frame(std::string_view key, std::string_view role, Observe observe, Admit admit, float scale, bool modal = true);
    bool event(const SDL_Event &event);
    void render();
    void clear();
    void dismiss();
    bool active() const;
    bool modal() const;
    bool captures_key() const;
    std::string document() const;
    Json geometry() const;
    void enqueue(Json event);
    void activate(std::string_view id);
    void edit(std::string_view id, std::string_view value);
    std::string vector_image(std::string_view svg);
    bool widgets(std::string_view key,std::string_view role,Observe observe,Admit admit);
    bool widgets(std::string_view key,std::string_view role,Observe observe,Admit admit,const interface_ui::ImmediateServices &services);
    void widget_event(std::string_view key,Json event);
    Json widget_output(std::string_view key) const;
    std::shared_ptr<const interface_ui::ReportDefinition> report() const;
    bool reload();
    const std::string &error() const;
  private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace curved
