#pragma once
#include "app/combat_model_library.hpp"
#include "app/gamepad.hpp"
#include "app/graphics.hpp"
#include "app/team_chat_session.hpp"
#include "app/window_thread.hpp"
#include "audio/bank.hpp"
#include "ui/console.hpp"
#include "ui/feedback.hpp"
#include "ui/icons.hpp"
#include <array>
#include <future>
#include <optional>
#include <vector>

namespace curved {

class Audio;
class CameraRig;
class CombatSession;
struct Settings;
class ContentInterface;
class RmlHost;
enum class SettingsLoad;

void fly_camera(CameraRig &camera, const h3::Space &space, const Input &input, const PadFrame &pad, double metres);

struct RuntimeOptions {
    int width = 1440, height = 900;
    bool hidden = false, silent_audio = false;
    std::optional<bool> fullscreen = std::nullopt;
};

class AppRuntime {
  public:
    AppRuntime();
    ~AppRuntime();
    AppRuntime(const AppRuntime &) = delete;
    AppRuntime &operator=(const AppRuntime &) = delete;

    void initialize(const RuntimeOptions &options, const std::filesystem::path &assets);
    void preload_battle_audio(const std::filesystem::path &assets);
    std::shared_ptr<const AudioBank> battle_audio_bank();
    void reset_scene_input();
    void recreate_graphics();
    enum class EventRoute { Scene, ConsoleToggle, FeedbackToggle, Consumed };
    EventRoute route_event(const SDL_Event &event, const Input &input);
    // Returns false when the player closed the game during fast-forward.
    bool fast_forward(const Input &input, Audio &audio, World &world, CombatSession &combat,
                      const std::function<bool()> &step, const std::function<bool()> &interrupt = {});
    void draw_feedback(std::string_view screen, float scale, const std::function<nlohmann::json()> &snapshot);
    void observe_frame(double elapsed_ms, std::uint64_t tick = 0, double tick_ms = 0);
    double frame_readout_ms() const { return frame_readout_ms_; }
    void new_frame();
    ContentInterface &content_ui();
    void draw_content_ui();
    void swap();
    void set_presentation(const GraphicsSettings &settings, bool unpaced = false, bool no_vsync = false);
    bool can_set_fullscreen() const { return allow_fullscreen_; }
    bool fullscreen() const;
    void request_fullscreen(bool enabled);
    bool remember_window_settings(Settings &settings) const;
    bool swap_interval(int *interval) const;
    GraphicsPreset recommended_graphics() const;
    const std::string &graphics_renderer() const { return graphics_renderer_; }
    void initialize_graphics_settings(Settings &settings, SettingsLoad load, const std::filesystem::path &path,
                                      const Input &input) const;
    bool poll(SDL_Event &event) { return poll_window_event(event); }
    SDL_Window *window() const { return window_; }
    bool icon_installed() const { return icon_installed_; }

    ConsoleOverlay console;
    Gamepad gamepad;
    FeedbackOverlay feedback;
    UiIcons icons;
    TeamChatSession team_chat;
    CombatModelLibrary combat_models;
    std::vector<std::string> destinations;
    std::string travel_request;
    std::optional<CombatModelId> ai_test_checkpoint_model;

  private:
    void create_graphics();
    void destroy_graphics();
    void set_vsync(bool enabled);
    void apply_fullscreen(bool enabled);
    void present();
    void draw_fast_forward_status(const char *heading, const std::string &progress, const std::string &resume_hint);

    SDL_Window *window_ = nullptr;
    SDL_GLContext context_ = nullptr;
    bool sdl_ = false, imgui_ = false, imgui_gl_ = false, icon_installed_ = false;
    bool swallow_console_text_ = false;
    bool allow_fullscreen_ = false;
    std::optional<bool> pending_fullscreen_;
    SDL_Point windowed_size_{};
    GraphicsHardware graphics_hardware_;
    std::string graphics_renderer_;
    std::shared_ptr<const AudioBank> battle_audio_;
    std::future<std::shared_ptr<const AudioBank>> pending_battle_audio_;
    bool vsync_ = false;
    std::uint64_t frame_period_ns_ = 0, next_frame_ns_ = 0;
    struct FrameSample {
        double elapsed_ms, tick_ms;
        std::uint64_t tick;
    };
    std::array<FrameSample, 180> recent_frames_{};
    std::size_t frame_samples_ = 0;
    double frame_readout_ms_ = 0, frame_window_ms_ = 0;
    unsigned frame_window_count_ = 0;
    SDL_LogOutputFunction previous_log_ = nullptr;
    void *previous_log_context_ = nullptr;
    struct LogHistory;
    std::unique_ptr<LogHistory> logs_;
    struct PlatformUi;
    std::unique_ptr<PlatformUi> platform_;
    std::filesystem::path assets_;
    std::unique_ptr<RmlHost> rml_;
    std::unique_ptr<ContentInterface> interface_;
    static void SDLCALL log_output(void *context, int category, SDL_LogPriority priority, const char *message);
};

} // namespace curved
