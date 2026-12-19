#pragma once

#include <SDL3/SDL.h>
#include <filesystem>
#include <functional>
#include <memory>
#include <nlohmann/json_fwd.hpp>
#include <span>
#include <string>
#include <string_view>

namespace curved {
namespace interface_ui { struct ReportDefinition; }
class RmlHost;
class FeedbackOverlay {
  public:
    FeedbackOverlay();
    ~FeedbackOverlay();
    void configure(const std::filesystem::path &assets, const std::filesystem::path &user);
    void attach(RmlHost *host);
    void report_provider(std::function<std::shared_ptr<const interface_ui::ReportDefinition>()> provider);
    bool open() const;
    bool pending_capture() const;
    // Returns true for input owned by the report. Window and hotplug events
    // still reach the normal runtime.
    bool event(SDL_Window *window, const SDL_Event &event, SDL_JoystickID controller);
    void draw(SDL_Window *window, std::string_view screen, float ui_scale,
              const std::function<nlohmann::json()> &snapshot, std::span<const std::string> recent_faults);
    void reset();
    void release_graphics();

  private:
    struct Panel;
    RmlHost *host_ = nullptr;
    std::unique_ptr<RmlHost> owned_host_;
    std::unique_ptr<Panel> panel_;
    std::filesystem::path assets_, inbox_;
    std::function<std::shared_ptr<const interface_ui::ReportDefinition>()> report_provider_;
    bool pending_ = false;
};
} // namespace curved
