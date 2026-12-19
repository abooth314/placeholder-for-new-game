#include "app/runtime.hpp"
#include "ui/arena_score.hpp"
#include "ui/battle_score.hpp"
#include "ui/map_marker.hpp"
#include "ui/ui.hpp"
#include <cfloat>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_internal.h>
#include <iostream>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>

using namespace curved;
namespace fs = std::filesystem;
static unsigned assertions = 0;
static void require(bool value, const char *message) {
    ++assertions;
    if (!value)
        throw std::runtime_error(message);
}

struct Battlefield {
    Catalog catalog;
    Terrain terrain;
    std::unique_ptr<World> world;
    std::array<Handle, max_factions> bodies{};
    explicit Battlefield(const fs::path &root, int teams = 2, ArenaRules rules = ArenaRules::domination())
        : catalog(
              load_catalog(root / "assets", {}, root / "assets/arena", {}, std::string(arena_waypost_id))),
          terrain(catalog.maps.front(), 8147) {
        deploy(teams, rules);
    }
    void deploy(int teams, ArenaRules rules) {
        bodies.fill({});
        SpawnPauses pauses{};
        SpawnRosters rosters{};
        for (int i = 0; i < int(max_factions); ++i) {
            pauses[i] = i >= teams;
            rosters[i] = std::vector<std::string>{"core:swordsman"};
        }
        rules.fighters_per_team = 1;
        world = std::make_unique<World>(catalog, terrain, false, 10, std::nullopt, false, rosters,
                                        std::nullopt, rules, pauses);
        world->ai = world->combat = false;
        world->reinforce_rate = 0;
        for (const auto body : world->actors())
            if (const auto *actor = world->inspect(body); actor && actor->role == ActorRole::Field) {
                bodies[actor->faction] = body;
                if (actor->mount.traveling())
                    require(world->use_mount(body), "cancel the fixture's opening mount");
            }
        require(world->arena_match()->ready() == (teams >= 2), "fixture publishes the native readiness");
    }
    const ArenaMatch &match() const {
        return *world->arena_match();
    }
    void step(int count) {
        for (int i = 0; i < count; ++i)
            world->step();
    }
    void move(int team, h3::Vec point) {
        require(world->teleport(bodies[team], point), "stage a native fighter");
    }
    void post(int team, int post) {
        move(team, match().controls()[post].point);
    }
};

static void native_states(Battlefield &field) {
    const auto status = [&] { return arena_post_status(field.match().controls()[0]); };
    require(status().state == ArenaPostState::Neutral && !status().scoring, "unclaimed post has no income");
    field.post(0, 0);
    field.step(90);
    require(status().state == ArenaPostState::Capturing && status().progress >= .49f &&
                status().seconds_left == 3 && !status().scoring,
            "native neutral claim exposes its claimant's progress and remaining seconds");
    const auto point = field.match().controls()[0].point;
    field.move(1, field.terrain.surface(field.terrain.space().offset(point, 2, 0, 0)));
    field.step(1);
    require(status().state == ArenaPostState::Contested && status().progress == 0 && !status().scoring,
            "multiple teams interrupt progress and do not score");
    field.post(1, 1);
    field.step(181);
    require(status().state == ArenaPostState::Held && status().scoring,
            "a native completed claim becomes an income post");
    field.step(1200);
    require(field.match().score(0) > 10 && field.match().score(1) > 10,
            "native resource pulses advance both scores");
}

static void assault(Battlefield &field) {
    field.post(0, 2);
    field.post(1, 0);
    field.step(90);
    const auto &control = field.match().controls()[0];
    const auto view = arena_post_status(control);
    require(control.contested && control.owner == 0 && control.attacker == 1 &&
                view.state == ArenaPostState::Assaulted && view.seconds_left == 3 && !view.scoring,
            "assault preserves the native owner and claimant instead of hiding them behind contested");
}

static void layout(const fs::path &root) {
    ImGui::CreateContext();
    auto &io = ImGui::GetIO();
    io.IniFilename = io.LogFilename = nullptr;
    io.DisplaySize = {1440, 900};
    io.DeltaTime = 1.f / 60;
    ImFontConfig font;
    font.SizePixels = 26;
    io.Fonts->AddFontDefault(&font);
    require(io.Fonts->Build(), "build native-size headless font atlas");
    io.Fonts->SetTexID(static_cast<ImTextureID>(1));
    {
        Battlefield field(root);
        native_states(field);
        assault(field);
        const auto before = field.match().score(0);
        const auto tick = field.world->stats().ticks;
        const auto frame = [&](bool watch, ImVec2 avoid, float edge) {
            ImGui::NewFrame();
            const auto result = draw_arena_score(*field.world, true, avoid, edge, watch);
            ImGui::Render();
            return result;
        };
        for (const auto &[viewport, scale] :
             {std::pair{ImVec2{1440, 900}, 1.f}, std::pair{ImVec2{960, 640}, 1.f},
              std::pair{ImVec2{960, 640}, 1.5f}, std::pair{ImVec2{960, 640}, 2.f},
              std::pair{ImVec2{640, 480}, 2.f}}) {
            io.DisplaySize = viewport;
            configure_hud_scale(hud_viewport_scale(viewport.x, viewport.y, scale));
            const float font = ImGui::GetFontSize(), margin = font * .7f;
            for (bool watch : {true, false}) {
                const ImVec2 avoid = watch ? ImVec2{} : ImVec2{font * 16.5f, font * 4.6f};
                const float edge = watch ? viewport.x - margin
                                         : viewport.x - sandbox_minimap_size(font, viewport) -
                                               ImGui::GetStyle().WindowPadding.x * 2 - margin * 2;
                frame(watch, avoid, edge);
                const auto result = frame(watch, avoid, edge);
                const auto *window = ImGui::FindWindowByName("##arena-score");
                require(window && window->Active && window->DrawList->VtxBuffer.Size > 200,
                        "Watch and actor paths render the same resource and post component");
                require(window->Pos.x >= 0 && window->Pos.y >= 0 &&
                            window->Pos.x + window->Size.x <= edge + 1 &&
                            window->Pos.y + window->Size.y <= viewport.y && result.bottom <= viewport.y,
                        "resource strip stays within its viewport and minimap boundary at large UI scales");
                require(watch || window->Pos.x >= avoid.x || window->Pos.y >= avoid.y,
                        "actor resource strip clears the character controls");
                if (viewport.x >= 960 && scale <= 1.5f)
                    require(window->Size.y < viewport.y * .32f,
                            "normal objective strip leaves the battlefield open");
            }
        }
        require(field.match().score(0) == before && field.world->stats().ticks == tick,
                "drawing and adapting the HUD never advances native scoring or simulation");
        io.DisplaySize = {1440, 900};
        configure_hud_scale(hud_viewport_scale(1440, 900, 1));
        frame(true, {}, 1426);
        auto *window = ImGui::FindWindowByName("##arena-score");
        ImGui::ActivateItemByID(ImHashStr("Capture yard", 0, window->GetID(0)));
        require(frame(true, {}, 1426).control == 0, "Watch post action requests native camera focus");
        ImGui::ActivateItemByID(ImHashStr("Deployment", 0, window->GetID(0)));
        require(frame(true, {}, 1426).team == 0, "Watch faction action preserves deployment focus");
        ImGui::ActivateItemByID(window->GetID("Team details"));
        frame(true, {}, 1426);
        frame(true, {}, 1426);
        require(GImGui->OpenPopupStack.Size > 0, "Watch exposes the full standings and paused factions");
        io.DisplaySize = {960, 640};
        configure_hud_scale(hud_viewport_scale(960, 640, 2));
        frame(true, {}, 932);
        frame(true, {}, 932);
        const auto *popup = GImGui->OpenPopupStack.back().Window;
        require(popup && popup->Pos.x >= 0 && popup->Pos.y >= 0 && popup->Pos.x + popup->Size.x <= 961 &&
                    popup->Pos.y + popup->Size.y <= 641,
                "standings wrap and scroll within a compact viewport at maximum UI scale");
        ImGui::NewFrame();
        ImGui::ClosePopupToLevel(0, true);
        ImGui::EndFrame();
        io.DisplaySize = {1440, 900};
        configure_hud_scale(hud_viewport_scale(1440, 900, 1));
    }
    for (int teams : {0, 1, 3, 5}) {
        Battlefield field(root, teams);
        ImGui::NewFrame();
        const auto result = draw_arena_score(*field.world, false, {}, 1426, true);
        ImGui::Render();
        require(result.bottom > 0 && result.bottom < 500,
                "waiting and multiteam Arena rosters have bounded fallback layouts");
    }
    {
        ArenaRules rules{.score_limit = 10, .kill_points = -5, .death_points = 1};
        Battlefield field(root, 2, rules);
        require(field.world->damage_actor(field.bodies[1],
                                          field.world->inspect(field.bodies[1])->values.health(), 0),
                "stage a native signed custom score");
        require(field.match().score(0) == -5 && field.match().score(1) == 1 &&
                    field.match().controls().empty(),
                "custom score fixture publishes negatives and has no objective footer");
        ImGui::NewFrame();
        draw_battle_score(*field.world, false, {}, 1426);
        ImGui::Render();
        require(ImGui::FindWindowByName("##arena-score")->Active,
                "ordinary actor HUD routes custom Arena scores through the shared strip");
    }
    ImGui::DestroyContext();
}

static void render(const fs::path &root, const fs::path &output) {
    fs::create_directories(output);
    Battlefield field(root);
    AppRuntime runtime;
    runtime.initialize(
        {.width = 1440, .height = 900, .hidden = true, .silent_audio = true, .fullscreen = false},
        root / "assets");
    Settings settings;
    settings.show_fps = false;
    settings.mute = true;
    runtime.set_presentation(settings.graphics, true, true);
    Renderer renderer(field.catalog, field.terrain);
    Audio audio(field.catalog, root / "assets");
    audio.muted = true;
    Input input;
    UiState ui;
    ui.menu = false;
    ui.started = true;
    ui.message.clear();
    CameraRig camera;
    camera.map_radius = field.terrain.playable_radius();
    camera.far_distance = 500;
    nlohmann::json receipt = {{"schema", 1},
                              {"silent_audio", true},
                              {"simulation", "native public commands; no learner"},
                              {"frames", nlohmann::json::array()}};
    const auto capture = [&](const char *name, int width = 1440, int height = 900, float scale = 1,
                             bool actor = false, bool spectate = false, bool standings = false) {
        SDL_SetWindowSize(runtime.window(), width, height);
        SDL_SyncWindow(runtime.window());
        settings.ui_scale = scale;
        ui.spectated = {};
        if (actor) {
            require(field.world->possess(field.bodies[0]),
                    "native render fixture possesses its field fighter");
            camera.track(field.terrain.space(), field.world->inspect(field.bodies[0])->position);
            camera.distance = 6;
            camera.pitch = .33;
        } else {
            field.world->release();
            if (spectate) {
                ui.spectated = field.bodies[0];
                camera.track(field.terrain.space(), field.world->inspect(field.bodies[0])->position);
                camera.distance = 6;
                camera.pitch = .33;
            } else
                camera.overview(field.terrain.surface(h3::origin()), field.terrain.space());
        }
        float body_font = 0;
        const int frames = standings ? 5 : 3; // Let the popup complete its native auto-size frame.
        for (int i = 0; i < frames; ++i) {
            runtime.new_frame();
            const auto display = ImGui::GetIO().DisplaySize;
            configure_hud_scale(hud_viewport_scale(display.x, display.y, scale));
            ImGui::NewFrame();
            body_font = ImGui::GetFontSize();
            if (standings && i == 1) {
                auto *window = ImGui::FindWindowByName("##arena-score");
                ImGui::ActivateItemByID(window->GetID("Team details"));
            }
            SDL_GetWindowSizeInPixels(runtime.window(), &width, &height);
            draw_ui(ui, *field.world, renderer, audio, camera, input, settings, runtime, width, height, 0);
            const auto spectator =
                spectator_view(*field.world, ui.spectated, camera, false, double(width) / height);
            const auto view =
                spectator ? spectator->camera : camera.view(field.terrain.space(), double(width) / height);
            renderer.draw(*field.world, view, width, height, settings.graphics.scene);
            draw_world_overlays(ui, *field.world, view, runtime.icons, settings, false, nullptr, 1, -1,
                                &input, true, spectator ? &*spectator : nullptr);
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (i + 1 == frames) {
                if (actor || spectate) {
                    const auto *score = ImGui::FindWindowByName("##arena-score");
                    for (const auto *name : {"Character controls", "##shared-character-resources",
                                             "##shared-character-abilities"}) {
                        const auto *panel = ImGui::FindWindowByName(name);
                        require(panel && panel->Active &&
                                    (score->Pos.x + score->Size.x <= panel->Pos.x ||
                                     panel->Pos.x + panel->Size.x <= score->Pos.x ||
                                     score->Pos.y + score->Size.y <= panel->Pos.y ||
                                     panel->Pos.y + panel->Size.y <= score->Pos.y),
                                "native Arena score and post strip clears controls, resources and abilities");
                    }
                    if (spectate) {
                        const auto *old_panel = ImGui::FindWindowByName("Actor view");
                        require(!old_panel || !old_panel->Active,
                                "Arena spectator actions use the top controls without an overlapping second "
                                "panel");
                    }
                }
                Renderer::screenshot(output / (std::string(name) + ".bmp"), width, height);
            }
            runtime.swap();
        }
        nlohmann::json state = {{"name", name},
                                {"width", width},
                                {"height", height},
                                {"ui_scale", scale},
                                {"body_font_px", body_font},
                                {"view", actor      ? "actor"
                                         : spectate ? "spectated"
                                                    : "Watch"},
                                {"scores", nlohmann::json::array()},
                                {"controls", nlohmann::json::array()}};
        for (int team = 0; team < int(field.world->faction_count()); ++team)
            state["scores"].push_back({{"team", field.catalog.factions[team].id},
                                       {"playing", field.match().playing(team)},
                                       {"score", field.match().score(team)}});
        for (const auto &control : field.match().controls())
            state["controls"].push_back({{"name", control.name},
                                         {"owner", control.owner},
                                         {"attacker", control.attacker},
                                         {"contested", control.contested},
                                         {"progress", control.progress},
                                         {"duration", control.duration}});
        const auto *window = ImGui::FindWindowByName("##arena-score");
        state["hud_bounds"] = {window->Pos.x, window->Pos.y, window->Size.x, window->Size.y};
        receipt["frames"].push_back(std::move(state));
        if (standings) {
            require(GImGui->OpenPopupStack.Size > 0, "native standings popup opens");
            const auto *popup = GImGui->OpenPopupStack.back().Window;
            require(popup && popup->Active && !popup->Hidden && popup->DrawList->VtxBuffer.Size > 0,
                    "native standings capture includes the visible popup");
            ImGui::NewFrame();
            ImGui::ClosePopupToLevel(0, true);
            ImGui::EndFrame();
        }
    };
    capture("watch-neutral");
    native_states(field);
    capture("watch-held");
    assault(field);
    capture("watch-assault");
    capture("actor-assault", 1440, 900, 1, true);
    capture("actor-compact", 960, 640, 1.5f, true);
    capture("watch-compact", 960, 640, 1.5f);
    capture("spectated-compact", 960, 640, 1.5f, false, true);
    capture("spectated-large-ui", 960, 640, 2.f, false, true);
    capture("spectated-normal", 1440, 900, 1.f, false, true);
    capture("watch-standings", 960, 640, 1.5f, false, false, true);
    field.deploy(5, ArenaRules::domination());
    capture("watch-five-teams", 960, 640);
    field.deploy(2, ArenaRules{.score_limit = 10, .kill_points = -5, .death_points = 1});
    require(
        field.world->damage_actor(field.bodies[1], field.world->inspect(field.bodies[1])->values.health(), 0),
        "stage signed native render scores");
    capture("watch-signed-no-posts", 960, 640);
    std::ofstream file(output / "native-hud.json");
    file << receipt.dump(2) << '\n';
    require(bool(file), "write native frame and objective-state receipt");
}

int main(int argc, char **argv) {
    try {
        if (argc != 2 && argc != 4)
            throw std::runtime_error("Expected project root [--render output]");
        const auto root = fs::absolute(argv[1]);
        if (argc == 4) {
            if (std::string_view(argv[2]) != "--render")
                throw std::runtime_error("Expected --render before output");
            render(root, fs::absolute(argv[3]));
        } else
            layout(root);
        std::cout << "PASS arena_hud (" << assertions << " assertions; "
                  << (argc == 4 ? "native rendered frames" : "native states and headless layout") << ")\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL arena_hud: " << error.what() << '\n';
        return 1;
    }
}
