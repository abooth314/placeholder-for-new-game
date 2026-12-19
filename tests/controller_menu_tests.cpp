#include "app/runtime.hpp"
#include "app/settings.hpp"
#include "app/window_thread.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface_settings.hpp"
#include "ui/ui.hpp"
#include <SDL3/SDL_opengl.h>
#include <imgui.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace curved;
namespace fs = std::filesystem;
using Json = nlohmann::json;
namespace {
unsigned checks = 0;
void require(bool value, const char *message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
struct VirtualPad {
    SDL_JoystickID id = 0;
    SDL_Joystick *joystick = nullptr;
    SDL_Gamepad *opened = nullptr;
    VirtualPad() {
        on_window_thread([&] {
            SDL_VirtualJoystickDesc desc{};
            SDL_INIT_INTERFACE(&desc);
            desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
            desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
            desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
            desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
            desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
            desc.name = "Title menu virtual Xbox-layout controller";
            desc.vendor_id = 0xf00d;
            desc.product_id = 0x0001;
            id = SDL_AttachVirtualJoystick(&desc);
            joystick = id ? SDL_OpenJoystick(id) : nullptr;
            if (joystick) {
                SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
                SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
                SDL_UpdateJoysticks();
            }
        });
        require(joystick != nullptr, "Attach a virtual controller before the title's first frame");
    }
    void open() {
        // The runtime may own the user's physical controller. Open only this
        // fixture as well so test input never depends on hardware ordering.
        opened = SDL_OpenGamepad(id);
        require(opened != nullptr, "Open the isolated menu fixture");
    }
    void button(SDL_GamepadButton button, bool value) {
        on_window_thread([&] { SDL_SetJoystickVirtualButton(joystick, button, value); SDL_UpdateJoysticks(); });
    }
    void stick(Sint16 x, Sint16 y) {
        on_window_thread([&] {
            SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, x);
            SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, y);
            SDL_UpdateJoysticks();
        });
    }
    void detach() {
        if (opened) { SDL_CloseGamepad(opened); opened = nullptr; }
        on_window_thread([&] {
            if (joystick) SDL_CloseJoystick(joystick);
            if (id) SDL_DetachVirtualJoystick(id);
        });
        joystick = nullptr; id = 0;
    }
    ~VirtualPad() { detach(); }
};
int run(const fs::path &root, const fs::path &output, const fs::path &state, bool virtual_only) {
    try {
        fs::create_directories(output);
        fs::create_directories(state);
        AppRuntime runtime;
        Input input;
        Settings settings;
        settings.master = .8f;
        settings.mute = false;
        settings.character_first_person = false;
        if (virtual_only) SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0xf00d/0x0001");
        runtime.initialize({.width = 1280, .height = 800, .hidden = true, .silent_audio = true}, root / "assets");
        Json hardware = Json::array();
        int count = 0;
        auto *ids = SDL_GetGamepads(&count);
        for (int i = 0; i < count; ++i) hardware.push_back({{"id", ids[i]}, {"name", SDL_GetGamepadNameForID(ids[i])}});
        SDL_free(ids);
        VirtualPad pad;
        SDL_JoystickID fixture_id = pad.id;
        unsigned admitted = 0;
        const auto frame = [&] {
            SDL_Event event{};
            while (runtime.poll(event)) {
                if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && event.gaxis.which != fixture_id) continue;
                if ((event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) &&
                    event.gbutton.which != fixture_id) continue;
                runtime.route_event(event, input);
            }
            runtime.new_frame();
            configure_ui_scale(1);
            ImGui::NewFrame();
            runtime.content_ui().frame("title-controller-test", "frontend", [&] {
                auto view = observe_interface_settings(settings, input, runtime);
                view["capabilities"] = {"settings.apply"};
                view["session"] = {{"started", false}, {"label", "Title controller test"}};
                view["sessions"] = Json::array({{{"id", "test:field"}, {"label", "Fixture field"},
                    {"description", "Controller menu input qualification"}, {"rules", "Fixture"}}});
                return view;
            }, [&](const Json &request) {
                require(request.at("type") == "settings.apply", "Only the real preference owner receives fixture commands");
                apply_interface_settings(request.at("values"), settings, runtime);
                ++admitted;
                return Json{{"accepted", true}, {"message", ""}};
            }, 1);
            if (!runtime.content_ui().error().empty())
                std::ofstream(output / "failure-geometry.json") << runtime.content_ui().geometry().dump(2);
            require(runtime.content_ui().error().empty(), "The stock title package renders without a bridge error");
            ImGui::Render();
            glViewport(0, 0, 1280, 800);
            glClearColor(.04f, .07f, .05f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            runtime.draw_content_ui();
        };
        const auto focus = [&] { return runtime.content_ui().geometry().at("focus").get<std::string>(); };
        const auto tap = [&](SDL_GamepadButton button) { pad.button(button, true); frame(); pad.button(button, false); frame(); };
        const auto seek = [&](std::string_view id) {
            for (unsigned i = 0; i < 64 && focus() != id; ++i) tap(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
            require(focus() == id, "Controller traversal reaches the requested visible control");
        };
        frame();
        require(runtime.gamepad.id() != 0, "The first title frame opens a controller without sampling gameplay");
        const bool owns_fixture = runtime.gamepad.id() == pad.id;
        if (virtual_only) require(owns_fixture, "The isolated run discovers only its own virtual pad");
        pad.open(); frame();
        require(focus() == "title-battlefields", "A cold title focuses its first action");
        Renderer::screenshot(output / "01-title.bmp", 1280, 800);
        pad.stick(0, 3000); frame();
        require(focus() == "title-battlefields", "Stick drift stays inside the menu dead zone");
        pad.stick(0, 26000); frame();
        require(focus() == "title-models", "The left stick advances the cold title");
        pad.stick(0, 22000); frame();
        require(focus() == "title-models", "A held stick does not skip actions before the repeat delay");
        SDL_Delay(420); frame();
        require(focus() == "title-lobby", "Holding the left stick repeats menu traversal");
        pad.stick(0, 0); frame();
        const auto released_focus = focus();
        SDL_Delay(130); frame();
        require(focus() == released_focus, "Centering the stick stops traversal");
        tap(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        require(focus() == "title-settings", "The D-pad shares title navigation");
        Renderer::screenshot(output / "02-title-controller-focus.bmp", 1280, 800);
        pad.button(SDL_GAMEPAD_BUTTON_SOUTH, true); frame();
        if (owns_fixture) require(runtime.gamepad.sample(false).hit(Action::Possess), "Menu-frame discovery preserves gameplay button edges");
        pad.button(SDL_GAMEPAD_BUTTON_SOUTH, false); frame();
        require(runtime.content_ui().document() == "settings", "A opens the selected title action");
        tap(SDL_GAMEPAD_BUTTON_EAST);
        require(runtime.content_ui().document() == "title" && focus() == "title-settings", "B returns to the original title focus");
        tap(SDL_GAMEPAD_BUTTON_SOUTH);
        seek("open-audio"); tap(SDL_GAMEPAD_BUTTON_SOUTH);
        require(runtime.content_ui().document() == "audio", "Controller-only input opens Audio settings");
        seek("setting-master"); tap(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        require(settings.master == .8f, "Controller slider edits remain drafts until Apply");
        seek("checkbox-mute"); tap(SDL_GAMEPAD_BUTTON_SOUTH);
        seek("apply-settings"); tap(SDL_GAMEPAD_BUTTON_SOUTH);
        require(settings.master < .8f && settings.master > .77f && settings.mute && admitted == 1,
                "Controller slider and checkbox changes reach validated native settings");
        Renderer::screenshot(output / "03-controller-audio.bmp", 1280, 800);
        tap(SDL_GAMEPAD_BUTTON_EAST); seek("open-graphics"); tap(SDL_GAMEPAD_BUTTON_SOUTH);
        seek("setting-camera"); tap(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        tap(SDL_GAMEPAD_BUTTON_SOUTH); tap(SDL_GAMEPAD_BUTTON_DPAD_UP); tap(SDL_GAMEPAD_BUTTON_SOUTH);
        tap(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        require(!settings.character_first_person, "Controller selector edits remain drafts");
        tap(SDL_GAMEPAD_BUTTON_SOUTH); tap(SDL_GAMEPAD_BUTTON_EAST);
        require(runtime.content_ui().document() == "graphics", "B closes a selector before leaving its page");
        seek("apply-settings"); tap(SDL_GAMEPAD_BUTTON_SOUTH);
        require(settings.character_first_person && admitted == 2, "Controller selectors reach the native preference owner");
        Renderer::screenshot(output / "04-controller-graphics.bmp", 1280, 800);
        tap(SDL_GAMEPAD_BUTTON_EAST); tap(SDL_GAMEPAD_BUTTON_START);
        require(runtime.content_ui().document() == "title", "Start backs out to the title");
        pad.stick(0, 26000); frame();
        SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST; runtime.route_event(lost, input); frame();
        const auto unfocused = focus();
        SDL_Delay(420); frame();
        require(focus() == unfocused, "Window focus loss cancels held menu navigation");
        pad.stick(0, 0); frame();
        pad.stick(0, 26000); frame();
        runtime.console.set_open(true); frame();
        const auto behind_console = focus();
        SDL_Delay(420); frame();
        require(focus() == behind_console, "Opening the console cancels navigation behind its input capture");
        runtime.console.set_open(false);
        pad.stick(0, 0); frame();
        pad.stick(0, -26000); frame();
        pad.detach(); frame();
        if (owns_fixture) require(runtime.gamepad.id() == 0, "The title releases an unplugged controller without gameplay sampling");
        const auto unplugged = focus();
        SDL_Delay(420); frame();
        require(focus() == unplugged, "Unplugging cancels held menu traversal");
        VirtualPad replacement; fixture_id = replacement.id; frame();
        if (owns_fixture) require(runtime.gamepad.id() == replacement.id, "A controller reconnected at the title is opened automatically");
        replacement.open(); frame();
        // Exercise actual post-hot-plug SDL button events, without semantic UI injection.
        replacement.button(SDL_GAMEPAD_BUTTON_DPAD_DOWN, true); frame();
        replacement.button(SDL_GAMEPAD_BUTTON_DPAD_DOWN, false); frame();
        require(focus() != unplugged, "A reconnected controller can navigate the title");
        settings.save(state / "settings.json", input);
        const Json receipt = {{"success", true}, {"checks", checks}, {"hardware_detected", hardware},
            {"automatic_fixture_discovery", owns_fixture}, {"separate_window_thread", has_window_thread()},
            {"virtual_only", virtual_only},
            {"native_settings_commands", admitted}, {"physical_button_test", false}};
        std::ofstream(output / "result.json") << receipt.dump(2);
        std::cout << "PASS: " << checks << " controller/title checks, hardware detected: " << hardware.dump() << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
} // namespace
int main(int argc, char **argv) {
    if (argc != 4 && argc != 5) { std::cerr << "Expected repository, managed evidence and registered C-state paths, optionally --virtual-only\n"; return 1; }
    const auto root = fs::absolute(argv[1]), output = fs::absolute(argv[2]), state = fs::absolute(argv[3]);
    return run_with_window_thread(true, [&] { return run(root, output, state, argc == 5 && std::string_view(argv[4]) == "--virtual-only"); });
}
