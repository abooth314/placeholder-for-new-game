#include "app/runtime.hpp"
#include "ui/battle_score.hpp"
#include "ui/arena_lobby.hpp"
#include "ui/character_hud.hpp"
#include "ui/map_marker.hpp"
#include "ui/ref_id.hpp"
#include "ui/ui.hpp"
#include <algorithm>
#include <array>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <imgui_internal.h>
#include <iostream>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>

using namespace curved;
namespace fs = std::filesystem;
static unsigned assertions = 0;
static void require(bool value, const char *message) {
    ++assertions;
    if (!value)
        throw std::runtime_error(message);
}
static void near(double actual, double expected, double tolerance, const char *message) {
    require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance, message);
}
static void fps_readout() {
    AppRuntime runtime;
    for (int i = 0; i < 600; ++i) {
        runtime.observe_frame(i % 2 == 0 ? 1. : 1.5);
        if (i < 599)
            require(runtime.frame_readout_ms() == 0, "FPS waits for a complete wall-time window");
    }
    near(runtime.frame_readout_ms(), 1.25, 1e-9, "FPS averages raw duration across a high-refresh window");
    for (int i = 0; i < 74; ++i)
        runtime.observe_frame(10.);
    near(runtime.frame_readout_ms(), 1.25, 1e-9, "FPS remains steady between display updates");
    runtime.observe_frame(10.);
    near(runtime.frame_readout_ms(), 10., 1e-9, "FPS picks up a sustained rate change in the next window");
}
static void write_file(const fs::path &path, const std::string &content) {
    std::ofstream file(path);
    file << content;
    require(static_cast<bool>(file), "write UI test fixture under project output");
}
static void settings(const fs::path &output) {
    Input original_input;
    require(original_input.binding(Action::Jump) == SDL_SCANCODE_SPACE &&
                original_input.binding(Action::Pause) == SDL_SCANCODE_F6,
            "jump and pause have distinct discoverable defaults");
    require(original_input.binding(Action::FirstPerson) == SDL_SCANCODE_F1,
            "first-person action has its independent default binding");
    require(original_input.set_binding(Action::FirstPerson, SDL_SCANCODE_F2),
            "first-person binding accepts a user preference");
    Settings original;
    require(original.mouse_aim_sensitivity == 1.f && original.controller_aim_sensitivity == 1.f,
            "new profiles retain the original mouse and controller look speeds");
    original.mouse_aim_sensitivity = .45f;
    original.controller_aim_sensitivity = 1.75f;
    require(original.overhead_resource_bars, "overhead resource bars are enabled for a new profile");
    original.ui_scale = 1.65f;
    original.speed = 2;
    original.seed = 9231;
    original.overhead_resource_bars = false;
    original.combat_ai_faction = 1;
    original.teams["core:iron"] = {combat_ai::Mode::Learn, std::vector<std::string>{"core:archer"}};
    original.teams["core:ashen"] = {combat_ai::Mode::Frozen, std::vector<std::string>{}};
    const auto path = output / "scale roundtrip.json";
    original.save(path, original_input);
    Input restored_input;
    Settings restored;
    restored.load(path, restored_input);
    require(restored.error.empty(), "current settings load without errors");
    near(restored.ui_scale, 1.65, 1e-5, "readability multiplier round-trips");
    near(restored.mouse_aim_sensitivity, .45, 1e-5, "mouse aim sensitivity round-trips");
    near(restored.controller_aim_sensitivity, 1.75, 1e-5, "controller aim sensitivity round-trips");
    require(restored.seed == original.seed && restored.speed == original.speed &&
                !restored.overhead_resource_bars && restored.combat_ai_faction == 1 &&
                restored_input.binding(Action::FirstPerson) == SDL_SCANCODE_F2,
            "readability persistence preserves other settings and first-person binding");
    const auto &iron = restored.teams.at("core:iron"), &ashen = restored.teams.at("core:ashen");
    require(iron.mode == combat_ai::Mode::Learn && iron.classes && *iron.classes == std::vector<std::string>{"core:archer"} &&
            ashen.mode == combat_ai::Mode::Frozen && ashen.classes && ashen.classes->empty(),
            "per-faction mode, class whitelist, or explicit None did not round-trip");
    for (float endpoint : {.75f, 2.f}) {
        original.ui_scale = endpoint;
        original.save(path, original_input);
        restored.load(path, restored_input);
        require(restored.error.empty(), "readability range endpoints are valid");
        near(restored.ui_scale, endpoint, 1e-6, "readability range endpoints persist");
    }

    Input old_input;
    old_input.set_binding(Action::Possess, SDL_SCANCODE_Z);
    std::string legacy = "{\"schema\":1,\"health_bars\":true,\"battleground_health_bars\":false,\"bindings\":[";
    for (unsigned i = 0; i < 19; ++i)
        legacy += (i ? "," : "") + std::to_string(i == static_cast<unsigned>(Action::Pause)
                                                      ? SDL_SCANCODE_SPACE
                                                      : old_input.binding(static_cast<Action>(i)));
    legacy += "]}";
    const auto legacy_path = output / "legacy.json";
    write_file(legacy_path, legacy);
    Settings legacy_settings;
    Input legacy_bindings;
    legacy_settings.load(legacy_path, legacy_bindings);
    require(legacy_settings.error.empty() && legacy_settings.ui_scale == 1.f &&
                legacy_settings.mouse_aim_sensitivity == 1.f && legacy_settings.controller_aim_sensitivity == 1.f &&
                legacy_bindings.binding(Action::Possess) == SDL_SCANCODE_Z &&
                legacy_bindings.binding(Action::FirstPerson) == SDL_SCANCODE_F1 &&
                legacy_bindings.binding(Action::Jump) == SDL_SCANCODE_SPACE &&
                legacy_bindings.binding(Action::Pause) == SDL_SCANCODE_F6,
            "older settings retain custom controls and migrate old Space pause to jumping");
    require(legacy_settings.overhead_resource_bars,
            "the old battleground default gives way to the shared resource bar preference");
    Input old_hud_input;
    require(old_hud_input.set_binding(Action::Possess, SDL_SCANCODE_LALT), "older profile uses Left Alt");
    std::string old_hud = "{\"schema\":1,\"bindings\":[";
    for (unsigned i = 0; i < static_cast<unsigned>(Action::HudCursor); ++i)
        old_hud += (i ? "," : "") + std::to_string(old_hud_input.binding(static_cast<Action>(i)));
    old_hud += "]}";
    const auto old_hud_path = output / "before-hud-cursor.json";
    write_file(old_hud_path, old_hud);
    Settings old_hud_settings;
    Input migrated_hud_input;
    old_hud_settings.load(old_hud_path, migrated_hud_input);
    require(old_hud_settings.error.empty() && migrated_hud_input.binding(Action::Possess) == SDL_SCANCODE_LALT &&
                migrated_hud_input.binding(Action::HudCursor) == SDL_SCANCODE_RALT,
            "adding the HUD cursor preserves a player's existing Left Alt binding");
    original_input.set_binding(Action::Pause, SDL_SCANCODE_F9);
    original_input.set_binding(Action::Jump, SDL_SCANCODE_J);
    original.save(path, original_input);
    restored.load(path, restored_input);
    require(restored.error.empty() && restored_input.binding(Action::Pause) == SDL_SCANCODE_F9 &&
                restored_input.binding(Action::Jump) == SDL_SCANCODE_J,
            "current custom jump and pause bindings round-trip independently");

    const auto invalid_path = output / "invalid.json";
    for (const char *invalid : {"0.74", "2.01", "null", "\"large\"", "1e999"}) {
        write_file(invalid_path,
                   std::string("{\"schema\":1,\"master\":0.9,\"speed\":1,\"ui_scale\":") + invalid + "}");
        Settings guarded;
        guarded.ui_scale = 1.25f;
        guarded.master = .17f;
        guarded.speed = 4;
        Input guarded_input;
        guarded_input.set_binding(Action::FirstPerson, SDL_SCANCODE_F2);
        guarded.load(invalid_path, guarded_input);
        require(!guarded.error.empty(), "invalid readability multiplier is rejected");
        require(guarded.ui_scale == 1.25f && guarded.master == .17f && guarded.speed == 4 &&
                    guarded_input.binding(Action::FirstPerson) == SDL_SCANCODE_F2,
                "a rejected settings load preserves the whole published preference state");
    }

    for (const auto *key : {"mouse_aim_sensitivity", "controller_aim_sensitivity"}) {
        for (const auto *invalid : {"0.24", "3.01", "null", "\"fast\""}) {
            write_file(invalid_path, std::string("{\"schema\":1,\"") + key + "\":" + invalid + "}");
            Settings guarded;
            guarded.mouse_aim_sensitivity = .5f;
            guarded.controller_aim_sensitivity = 2.f;
            Input guarded_input;
            require(guarded.load(invalid_path, guarded_input) == SettingsLoad::Rejected &&
                        guarded.mouse_aim_sensitivity == .5f && guarded.controller_aim_sensitivity == 2.f,
                    "invalid sensitivity is rejected without changing the published profile");
        }
    }
    for (const float endpoint : {Settings::minimum_aim_sensitivity, Settings::maximum_aim_sensitivity}) {
        original.mouse_aim_sensitivity = original.controller_aim_sensitivity = endpoint;
        original.save(path, original_input);
        require(restored.load(path, restored_input) == SettingsLoad::Loaded &&
                    restored.mouse_aim_sensitivity == endpoint && restored.controller_aim_sensitivity == endpoint,
                "both sensitivity range endpoints persist");
    }

    Input semantic;
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = SDL_SCANCODE_F1;
    semantic.event(event, false);
    require(semantic.pressed(Action::FirstPerson) && !semantic.pressed(Action::Focus),
            "first-person key emits its own semantic action without stealing battle focus");
    semantic.event(event, true);
    require(!semantic.pressed(Action::FirstPerson) && !semantic.down(Action::FirstPerson),
            "captured menu/text input suppresses first-person camera commands");
    event.key.scancode = SDL_SCANCODE_SPACE;
    semantic.event(event, false);
    require(semantic.pressed(Action::Jump) && !semantic.pressed(Action::Pause),
            "Space delivers a jump edge without pausing gameplay");
    semantic.event(event, true);
    require(!semantic.pressed(Action::Jump), "captured menu/text input suppresses jump commands");

    Input rebinding;
    rebinding.rebind(Action::Forward);
    AppRuntime runtime;
    event.key.scancode = SDL_SCANCODE_S;
    require(runtime.route_event(event, rebinding) == AppRuntime::EventRoute::Scene && rebinding.event(event, true) &&
                rebinding.binding(Action::Forward) == SDL_SCANCODE_S &&
                rebinding.binding(Action::Back) == SDL_SCANCODE_W,
            "captured keys swap conflicting bindings without triggering gameplay");
    Input profile;
    Input temporary = profile;
    require(temporary.set_binding(Action::Activate, SDL_SCANCODE_E) &&
                temporary.binding(Action::OrbitRight) == SDL_SCANCODE_UNKNOWN,
            "battlefield fixture can supply its temporary interaction binding");
    temporary.rebind(Action::Jump);
    event.key.scancode = SDL_SCANCODE_J;
    require(temporary.rebind_event(event, profile) == RebindResult::Changed &&
                profile.binding(Action::OrbitRight) == SDL_SCANCODE_E &&
                profile.binding(Action::Activate) == SDL_SCANCODE_UNKNOWN &&
                profile.binding(Action::Jump) == SDL_SCANCODE_J,
            "a battlefield rebind preserves unrelated saved keys and temporary interaction defaults");
    temporary.rebind(Action::Activate);
    event.key.scancode = SDL_SCANCODE_E;
    require(temporary.rebind_event(event, profile) == RebindResult::Changed &&
                profile.binding(Action::Activate) == SDL_SCANCODE_E &&
                profile.binding(Action::OrbitRight) == SDL_SCANCODE_UNKNOWN,
            "explicitly choosing a temporary key persists it and swaps its saved conflict");
    temporary.rebind(Action::Jump);
    event.key.scancode = SDL_SCANCODE_ESCAPE;
    require(temporary.rebind_event(event, profile) == RebindResult::Cancelled &&
                profile.binding(Action::Jump) == SDL_SCANCODE_J,
            "cancelling a battlefield rebind leaves the saved profile unchanged");
    rebinding.rebind(Action::Jump);
    event.key.scancode = SDL_SCANCODE_ESCAPE;
    require(runtime.route_event(event, rebinding) == AppRuntime::EventRoute::Scene && rebinding.event(event, true) &&
                !rebinding.binding() && rebinding.binding(Action::Jump) == SDL_SCANCODE_SPACE,
            "Escape cancels a pending binding without changing the key");
    rebinding.rebind(Action::Jump);
    event.key.scancode = SDL_SCANCODE_F10;
    require(runtime.route_event(event, rebinding) == AppRuntime::EventRoute::Scene && rebinding.event(event, true) &&
                !rebinding.binding() && rebinding.binding(Action::Jump) == SDL_SCANCODE_SPACE && !runtime.feedback.open(),
            "reserved F10 is not assigned and does not open feedback during binding capture");

    for (bool first_person : {false, true}) {
        CameraRig baseline, slow, fast;
        baseline.first_person = slow.first_person = fast.first_person = first_person;
        baseline.yaw = slow.yaw = fast.yaw = 0.;
        baseline.pitch = slow.pitch = fast.pitch = first_person ? 0. : .6;
        baseline.orbit(12, 8);
        slow.orbit(12, 8, false, .5);
        fast.orbit(12, 8, false, 2.);
        near(slow.yaw, baseline.yaw * .5, 1e-12, "sensitivity scales horizontal look");
        near(fast.yaw, baseline.yaw * 2., 1e-12, "higher sensitivity scales horizontal look");
        const auto origin = first_person ? 0. : .6;
        near(slow.pitch - origin, (baseline.pitch - origin) * .5, 1e-12,
             "sensitivity scales vertical look in both character camera modes");
        near(fast.pitch - origin, (baseline.pitch - origin) * 2., 1e-12,
             "higher sensitivity scales vertical look in both character camera modes");
    }
}
static void camera_frame(const Camera &camera) {
    require(h3::valid(camera.position), "first-person eye remains a valid hyperboloid point");
    const std::array axes{camera.right, camera.up, camera.forward};
    for (const auto axis : axes) {
        near(h3::dot(camera.position, axis), 0, 1e-9, "first-person axis remains tangent at its eye");
        near(h3::norm(axis), 1, 1e-9, "first-person axis keeps unit tangent length");
    }
    for (unsigned i = 0; i < axes.size(); ++i)
        for (unsigned j = i + 1; j < axes.size(); ++j)
            near(h3::dot(axes[i], axes[j]), 0, 1e-9, "first-person frame stays orthogonal");
}
static void first_person() {
    for (double radius : {30., 48., 100.}) {
        const h3::Space space(radius);
        for (const auto eye : {space.point(0, 0, 1.75), space.point(24, .7, 3), space.point(50, 2.1, 9)}) {
            CameraRig rig;
            rig.target = eye;
            rig.pitch = .61;
            rig.yaw = -.37;
            rig.distance = 14;
            const double orbit_fov = rig.view(space, 1.5).fov;
            rig.toggle_first_person();
            require(rig.first_person && !rig.free, "first-person switch leaves free flight");
            for (int step = 0; step < 16; ++step) {
                rig.orbit(17, step % 2 ? -63 : 41);
                const auto camera = rig.view(space, 1.5);
                camera_frame(camera);
                near(space.dist(camera.position, eye), 0, 1e-7,
                     "looking in first person never moves the intrinsic eye");
                require(camera.fov > orbit_fov, "first-person view has the wider eye-level field of view");
                const auto aim = space.exp(camera.position, camera.forward * 7);
                const auto projected = CameraRig::project(aim, camera, 960, 640);
                require(projected.visible, "a point on the first-person forward ray remains visible");
                near(projected.x, 480, 1e-7,
                     "first-person forward ray projects to logical viewport center X");
                near(projected.y, 320, 1e-7,
                     "first-person forward ray projects to logical viewport center Y");
            }
            rig.toggle_first_person();
            require(!rig.first_person, "second camera toggle returns to orbit");
            near(rig.pitch, .61, 1e-12, "orbit pitch survives first-person look input");
            near(rig.distance, 14, 1e-12, "orbit zoom survives first-person switching");
            rig.toggle_first_person();
            rig.focus(eye, 22);
            require(!rig.first_person && !rig.free, "focusing an object exits eye-level control");
            rig.toggle_first_person();
            rig.overview(eye, space);
            require(!rig.first_person && !rig.free, "overview restores the spectator camera");
        }
    }
    for (double radius : {30., 48., 100.}) {
        const h3::Space space(radius);
        CameraRig rig;
        rig.target = space.point(20, .7, 2);
        rig.toggle_free(space, 1.5);
        rig.move(space, 0, -100, 0);
        require(rig.keep_above(space, 4.4, 1.5), "free camera corrects an attempted underground position");
        auto view = rig.view(space, 1.5);
        require(space.height(view.position) >= 4.4 - 1e-7,
                "free camera ground guard retains a physical clearance");
        camera_frame(view);
        require(!rig.keep_above(space, 4.4 - 1e-6, 1.5),
                "a safe camera does not drift upward on repeated frames");
        rig.focus(space.point(0, 0, 2), 12);
        rig.follow = true;
        const auto held_target = rig.target;
        rig.move(space, 0, 0, 0);
        require(rig.follow && rig.target.t == held_target.t && rig.target.x == held_target.x &&
                    rig.target.y == held_target.y && rig.target.z == held_target.z,
                "idle camera input preserves following and the exact terrain rebase key");
        rig.pitch = .17;
        rig.keep_above(space, 6, 1.5);
        require(space.height(rig.view(space, 1.5).position) >= 6 - 1e-7,
                "orbit ground guard raises pitch rather than descending through terrain");
    }
}
struct ImGuiFixture {
    ImGuiContext *context = ImGui::CreateContext();
    UiIcons icons;
    explicit ImGuiFixture(const fs::path &assets) {
        auto &io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.DisplaySize = {1440, 900};
        io.DeltaTime = 1.f / 60;
        ImFontConfig font;
        font.SizePixels = 26;
        io.Fonts->AddFontDefault(&font);
        icons.load(*io.Fonts, assets);
        require(io.Fonts->Build(), "headless UI font atlas builds at the application's raster size");
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
    }
    ~ImGuiFixture() {
        if (context->WithinFrameScope)
            ImGui::EndFrame();
        ImGui::DestroyContext(context);
    }
};
static void scale_idempotence() {
    configure_ui_scale(1);
    const auto baseline = ImGui::GetStyle();
    for (int repeat = 0; repeat < 8; ++repeat)
        for (float scale : {1.f, 1.5f, 2.f, 1.5f, 1.f}) {
            configure_ui_scale(scale);
            configure_ui_scale(scale);
            const auto &style = ImGui::GetStyle();
            near(style.WindowPadding.x, baseline.WindowPadding.x * scale, 1e-6,
                 "repeated UI scaling does not compound window padding");
            near(style.FramePadding.y, std::floor(baseline.FramePadding.y * scale), 1e-6,
                 "repeated UI scaling does not compound control padding");
            near(style.ScrollbarSize, baseline.ScrollbarSize * scale, 1e-6,
                 "readability scaling keeps scrollbars proportional");
            ImGui::NewFrame();
            near(ImGui::GetFontSize(), 20 * scale, 1e-5,
                 "text reaches the intended readable size after repeated resizing");
            ImGui::Begin("Readability probe");
            ImGui::TextUnformatted("A readable interface survives repeated resolution changes.");
            ImGui::End();
            ImGui::Render();
        }
}
static void shared_hud_scale() {
    struct Case {
        float width, height, readability, font, geometry;
    };
    for (const auto &sample :
         {Case{1440, 900, 1, 17, 1}, Case{960, 640, 1, 15, .77f}, Case{960, 640, 1.5f, 20, 1.155f},
          Case{2560, 1440, 1, 25, 1.48f}, Case{3840, 2160, 2, 50, 2.96f}}) {
        const float scale = hud_viewport_scale(sample.width, sample.height, sample.readability);
        near(scale, sample.geometry, 1e-5, "all battlefields use Coppermere's viewport/readability policy");
        configure_hud_scale(scale);
        configure_hud_scale(scale);
        near(ImGui::GetStyle().WindowPadding.x, 13 * sample.geometry, 1e-4,
             "the shared HUD keeps Coppermere's compact padding without compounding it");
        ImGui::NewFrame();
        // ImGui snaps its final font size to whole pixels for the native font rasterizer.
        near(ImGui::GetFontSize(), sample.font, 1e-4,
             "native HUD text reaches the Coppermere baseline while preserving readability scaling");
        ImGui::EndFrame();
    }
    configure_ui_scale(1);
}
struct Metrics {
    ImVec2 position, size;
    int vertices = 0;
    float maximum_scroll = 0;
};
static Metrics frame(UiState &ui, ConsoleOverlay &overlay, World &world, CameraRig &camera, Settings &preferences, ImVec2 viewport,
                     float scale, UiRequests *request = nullptr) {
    auto &io = ImGui::GetIO();
    io.DisplaySize = viewport;
    io.DeltaTime = 1.f / 60;
    configure_ui_scale(scale);
    ImGui::NewFrame();
    const bool menu = ui.menu, console = overlay.open;
    AppRuntime runtime;
    Input input;
    const auto result = console ? draw_console(ui, world, preferences, overlay)
                                : draw_shell(ui, world, camera, preferences, input, runtime);
    ImGui::Render();
    if (request)
        *request = result;
    Metrics metrics;
    const auto *data = ImGui::GetDrawData();
    require(data && data->Valid, "headless shell produces valid ImGui draw data");
    if (!menu && !console)
        return metrics;
    metrics.vertices = data->TotalVtxCount;
    require(metrics.vertices > 0, "visible shell has nonempty geometry");
    bool finite_vertices = true, bounded_clips = true;
    for (const auto *list : data->CmdLists) {
        for (const auto &vertex : list->VtxBuffer)
            finite_vertices &= std::isfinite(vertex.pos.x) && std::isfinite(vertex.pos.y);
        for (const auto &command : list->CmdBuffer) {
            const auto clip = command.ClipRect;
            bounded_clips &= std::isfinite(clip.x + clip.y + clip.z + clip.w) && clip.x <= clip.z &&
                             clip.y <= clip.w && clip.x >= -1 && clip.y >= -1 && clip.z <= viewport.x + 1 &&
                             clip.w <= viewport.y + 1;
        }
    }
    require(finite_vertices, "all responsive UI vertices remain finite");
    // Scrolled text vertices may lie outside a window; its draw-command clip rectangles may not.
    require(bounded_clips, "responsive shell clips stay inside the logical viewport");
    const auto *window = ImGui::FindWindowByName(console ? "Developer console" : "Main menu");
    require(window && window->Active, "expected shell window remains active");
    metrics.position = window->Pos;
    metrics.size = window->Size;
    require(window->Pos.x >= 0 && window->Pos.y >= 0 && window->Size.x > 0 && window->Size.y > 0 &&
                window->Pos.x + window->Size.x <= viewport.x + 1 &&
                window->Pos.y + window->Size.y <= viewport.y + 1,
            "shell bounds fit the logical viewport");
    if (menu)
        require(std::abs(window->Pos.x + window->Size.x * .5f - viewport.x * .5f) < 1 &&
                    std::abs(window->Pos.y + window->Size.y * .5f - viewport.y * .5f) < 1,
                "the session menu remains centered in the viewport");
    if (console) {
        require(window->Size.y <= viewport.y * .45f + 1 && window->Pos.y >= viewport.y * .5f,
                "console preserves the upper world view for click targeting");
    }
    for (const auto *candidate : GImGui->Windows)
        if (candidate->Active && (candidate == window || candidate->RootWindow == window))
            metrics.maximum_scroll = std::max(metrics.maximum_scroll, candidate->ScrollMax.y);
    return metrics;
}

static void shared_session_menu() {
    GameMenuNavigation navigation;
    Settings settings;
    Input input;
    AppRuntime runtime;
    int character_draws = 0, team_draws = 0;
    const SessionMenuOptions options{.window = "Shared session proof", .session = "Fixture",
                                     .started = true, .map = true, .restart = true, .console = true};
    auto frame_menu = [&] {
        ImGui::GetIO().DisplaySize = {1440, 900};
        ImGui::GetIO().DeltaTime = 1.f / 60;
        configure_ui_scale(1);
        ImGui::NewFrame();
        const auto request = draw_session_menu(navigation, options, settings, input, runtime,
            [&] { ++character_draws; ImGui::Button("Fixture character"); },
            [&] { ++team_draws; ImGui::Button("Fixture teams"); });
        ImGui::Render();
        return request;
    };
    auto click = [&](const char *label) {
        auto *parent = ImGui::FindWindowByName(options.window);
        for (auto *candidate : GImGui->Windows)
            if (candidate->Active && candidate->ParentWindow == parent &&
                std::string_view(candidate->Name).find("Menu content") != std::string_view::npos) {
                ImGui::ActivateItemByID(candidate->GetID(label));
                return frame_menu();
            }
        throw std::runtime_error("Missing shared menu body");
    };
    frame_menu();
    require(click("Resume battle").resume, "shared session menu returns the resume request");
    click("Character and team");
    frame_menu();
    require(character_draws == 1 && team_draws == 0, "only the selected mode-owned controls are drawn");
    navigation.show(GameMenuPage::Teams);
    frame_menu();
    require(team_draws == 1, "shared team page calls the mode's team controls");
    navigation.show(GameMenuPage::Actions);
    frame_menu();
    require(click("Watch the battle").watch && click("Battle map").map && click("New battle").restart &&
                click("Developer console").console,
            "available battle actions return their distinct session requests");
    navigation.show(GameMenuPage::Audio);
    frame_menu();
    require(click("Mute audio").save && settings.mute,
            "shared audio controls update the same settings and request persistence");
    navigation.show(GameMenuPage::Settings);
    frame_menu();
    click("Controls");
    require(navigation.page == GameMenuPage::Controls, "shared settings opens the controls page");
    frame_menu();
    settings.mouse_aim_sensitivity = .5f;
    settings.controller_aim_sensitivity = 2.f;
    require(click("Reset aim sensitivity").save && settings.mouse_aim_sensitivity == 1.f &&
                settings.controller_aim_sensitivity == 1.f,
            "reset restores both aim sensitivities and requests persistence");
    auto *parent = ImGui::FindWindowByName(options.window);
    ImGuiWindow *content = nullptr;
    for (auto *candidate : GImGui->Windows)
        if (candidate->Active && candidate->ParentWindow == parent &&
            std::string_view(candidate->Name).find("Menu content") != std::string_view::npos)
            content = candidate;
    require(content != nullptr, "controls page has a scrolling content area");
    ImGui::ActivateItemByID(content->GetID("##mouse-aim-sensitivity"));
    GImGui->NavNextActivateFlags = ImGuiActivateFlags_PreferInput;
    frame_menu();
    ImGui::GetIO().AddInputCharactersUTF8("1.75");
    bool slider_saved = frame_menu().save;
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
    slider_saved |= frame_menu().save;
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
    frame_menu();
    require(slider_saved && std::abs(settings.mouse_aim_sensitivity - 1.75f) < 1e-5f,
            "editing the mouse sensitivity control updates the preference and requests persistence");
    ImGui::SetScrollY(content, 240.f);
    frame_menu();
    frame_menu();
    const auto table_id = ImHashStr("Keyboard actions", 0, content->IDStack.back());
    const int forward_index = static_cast<int>(Action::Forward);
    const auto row_id = ImHashData(&forward_index, sizeof(forward_index), table_id);
    ImGui::ActivateItemByID(ImHashStr("W", 0, row_id));
    frame_menu();
    require(input.pending_action() == Action::Forward, "selecting a visible key starts rebinding that action");
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.scancode = SDL_SCANCODE_S;
    require(runtime.route_event(key, input) == AppRuntime::EventRoute::Scene && input.event(key, true) &&
                input.binding(Action::Forward) == SDL_SCANCODE_S && input.binding(Action::Back) == SDL_SCANCODE_W,
            "a captured key updates the controls page binding and swaps the conflict");
    frame_menu();
    input.rebind(Action::Jump);
    frame_menu();
    ImGui::ActivateItemByID(parent->GetID("Back"));
    frame_menu();
    require(navigation.page == GameMenuPage::Settings && !input.binding(),
            "leaving controls cancels a pending binding");
    navigation.show(GameMenuPage::Root);
    frame_menu();
    require(click("Return to title").exit, "shared session menu returns its exit request");
}

static void shared_character_hud(const fs::path &root, const UiIcons &icons) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    Terrain terrain(catalog.maps.at(0), 8147);
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = false;
    world->reinforce_rate = 0;
    const auto archer = world->spawn("core:archer", 0, terrain.surface(h3::origin()));
    require(archer && world->possess(archer), "shared HUD fixture possesses an Archer");
    Input input;
    auto &io = ImGui::GetIO();
    const auto check_icon_images = [&](const ImGuiWindow &window, int expected) {
        const auto &vertices = window.DrawList->VtxBuffer;
        const auto &atlas = *io.Fonts->TexData;
        int images = 0;
        for (int i = 0; i + 3 < vertices.Size; ++i) {
            const auto *quad = vertices.Data + i;
            const auto width = (quad[2].uv.x - quad[0].uv.x) * atlas.Width;
            const auto height = (quad[2].uv.y - quad[0].uv.y) * atlas.Height;
            if (width < 64 || std::abs(width - height) > .01f ||
                quad[0].uv.y != quad[1].uv.y || quad[0].uv.x != quad[3].uv.x ||
                quad[1].uv.x != quad[2].uv.x || quad[2].uv.y != quad[3].uv.y)
                continue;
            ++images;
            require(std::all_of(quad, quad + 4, [](const ImDrawVert &v) { return v.col == IM_COL32_WHITE; }),
                    "HUD icon artwork uses unmodified texture colors");
            const int x = static_cast<int>((quad[0].uv.x + quad[2].uv.x) * .5f * atlas.Width);
            const int y = static_cast<int>((quad[0].uv.y + quad[2].uv.y) * .5f * atlas.Height);
            const auto *rgba = atlas.Pixels + y * atlas.GetPitch() + x * 4;
            require(rgba[3] == 255 && std::max({rgba[0], rgba[1], rgba[2]}) > std::min({rgba[0], rgba[1], rgba[2]}),
                    "HUD icon atlas retains authored RGB paint");
        }
        require(images == expected, "HUD draws the authored icon for each displayed slot");
    };
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    ImVec2 controls_end{};
    float score_right = 0;
    auto frame_hud = [&] {
        io.DeltaTime = 1.f / 60;
        ImGui::NewFrame();
        const float font = ImGui::GetFontSize(), margin = font * .7f;
        controls_end = {font * 16.5f, font * 4.6f};
        score_right = io.DisplaySize.x - sandbox_minimap_size(font, io.DisplaySize) -
                      ImGui::GetStyle().WindowPadding.x * 2 - margin * 2;
        draw_battle_score(*world, false, controls_end, score_right);
        draw_character_hud(*world, world->possessed(), input, icons, false, true);
        ImGui::Render();
    };
    for (const auto &[viewport, scale] : {std::pair{ImVec2{1440, 900}, 1.f},
                                         std::pair{ImVec2{960, 640}, 2.f},
                                         std::pair{ImVec2{640, 480}, 2.f}}) {
        io.DisplaySize = viewport;
        configure_ui_scale(scale);
        frame_hud();
        frame_hud();
        const auto *resources = ImGui::FindWindowByName("##shared-character-resources");
        const auto *abilities = ImGui::FindWindowByName("##shared-character-abilities");
        require(resources && abilities && resources->Active && abilities->Active,
                "one shared HUD creates the resource and ability panels");
        check_icon_images(*resources, 1);
        check_icon_images(*abilities, 4);
        for (const auto *window : {resources, abilities})
            require(window->Pos.x >= 0 && window->Pos.y >= 0 && window->Size.x > 0 && window->Size.y > 0 &&
                        window->Pos.x + window->Size.x <= viewport.x + 1 &&
                        window->Pos.y + window->Size.y <= viewport.y + 1,
                    "shared player HUD stays within the viewport at large text sizes");
        require(resources->Pos.x + resources->Size.x <= abilities->Pos.x ||
                    abilities->Pos.x + abilities->Size.x <= resources->Pos.x ||
                    resources->Pos.y + resources->Size.y <= abilities->Pos.y ||
                    abilities->Pos.y + abilities->Size.y <= resources->Pos.y,
                "resource bars and abilities do not overlap");
        const float font = ImGui::GetFontSize();
        const float map_size = sandbox_minimap_size(font, viewport);
        const float map_left = viewport.x - map_size - ImGui::GetStyle().WindowPadding.x*2 -
                               std::max(8.f, font*.7f);
        require(abilities->Pos.x + abilities->Size.x <= map_left + 1,
                "the ability bar leaves room for the right-hand minimap");
        const auto *score = ImGui::FindWindowByName("##battle-score");
        require(score && score->Active && score->DrawList->VtxBuffer.Size > 100,
                "the top HUD renders all faction score cards");
        require(score->Pos.x >= 0 && score->Pos.x + score->Size.x <= score_right + 1 &&
                    score->Pos.y + score->Size.y <= viewport.y &&
                    (score->Pos.x >= controls_end.x || score->Pos.y >= controls_end.y),
                "the score cards clear character controls and the minimap at large text sizes");
        if (!(score->Pos.y + score->Size.y <= abilities->Pos.y ||
              abilities->Pos.y + abilities->Size.y <= score->Pos.y))
            std::cerr << "HUD viewport " << viewport.x << "x" << viewport.y << " font=" << font
                      << " score y=" << score->Pos.y << ".." << score->Pos.y + score->Size.y
                      << " resources y=" << resources->Pos.y << ".." << resources->Pos.y + resources->Size.y
                      << " abilities y=" << abilities->Pos.y << ".." << abilities->Pos.y + abilities->Size.y
                      << " abilities width=" << abilities->Size.x << '\n';
        require(score->Pos.y + score->Size.y <= abilities->Pos.y ||
                    abilities->Pos.y + abilities->Size.y <= score->Pos.y,
                "the score cards and abilities have separate rows");
        if (viewport.x >= 960)
            require(score->Pos.y + score->Size.y <= resources->Pos.y,
                    "the score cards clear the resource panel at supported window sizes");
    }
    io.DisplaySize = {1440,900};
    configure_ui_scale(1);
    world->player_intent({});
    frame_hud();
    const auto *abilities = ImGui::FindWindowByName("##shared-character-abilities");
    const float font = ImGui::GetFontSize(), pad = font*.35f, gap = font*.35f;
    const float tile = (abilities->Size.x - pad*2 - gap*3)/4;
    io.AddMousePosEvent(abilities->Pos.x + pad + tile*.5f, abilities->Pos.y + pad + tile*.5f);
    frame_hud();
    const auto *tip = ImGui::FindWindowByName("##Tooltip_00");
    check_icon_images(*abilities, 4);
    require(tip && tip->Active && !catalog.abilities.at("core:concussive_shot").description.empty(),
            "hovering an ability opens its information tooltip from authored content");
    io.AddMouseButtonEvent(0, true);
    frame_hud();
    io.AddMouseButtonEvent(0, false);
    frame_hud();
    world->step();
    require(world->inspect(archer)->primed_arrow && world->inspect(archer)->ability_ready_at[0] > world->time(),
            "a real HUD button click queues the native player ability and cooldown");
    require(world->use_ability(archer, AbilitySlot::LeftBumper) &&
                world->set_actor_value(archer, Value::FocusCurrent, 0),
            "the HUD fixture has a running cooldown and insufficient Focus");
    frame_hud();
    check_icon_images(*abilities, 4);

    const auto cleric = world->spawn("core:cleric", 0, terrain.surface(terrain.space().from_fermi(5, 0)));
    require(cleric && world->possess(cleric) && world->use_secondary(cleric, cleric) &&
                world->damage_absorb(cleric) > 0,
            "a native Ward supplies the HUD's personal absorb amount");
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    frame_hud();
    bool shield_geometry = false;
    for (const auto *list : ImGui::GetDrawData()->CmdLists)
        for (const auto &vertex : list->VtxBuffer)
            shield_geometry |= vertex.col == IM_COL32(146, 201, 241, 195);
    require(shield_geometry, "a full-health Ward produces visible shield overlay geometry");
}

static void overhead_resources(const fs::path &root, const UiIcons &icons) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.at(0);
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 8147);
    const auto &space = terrain.space();
    const auto origin = terrain.surface(h3::origin());
    auto world = std::make_unique<World>(catalog, terrain, false);
    const auto archer = world->spawn("core:archer", 0, origin);
    require(archer && world->teleport(archer, origin), "overhead resource fixture places an archer");

    ImGui::GetIO().DisplaySize = {1440, 900};
    configure_ui_scale(1);
    CameraRig rig;
    rig.focus(space.offset(origin, 0, 1.65, 0), 12);
    const auto camera = rig.view(space, 1440. / 900.);
    UiState ui;
    ui.menu = false;
    Settings preferences;
    preferences.nameplates = false;
    const std::array colors{
        ImGui::ColorConvertFloat4ToU32({health_bar_color[0], health_bar_color[1], health_bar_color[2], 1.f}),
        ImGui::ColorConvertFloat4ToU32({1.f, .48f, 0.f, 1.f}),
        ImGui::ColorConvertFloat4ToU32({.22f, .78f, .77f, 1.f})};
    struct Fill {
        float left = FLT_MAX, right = -FLT_MAX, top = FLT_MAX, bottom = -FLT_MAX;
        float width() const { return right - left; }
    };
    const auto frame = [&] {
        ImGui::NewFrame();
        draw_world_overlays(ui, *world, camera, icons, preferences, false);
        std::array<Fill, 3> fills{};
        for (const auto &vertex : ImGui::GetBackgroundDrawList()->VtxBuffer)
            for (std::size_t row = 0; row < colors.size(); ++row)
                if (vertex.col == colors[row]) {
                    auto &fill = fills[row];
                    fill.left = std::min(fill.left, vertex.pos.x);
                    fill.right = std::max(fill.right, vertex.pos.x);
                    fill.top = std::min(fill.top, vertex.pos.y);
                    fill.bottom = std::max(fill.bottom, vertex.pos.y);
                }
        ImGui::Render();
        return fills;
    };
    const auto full = frame();
    require(full[0].top < full[1].top && full[1].top < full[2].top && full[2].top < FLT_MAX,
            "default overhead bars draw health, Focus and stamina from top to bottom with names off");
    near(full[0].bottom, full[1].top, .01, "health and the secondary resource share an edge");
    near(full[1].bottom, full[2].top, .01, "the secondary resource and stamina share an edge");
    const auto &values = world->inspect(archer)->values;
    require(world->set_actor_value(archer, Value::FocusCurrent, values.effective(Value::MaxFocus) * .5) &&
                world->set_actor_value(archer, Value::StaminaCurrent, values.effective(Value::MaxStamina) * .75),
            "native pool values can be spent independently");
    const auto partial = frame();
    near(partial[0].width(), full[0].width(), .01, "spending Focus and stamina leaves the health fill full");
    near(partial[1].width() / full[1].width(), .5, .04, "the middle fill follows native Focus");
    near(partial[2].width() / full[2].width(), .75, .04, "the bottom fill follows native stamina");

    preferences.overhead_resource_bars = false;
    require(std::ranges::all_of(frame(), [](const Fill &fill) { return fill.top == FLT_MAX; }),
            "the shared toggle hides all overhead pool fills");
}

static void combat_reticle(const fs::path &root, const UiIcons &icons) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.at(0);
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 8147);
    const auto &space = terrain.space();
    const auto origin = terrain.surface(h3::origin());
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = false;
    world->reinforce_rate = 0;
    world->set_relation(0, 1, -1);
    const auto target_position = terrain.surface(space.offset(origin, .74, 0, 12));
    const auto shooter = world->spawn("core:archer", 0, origin);
    const auto target = world->spawn("core:archer", 1, target_position);
    require(shooter && target && world->teleport(shooter, origin) && world->teleport(target, target_position) &&
                world->possess(shooter), "reticle fixture places and possesses the native archer");
    PlayerIntent look;
    look.facing = true;
    world->player_intent(look);
    for (int tick = 0; tick < 20; ++tick)
        world->step();

    constexpr int width = 1440, height = 900;
    ImGui::GetIO().DisplaySize = {width, height};
    configure_ui_scale(1);
    UiState ui;
    ui.menu = false;
    Settings preferences;
    preferences.overhead_resource_bars = false;
    preferences.nameplates = false;
    CameraRig rig;
    rig.first_person = true;
    rig.target = space.offset(origin, 0, CameraRig::eye_height, 0);
    rig.yaw = std::numbers::pi;
    rig.pitch = 0;
    const auto view = rig.view(space, static_cast<double>(width) / height);
    const auto check_frame = [&](const Camera &camera, Projection marker = {}) {
        ImGui::NewFrame();
        draw_world_overlays(ui, *world, camera, icons, preferences, false);
        bool left = false, right = false, marked = false, stray = false;
        for (const auto &vertex : ImGui::GetBackgroundDrawList()->VtxBuffer) {
            const double x = vertex.pos.x - width * .5, y = vertex.pos.y - height * .5;
            if (std::hypot(x, y) < 12) {
                left |= x < -2;
                right |= x > 2;
            } else if (marker.visible && std::hypot(vertex.pos.x - marker.x, vertex.pos.y - marker.y) < 5) {
                marked = true;
            } else {
                stray = true;
            }
        }
        ImGui::Render();
        require(left && right, "combat reticle stays at the logical viewport center");
        require(!stray && marked == marker.visible, "off-center geometry is limited to the visible aim marker");
    };

    require(world->weapon_aim().contact == AimContact::None, "raw shot misses the nearby hostile");
    check_frame(view);
    look.controller_aim = true;
    world->player_intent(look);
    world->step();
    const auto &aim = world->weapon_aim();
    require(aim.target == target && aim.lead, "native assist publishes a lead for the nearby hostile");
    const auto lead = CameraRig::project(*aim.lead, view, width, height);
    require(lead.visible && std::hypot(lead.x - width * .5, lead.y - height * .5) > 20,
            "assisted lead projects well away from the reticle");
    check_frame(view, lead);
    rig.yaw = 0;
    check_frame(rig.view(space, view.aspect));
    look.controller_aim = false;
    world->player_intent(look);
    world->step();
    require(world->weapon_aim().contact == AimContact::None, "losing assist clears the contact");
    check_frame(view);
}

static void shell_layout_and_actions(const fs::path &root, const fs::path &output) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    Terrain terrain(catalog.maps.at(0), 8147);
    auto world = std::make_unique<World>(catalog, terrain, false);
    CameraRig camera;
    Settings preferences;
    UiState ui;
    ConsoleOverlay overlay;
    ui.spawn_faction = 2;
    const auto unchanged = world->digest();
    std::ofstream report(output / "layout-metrics.json");
    report << "{\"kind\":\"headless ImGui layout, not rendered QA\",\"scenarios\":[";
    bool first = true;
    struct Scenario {
        ImVec2 viewport;
        float multiplier;
    };
    for (const auto scenario : {Scenario{{960, 640}, .75f}, Scenario{{960, 640}, 1}, Scenario{{960, 640}, 2},
                                Scenario{{1440, 900}, 1}, Scenario{{2560, 1440}, 1},
                                Scenario{{3840, 2160}, 1}, Scenario{{3840, 2160}, 2}}) {
        preferences.ui_scale = scenario.multiplier;
        const float scale =
            std::clamp(std::max(1.f, scenario.viewport.y / 900) * scenario.multiplier, .75f, 3.f);
        for (bool console : {false, true}) {
            ui.menu = !console;
            overlay.open = console;
            ui.selected = world->fortresses()[0].handle;
            frame(ui, overlay, *world, camera, preferences, scenario.viewport, scale);
            const auto metrics = frame(ui, overlay, *world, camera, preferences, scenario.viewport, scale);
            report << (first ? "" : ",") << "{\"window\":\"" << (console ? "console" : "menu")
                   << "\",\"viewport\":[" << scenario.viewport.x << ',' << scenario.viewport.y
                   << "],\"multiplier\":" << scenario.multiplier << ",\"font_pixels\":" << scale * 20
                   << ",\"bounds\":[" << metrics.position.x << ',' << metrics.position.y << ','
                   << metrics.size.x << ',' << metrics.size.y << "],\"vertices\":" << metrics.vertices
                   << ",\"maximum_scroll\":" << metrics.maximum_scroll << '}';
            first = false;
        }
    }
    report << "]}\n";
    require(static_cast<bool>(report), "headless layout evidence is written under project output");
    require(world->digest() == unchanged,
            "menu/console layout and resizing do not advance or mutate the world");

    for (const auto scenario : {Scenario{{960, 640}, 2}, Scenario{{1440, 900}, 1}}) {
        ui.menu = true;
        ui.menu_navigation.show(GameMenuPage::Controls);
        overlay.open = false;
        const float scale = std::clamp(std::max(1.f, scenario.viewport.y / 900) * scenario.multiplier, .75f, 3.f);
        frame(ui, overlay, *world, camera, preferences, scenario.viewport, scale);
        const auto controls = frame(ui, overlay, *world, camera, preferences, scenario.viewport, scale);
        require(controls.maximum_scroll > 0, "controls bindings remain scrollable at supported window sizes");
    }

    // Navigate the shared root and exercise the real deployment action while
    // large text makes the character page scroll.
    ui.menu = true;
    ui.menu_navigation.show(GameMenuPage::Root);
    overlay.open = false;
    frame(ui, overlay, *world, camera, preferences, {960, 640}, 2);
    auto *menu = ImGui::FindWindowByName("Main menu");
    auto body = [&] {
        for (auto *candidate : GImGui->Windows)
            if (candidate->Active && candidate->ParentWindow == menu &&
                std::string_view(candidate->Name).find("Menu content") != std::string_view::npos)
                return candidate;
        throw std::runtime_error("Missing session menu body");
    };
    ImGui::ActivateItemByID(body()->GetID("Character and battlefield"));
    frame(ui, overlay, *world, camera, preferences, {960, 640}, 2);
    require(ui.menu_navigation.page == GameMenuPage::Character, "the shared root opens the character page");
    frame(ui, overlay, *world, camera, preferences, {960, 640}, 2);
    auto *character = body();
    require(character->ScrollMax.y > 0, "large text on a small window keeps character setup scrollable");
    ImGui::SetScrollY(character, character->ScrollMax.y);
    frame(ui, overlay, *world, camera, preferences, {960, 640}, 2);
    ImGui::ActivateItemByID(body()->GetID("Play as character"));
    frame(ui, overlay, *world, camera, preferences, {960, 640}, 2);
    const auto *actor = world->inspect(world->possessed());
    require(!ui.menu && ui.started && actor && actor->faction == ui.spawn_faction &&
                actor->controller == Controller::Player && !world->player_respawning(),
            "the visible primary menu action enters a native player session for the chosen kingdom");
    const auto controlled = world->possessed();
    focus_battle(*world, camera);
    require(world->possessed() == controlled && !camera.free && camera.distance <= 12,
            "focus/Y recenters the controlled character without releasing possession");
    world->kill(controlled);
    world->step();
    require(world->player_respawning(), "the character session remains active after native death");
    focus_battle(*world, camera);
    require(world->player_respawning(), "focus/Y cannot cancel a pending character respawn");
    ui.menu = true;
    ui.menu_navigation.show(GameMenuPage::Root);
    frame(ui, overlay, *world, camera, preferences, {960, 640}, 2);
    ImGui::ActivateItemByID(body()->GetID("Battle actions"));
    frame(ui, overlay, *world, camera, preferences, {960, 640}, 2);
    require(ui.menu_navigation.page == GameMenuPage::Actions, "the paused root opens battle actions");
    frame(ui, overlay, *world, camera, preferences, {960, 640}, 2);
    ImGui::ActivateItemByID(body()->GetID("Watch the war"));
    frame(ui, overlay, *world, camera, preferences, {960, 640}, 2);
    require(!ui.menu && !world->possessed() && !world->player_respawning(),
            "watch mode ends player respawning and returns the native actor to AI");
    ui.menu = true;
    ui.menu_navigation.show(GameMenuPage::Settings);
    require(ui.menu_navigation.back() && ui.menu_navigation.page == GameMenuPage::Root &&
                !ui.menu_navigation.back(), "Back returns to the root before a session can resume");
    ui.menu_navigation.show(GameMenuPage::Audio);
    require(ui.menu_navigation.back() && ui.menu_navigation.page == GameMenuPage::Settings,
            "settings detail pages return to the shared settings page");

    auto submit = [&](const char *command) {
        ImGui::ClearActiveID();
        ui = UiState{};
        ui.menu = false;
        overlay.open = true;
        overlay.focus = true;
        ui.selected = world->fortresses()[0].handle;
        SDL_strlcpy(overlay.command, command, sizeof(overlay.command));
        for (int i = 0; i < 3; ++i)
            frame(ui, overlay, *world, camera, preferences, {1440, 900}, 1);
        auto *console = ImGui::FindWindowByName("Developer console");
        require(ImGui::GetActiveID() == console->GetID("##command"),
                "opening console gives the real command widget keyboard focus");
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
        UiRequests request;
        frame(ui, overlay, *world, camera, preferences, {1440, 900}, 1, &request);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
        frame(ui, overlay, *world, camera, preferences, {1440, 900}, 1);
        return request;
    };
    const auto speed = submit("sgtm 2");
    require(speed.save && preferences.speed == 2,
            "console input propagates native speed requests to persisted application preferences");
    const auto target = world->fortresses()[1].handle;
    const auto select = "prid " + std::to_string(target.ref);
    submit(select.c_str());
    submit("close");
    require(!overlay.open, "console close command releases the actual console window");
    submit("ref");
    require(overlay.selected_target(*world) == target && ui.selected == target &&
                overlay.buffer.lines.back().find(format_ref_id(target.ref)) != std::string::npos,
            "reopened console resolves the selected RefId after the HUD selection changed");
    submit("ref none");
    submit("close");
    submit("ref");
    require(!overlay.selected_target(*world, ui.selected) &&
                overlay.buffer.lines.back().find("No live selection") != std::string::npos,
            "explicitly cleared console selection stays clear after reopening");
    overlay.select_target(*world, target);
    auto fresh = std::make_unique<World>(catalog, terrain, false);
    const auto initial = fresh->fortresses()[0].handle;
    require(overlay.selected_target(*fresh, initial) == initial,
            "new battlefield scopes console selection to its world epoch");
    const auto quit = submit("qqq");
    require(quit.quit, "console quit command reaches the normal application shutdown request");
}
static void arena_preset_menu(const fs::path &output) {
    const auto fixture = output / ("arena-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ArenaModeLibrary modes(fixture, ArenaRules::elimination());
    ArenaLobby lobby(modes);
    modes.select(arena_elimination_preset);
    auto &io = ImGui::GetIO();
    io.DisplaySize = {960, 640};
    configure_ui_scale(1.f);
    const auto draw = [&](bool editing = false) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({30, 40});
        ImGui::SetNextWindowSize({420, 550});
        ImGui::Begin("Arena interaction fixture");
        const auto action = lobby.draw(editing, false, 1.f, 440.f);
        ImGui::End();
        ImGui::Render();
        return action;
    };
    const auto body = [&]() -> ImGuiWindow * {
        const auto *parent = ImGui::FindWindowByName("Arena interaction fixture");
        for (auto *window : GImGui->Windows)
            if (window->Active && window->ParentWindow == parent &&
                std::string_view(window->Name).find("Arena setup body") != std::string_view::npos)
                return window;
        throw std::runtime_error("Arena setup body is missing");
    };
    const auto open_popup = []() -> ImGuiWindow * {
        require(GImGui->OpenPopupStack.Size && GImGui->OpenPopupStack.back().Window, "Arena opens a popup");
        return GImGui->OpenPopupStack.back().Window;
    };
    const auto choose = [&](const char *id) {
        ImGui::ActivateItemByID(body()->GetID("##arena-mode"));
        draw();
        auto *combo = open_popup();
        ImGui::ActivateItemByID(ImHashStr("##preset", 0, combo->GetID(id)));
        draw();
        draw();
    };
    const auto click_modal = [&](const char *label) {
        ImGui::ActivateItemByID(open_popup()->GetID(label));
        draw();
    };

    draw();
    draw();
    ImGui::ActivateItemByID(body()->GetID("Game mode settings"));
    require(draw() == ArenaLobby::Action::Edit, "Arena opens the game mode editor");
    draw(true);
    modes.set_description("A draft for the next game.");
    draw();
    choose("elimination");
    require(modes.dirty(), "reselecting the edited preset leaves the draft pending");
    click_modal("Cancel");
    require(modes.dirty() && modes.draft().description == "A draft for the next game.", "Cancel preserves the edits");
    choose("elimination");
    click_modal("Discard changes");
    require(!modes.dirty() && modes.draft().id == "elimination", "Discard reloads the same saved preset");

    modes.set_description("Fallen fighters score for their own side.");
    modes.edit_rules().death_points = 2;
    draw();
    choose("skirmish");
    click_modal("Save as...");
    draw();
    draw();
    io.AddInputCharactersUTF8("Reverse Score");
    draw();
    click_modal("Save copy");
    require(modes.draft().id == "skirmish" && modes.entries().back().name == "Reverse Score" &&
            modes.entries().back().rules.death_points == 2 && modes.find("elimination")->rules.death_points == 0,
            "Save As names the dirty draft and loads the requested preset");

    modes.edit_rules().kill_points = 2;
    draw();
    choose("elimination");
    click_modal("Save");
    require(modes.draft().id == "elimination" && modes.find("skirmish")->rules.kill_points == 2 && modes.remember(),
            "Save updates the current preset before switching");
    fs::remove(fixture / "arena-modes.json");
    fs::remove(fixture);
}

int main(int argc, char **argv) {
    try {
        if (argc != 2 && argc != 3)
            throw std::runtime_error("Expected project root and optional output arguments");
        const auto root = fs::absolute(fs::path(argv[1]));
        const auto output = argc == 3 ? fs::absolute(fs::path(argv[2])) : root / "out/tests/ui-polish";
        fs::create_directories(output);
        settings(output);
        fps_readout();
        first_person();
        {
            ImGuiFixture arena_imgui(root / "assets");
            arena_preset_menu(output);
        }
        ImGuiFixture imgui(root / "assets");
        scale_idempotence();
        shared_hud_scale();
        shared_session_menu();
        shared_character_hud(root, imgui.icons);
        overhead_resources(root, imgui.icons);
        combat_reticle(root, imgui.icons);
        shell_layout_and_actions(root, output);
        std::cout << "PASS ui_polish (" << assertions << " assertions; headless layout only)\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL ui_polish: " << error.what() << '\n';
        return 1;
    }
}
