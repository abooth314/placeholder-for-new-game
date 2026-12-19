#pragma once
#include "native_host.hpp"
#include "policy.hpp"
#include <RmlUi/Core.h>
#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <unordered_map>

namespace curved::interface_ui {
class Presentation : public Rml::EventListener {
  public:
    Presentation(Rml::Context &context, Package package, NativeHost &host);
    ~Presentation() override;
    void dispatch(const Json &event);
    void flush();
    bool input(SDL_Window *window, SDL_Event &event, bool defer = false);
    void update_input(std::uint64_t now);
    void cancel_input() { reset_navigation(); }
    void enqueue(Json event);
    void visible(bool value);
    void ProcessEvent(Rml::Event &event) override;
    void activate(std::string_view id, bool defer = false);
    void edit(std::string_view id, std::string_view value, bool defer = false);
    void navigate(bool forward);
    std::string document() const { return active_; }
    Json geometry() const;
    const Json &last_plan() const { return last_plan_; }
    std::size_t mutations() const { return mutations_; }
    bool captures_key() const { return captures_key_; }
    bool hit_test(float x,float y) const;
  private:
    struct Page { Rml::ElementDocument *document = nullptr; std::unordered_map<std::string, std::string> values; };
    void apply(const Json &plan);
    Rml::Element *element(std::string_view id) const;
    Json action(Rml::Element *element, bool change) const;
    void reset_navigation();
    void controller_direction();
    void controller_move();
    Rml::Context &context_;
    Package package_;
    Policy policy_;
    NativeHost &host_;
    std::map<std::string, Page> pages_;
    std::deque<Json> events_;
    std::string active_;
    Json last_plan_;
    bool applying_ = false, captures_key_ = false;
    SDL_JoystickID navigation_pad_ = 0;
    std::array<Sint16, 2> navigation_stick_{};
    std::array<bool, 4> navigation_dpad_{};
    SDL_Scancode navigation_direction_ = SDL_SCANCODE_UNKNOWN;
    std::uint64_t navigation_repeat_ = 0;
    std::size_t mutations_ = 0;
};
} // namespace curved::interface_ui
