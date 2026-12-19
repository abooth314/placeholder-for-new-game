#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <GL/gl.h>
#include "ai.hpp"
#include "effects.hpp"
#include "water_shaders.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace curved;
using namespace curved::water;
namespace {
constexpr double tick = 1. / 30;
constexpr GLenum vertex_shader = 0x8B31, fragment_shader = 0x8B30, compile_status = 0x8B81, link_status = 0x8B82;
constexpr GLenum texture0 = 0x84C0, texture1 = 0x84C1;
struct GL {
#define PROC(R, N, ...) using N##Fn = R(APIENTRY *)(__VA_ARGS__); N##Fn N{};
    PROC(GLuint, CreateShader, GLenum)
    PROC(void, ShaderSource, GLuint, GLsizei, const char *const *, const GLint *)
    PROC(void, CompileShader, GLuint)
    PROC(void, GetShaderiv, GLuint, GLenum, GLint *)
    PROC(void, GetShaderInfoLog, GLuint, GLsizei, GLsizei *, char *)
    PROC(void, DeleteShader, GLuint)
    PROC(GLuint, CreateProgram, void)
    PROC(void, AttachShader, GLuint, GLuint)
    PROC(void, LinkProgram, GLuint)
    PROC(void, GetProgramiv, GLuint, GLenum, GLint *)
    PROC(void, GetProgramInfoLog, GLuint, GLsizei, GLsizei *, char *)
    PROC(void, DeleteProgram, GLuint)
    PROC(void, UseProgram, GLuint)
    PROC(GLint, GetUniformLocation, GLuint, const char *)
    PROC(void, Uniform1f, GLint, GLfloat)
    PROC(void, Uniform1i, GLint, GLint)
    PROC(void, Uniform2f, GLint, GLfloat, GLfloat)
    PROC(void, Uniform3f, GLint, GLfloat, GLfloat, GLfloat)
    PROC(void, ActiveTexture, GLenum)
#undef PROC
    void load() {
#define LOAD(N) N = reinterpret_cast<N##Fn>(wglGetProcAddress("gl" #N)); if (!N) throw std::runtime_error("Missing OpenGL entry: " #N);
        LOAD(CreateShader) LOAD(ShaderSource) LOAD(CompileShader) LOAD(GetShaderiv) LOAD(GetShaderInfoLog)
        LOAD(DeleteShader) LOAD(CreateProgram) LOAD(AttachShader) LOAD(LinkProgram) LOAD(GetProgramiv)
        LOAD(GetProgramInfoLog) LOAD(DeleteProgram) LOAD(UseProgram) LOAD(GetUniformLocation)
        LOAD(Uniform1f) LOAD(Uniform1i) LOAD(Uniform2f) LOAD(Uniform3f) LOAD(ActiveTexture)
#undef LOAD
    }
    GLuint shader(GLenum type, const char *source) {
        const GLuint id = CreateShader(type);
        ShaderSource(id, 1, &source, nullptr); CompileShader(id);
        GLint ok = 0; GetShaderiv(id, compile_status, &ok);
        if (!ok) { char error[4096]{}; GetShaderInfoLog(id, sizeof(error), nullptr, error); throw std::runtime_error(error); }
        return id;
    }
    GLuint program() {
        const auto vertex = shader(vertex_shader, screen_vertex), fragment = shader(fragment_shader, screen_fragment);
        const GLuint id = CreateProgram(); AttachShader(id, vertex); AttachShader(id, fragment); LinkProgram(id);
        DeleteShader(vertex); DeleteShader(fragment);
        GLint ok = 0; GetProgramiv(id, link_status, &ok);
        if (!ok) { char error[4096]{}; GetProgramInfoLog(id, sizeof(error), nullptr, error); throw std::runtime_error(error); }
        return id;
    }
} gl;
bool keys[256]{}, quit = false, paused = false, detached = false, reduced = false, autopilot = false;
int requested_scenario = 0, last_mouse_x = 0, last_mouse_y = 0;
bool dragging = false;
double look_yaw = 0, look_pitch = .05;
LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_GETMINMAXINFO) {
        auto *limits = reinterpret_cast<MINMAXINFO *>(lparam);
        limits->ptMinTrackSize = {1150, 780};
        return 0;
    }
    if (message == WM_CLOSE || message == WM_DESTROY) { quit = true; return 0; }
    if (message == WM_KEYDOWN && wparam < 256) {
        keys[wparam] = true;
        if (!(lparam & (1LL << 30))) {
            if (wparam == VK_ESCAPE) quit = true;
            if (wparam >= '1' && wparam <= '9') requested_scenario = static_cast<int>(wparam - '0');
            if (wparam == '0') requested_scenario = 10;
            if (wparam == VK_TAB) paused = !paused;
            if (wparam == 'M') reduced = !reduced;
            if (wparam == 'T') detached = !detached;
            if (wparam == 'P') autopilot = !autopilot;
            if (wparam == 'R') requested_scenario = -1;
        }
    }
    if (message == WM_KEYUP && wparam < 256) keys[wparam] = false;
    if (message == WM_KILLFOCUS) { std::fill(std::begin(keys), std::end(keys), false); dragging = false; }
    if (message == WM_RBUTTONDOWN) {
        dragging = true; last_mouse_x = GET_X_LPARAM(lparam); last_mouse_y = GET_Y_LPARAM(lparam); SetCapture(window);
    }
    if (message == WM_RBUTTONUP) { dragging = false; ReleaseCapture(); }
    if (message == WM_MOUSEMOVE && dragging) {
        const int x = GET_X_LPARAM(lparam), y = GET_Y_LPARAM(lparam);
        look_yaw += (x - last_mouse_x) * .004; look_pitch -= (y - last_mouse_y) * .004;
        last_mouse_x = x; last_mouse_y = y;
    }
    return DefWindowProcA(window, message, wparam, lparam);
}
double smooth(double a, double b, double x) {
    const double t = std::clamp((x - a) / (b - a), 0., 1.);
    return t * t * (3 - 2 * t);
}
struct Workshop {
    h3::Space space{48};
    Rules rules;
    Body body;
    Capabilities caps;
    Breath breath = full_breath();
    Exposure exposure;
    BreathResult breath_event;
    EffectState effect_state;
    EffectFrame effects;
    Mode mode = Mode::Dry;
    h3::Vec feet = h3::origin();
    ai::OwnObservation own;
    ai::Advice advice;
    double elapsed = 0, health = 100, fall_velocity = 0, swim_speed = 0, fall_damage = 0;
    double last_entry_need = 0, last_entry_depth = 0;
    int scenario = 2;
    bool falling = false;
    std::string outcome = "Enter the water, or choose a scenario.";
    static constexpr std::array<const char *, 10> titles{
        "01 / THE SHALLOWS", "02 / SURFACE SWIM", "03 / BELOW THE SURFACE", "04 / RUNNING OUT OF AIR",
        "05 / A SAFE DEEP LANDING", "06 / A SHALLOW LANDING", "07 / WATER WALKING",
        "08 / AN UNDERWATER AIR POCKET", "09 / AI AIR-ROUTE REHEARSAL", "10 / OPEN-WATER FATIGUE"};
    double bed(double x, double z) const {
        if (scenario == 6) return -.8 + .035 * std::sin(x * .5) * std::cos(z * .3);
        const double rim = std::max(std::abs(x) / 15., std::abs(z - 6) / 24.);
        return -6 + 8 * smooth(.45, 1.1, rim) + .12 * std::sin(x * .55) * std::cos(z * .31);
    }
    Column column(h3::Vec p) const {
        const auto c = space.fermi(p);
        const double h = bed(c[0], c[1]);
        return {h < 0, h < 0 ? 1U : 0U, 0, h, scenario == 10};
    }
    bool pocket(h3::Vec p) const {
        if (scenario != 8) return false;
        return space.dist(p, space.from_fermi(0, 0, -2.45)) < 1.25;
    }
    void reset(int id) {
        scenario = std::clamp(id, 1, 10); rules = {}; caps = {}; breath = full_breath();
        exposure = {}; effect_state = {}; elapsed = fall_velocity = fall_damage = 0;
        last_entry_depth = last_entry_need = 0; health = 100; mode = Mode::Dry; falling = false;
        detached = false; autopilot = scenario == 9; paused = false;
        look_yaw = 0; look_pitch = .06;
        double x = 0, z = 0, height = -1.43;
        if (scenario == 1) { x = 12.5; height = bed(x, z); look_yaw = -1; look_pitch = -.10; }
        if (scenario == 3 || scenario == 4 || scenario == 8) height = -4;
        if (scenario == 9) { height = -5; breath.remaining = 15; }
        if (scenario == 4) breath.remaining = 5;
        if (scenario == 5 || scenario == 6 || scenario == 7) { height = 20; falling = true; look_pitch = -.55; }
        if (scenario == 7) caps.water_walking = true;
        if (scenario == 8) breath.remaining = 20;
        if (scenario == 10) { rules.fatigue_enabled = true; breath.fatigue_remaining = 4; }
        feet = space.from_fermi(x, z, height);
        outcome = scenario == 5 ? "Falling toward six metres of clear water..." :
            scenario == 6 ? "Falling toward an 80 cm pool..." :
            scenario == 7 ? "Water walking makes the surface a solid landing." :
            scenario == 8 ? "Your mouth is in a dry air pocket. Breath recovers." :
            scenario == 9 ? "Optional AI advice is active inside this workshop only." :
            scenario == 10 ? "Fatigue is an authored region, independent of water depth." :
            "WASD to swim; Space / C to ascend / dive.";
        update();
    }
    void impact(double height) {
        const auto base = space.ground(feet);
        feet = space.lift(base, height);
        const double damage = .18 * std::max(0., fall_velocity * fall_velocity - 2 * 14 * 8);
        fall_damage += damage; health = std::max(0., health - damage);
        falling = false; fall_velocity = 0;
        char line[180]; std::snprintf(line, sizeof(line), "Ordinary landing: %.1f fall damage. Water did not cancel this fall.", damage);
        outcome = line;
    }
    void update() {
        const auto col = column(feet);
        const auto immersion = measure(col, space.height(feet), body, exposure.mouth_wet, rules);
        exposure = {immersion.mouth_wet, pocket(space.lift(space.ground(feet), space.height(feet) + body.mouth_height)), col.fatigue_region, health > 0};
        own = {mode, immersion, breath, caps, exposure, feet, {}, look_yaw,
            {true, std::max(0., immersion.mouth_depth + .15) / (caps.run_speed * rules.swim_ratio), 0, 1}};
        advice = ai::air_advice(own, 5, rules);
    }
    h3::Vec camera() const {
        return space.lift(space.ground(feet), detached ? 3.4 : space.height(feet) + body.mouth_height);
    }
    void presentation(double dt) {
        const auto eye = camera(); const auto col = column(eye);
        const bool wet = col.present && space.height(eye) < col.surface && space.height(eye) >= col.bed && !pocket(eye);
        effects = update_effects(effect_state, {wet, wet ? col.surface - space.height(eye) : 0}, breath,
            exposure, caps, breath_event, dt, {reduced}, rules);
        breath_event = {};
    }
    void step() {
        if (health <= 0) { update(); return; }
        elapsed += tick;
        look_yaw += ((keys[VK_RIGHT] ? 1 : 0) - (keys[VK_LEFT] ? 1 : 0)) * tick;
        look_pitch += ((keys['E'] ? 1 : 0) - (keys['Q'] ? 1 : 0)) * tick;
        look_pitch = std::clamp(look_pitch, -1.35, 1.35);
        Intent input{double(keys['W']) - keys['S'], double(keys['D']) - keys['A'],
            double(keys[VK_SPACE]) - keys['C'], look_yaw, look_pitch, bool(keys[VK_SHIFT])};
        if (autopilot) input.vertical = advice.suggested_vertical;
        auto col = column(feet);
        if (falling) {
            const double previous = space.height(feet);
            fall_velocity = std::min(30., fall_velocity + 14 * tick);
            const double next = previous - fall_velocity * tick;
            if (col.present && previous >= col.surface && next <= col.surface) {
                const auto result = resolve_entry({true, true, true, false, caps.water_walking,
                    true, fall_velocity, col.surface - col.bed, col.surface - col.bed}, rules);
                last_entry_need = result.required_depth; last_entry_depth = col.surface - col.bed;
                outcome = name(result.kind);
                if (result.cancel_fall) {
                    feet = space.lift(space.ground(feet), col.surface - result.plunge_distance);
                    fall_velocity = 0; falling = false;
                    outcome = "Deep water caught the fall. Fall damage: 0.0";
                } else if (caps.water_walking) impact(col.surface);
            }
            if (falling) {
                feet = space.lift(space.ground(feet), next);
                if (next <= col.bed) impact(col.bed);
            }
        } else {
            const auto proposed = propose_motion(space, feet, col, body, caps, input, mode, {}, tick, rules);
            mode = proposed.mode; swim_speed = proposed.propulsion_speed;
            if (proposed.release_water_walk) caps.water_walking = false;
            auto next = space.exp(feet, proposed.velocity * tick);
            const auto coordinates = space.fermi(next);
            // This preview has an analytic open pond and no dynamic bodies.
            // The actual game's terrain/structure/capsule sweep is deferred.
            if (std::abs(coordinates[0]) < 25 && std::abs(coordinates[1]) < 31) feet = next;
            col = column(feet);
            double height = space.height(feet);
            if (mode == Mode::Dry || mode == Mode::Wade) {
                if (height > col.bed + .01 && !caps.water_walking) {
                    fall_velocity = std::min(30., fall_velocity + 14 * tick);
                    height = std::max(col.bed, height - fall_velocity * tick);
                } else { height = col.bed; fall_velocity = 0; }
            } else fall_velocity = 0;
            if (mode == Mode::WaterWalk) height = 0;
            // Bed contact is an explicit support in this synthetic pond.
            height = std::max(col.bed, height);
            feet = space.lift(space.ground(feet), height);
        }
        update();
        const auto event = advance_breath(breath, exposure, caps, tick, rules);
        breath_event.drowning_ticks += event.drowning_ticks;
        breath_event.fatigue_ticks += event.fatigue_ticks;
        breath_event.gasp |= event.gasp; breath_event.low_warning |= event.low_warning;
        health = std::max(0., health - 100 * event.damage_max_health_fraction);
        if (event.drowning_ticks) outcome = "Drowning: 10% maximum health per damage tick. Find air.";
        if (event.fatigue_ticks) outcome = "Fatigue: leave the authored open-water region.";
        update();
    }
};
struct Renderer {
    GLuint program = 0, scene_texture = 0, depth_texture = 0, font = 0, heading_font = 0;
    int width = 0, height = 0;
    h3::Vec eye{}, right{}, up{}, forward{};
    void init(HDC dc) {
        gl.load(); program = gl.program();
        glGenTextures(1, &scene_texture); glGenTextures(1, &depth_texture);
        auto make_font = [&](int pixels, int weight) {
            const auto handle = CreateFontA(-pixels, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FF_DONTCARE, "Segoe UI");
            const auto old = SelectObject(dc, handle);
            const GLuint base = glGenLists(256);
            if (!wglUseFontBitmapsA(dc, 0, 256, base)) throw std::runtime_error("Cannot create preview font");
            SelectObject(dc, old); DeleteObject(handle);
            return base;
        };
        font = make_font(17, FW_NORMAL); heading_font = make_font(27, FW_SEMIBOLD);
    }
    void resize(int w, int h) {
        width = std::max(64, w); height = std::max(64, h);
        for (const auto texture : {scene_texture, depth_texture}) {
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, texture == scene_texture ? GL_LINEAR : GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, texture == scene_texture ? GL_LINEAR : GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
            glTexImage2D(GL_TEXTURE_2D, 0, texture == scene_texture ? GL_RGB : GL_DEPTH_COMPONENT,
                width, height, 0, texture == scene_texture ? GL_RGB : GL_DEPTH_COMPONENT, GL_UNSIGNED_BYTE, nullptr);
        }
    }
    void vertex(const Workshop &w, double x, double y, double z) {
        const auto point = w.space.from_fermi(x, z, y);
        const auto delta = w.space.log(eye, point);
        glVertex3d(w.space.dot(delta, right), w.space.dot(delta, up), -w.space.dot(delta, forward));
    }
    void terrain_vertex(const Workshop &w, double x, double z) {
        const double y = w.bed(x, z);
        const double grain = .025 * std::sin(x * 6.1 + z * 4.7);
        if (y < -.05) glColor3d(.36 + grain + .015 * y, .46 + grain, .38 + grain);
        else glColor3d(.29 + grain + y * .035, .39 + grain + y * .03, .24 + grain);
        vertex(w, x, y, z);
    }
    void pillar(const Workshop &w, double x, double z, double base, double tall, double radius) {
        glBegin(GL_QUADS);
        for (int i = 0; i < 8; ++i) {
            const double a = i * std::numbers::pi / 4, b = (i + 1) * std::numbers::pi / 4;
            const double shade = .48 + .12 * std::sin(a + .5);
            glColor3d(shade, shade * 1.04, shade * .91);
            vertex(w, x + std::cos(a) * radius, base, z + std::sin(a) * radius);
            vertex(w, x + std::cos(b) * radius, base, z + std::sin(b) * radius);
            vertex(w, x + std::cos(b) * radius, base + tall, z + std::sin(b) * radius);
            vertex(w, x + std::cos(a) * radius, base + tall, z + std::sin(a) * radius);
        }
        glEnd();
        glBegin(GL_TRIANGLE_FAN); glColor3d(.65, .66, .57); vertex(w, x, base + tall, z);
        for (int i = 0; i <= 8; ++i) vertex(w, x + std::cos(i * std::numbers::pi / 4) * radius,
            base + tall, z + std::sin(i * std::numbers::pi / 4) * radius);
        glEnd();
    }
    void scene(const Workshop &w) {
        eye = w.camera(); const auto frame = w.space.frame(eye, look_yaw);
        right = frame.east; up = frame.up * std::cos(look_pitch) - frame.north * std::sin(look_pitch);
        forward = frame.north * std::cos(look_pitch) + frame.up * std::sin(look_pitch);
        glViewport(0, 0, width, height); glClearColor(.62f, .77f, .77f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_BLEND);
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        const double tangent = std::tan(.5 * 65 * std::numbers::pi / 180), aspect = double(width) / height;
        glFrustum(-.1 * tangent * aspect, .1 * tangent * aspect, -.1 * tangent, .1 * tangent, .1, 180);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glBegin(GL_TRIANGLES);
        for (int z = -36; z < 48; z += 2) for (int x = -38; x < 38; x += 2) {
            terrain_vertex(w, x, z); terrain_vertex(w, x + 2, z); terrain_vertex(w, x + 2, z + 2);
            terrain_vertex(w, x, z); terrain_vertex(w, x + 2, z + 2); terrain_vertex(w, x, z + 2);
        }
        glEnd();
        for (const double x : {-6., 6.}) for (const double z : {12., 18., 24.}) {
            const double base = w.bed(x, z);
            pillar(w, x, z, base, 7.2 + std::sin(x + z) * 1.2, .60);
            pillar(w, x, z, base, .4, .95);
        }
        // Reeds and submerged ribbon plants are editable procedural geometry.
        glLineWidth(2); glBegin(GL_LINES);
        for (int i = 0; i < 150; ++i) {
            const double x = std::sin(i * 12.18) * 12, z = std::cos(i * 8.43) * 23 + 4;
            const double base = w.bed(x, z), tall = .4 + .65 * std::abs(std::sin(i * .8));
            glColor3d(.20, .37, .20); vertex(w, x, base, z);
            vertex(w, x + .14 * std::sin(w.elapsed + i), base + tall, z + .13);
        }
        glEnd(); glLineWidth(1);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE); glBegin(GL_QUADS);
        for (int z = -20; z < 30; ++z) for (int x = -17; x < 17; ++x) {
            if (w.bed(x + .5, z + .5) >= 0) continue;
            const double ripple = .03 * std::sin(x * 1.1 + z * .7 + w.elapsed * .7);
            glColor4d(.18 + ripple, .50 + ripple, .53 + ripple, .38);
            vertex(w, x, 0, z); vertex(w, x + 1, 0, z); vertex(w, x + 1, 0, z + 1); vertex(w, x, 0, z + 1);
        }
        glEnd();
        glBegin(GL_LINES); glColor4d(.66, .89, .81, .20);
        for (int i = 0; i < 90; ++i) {
            const double x = std::sin(i * 41.4) * 15, z = std::cos(i * 16.3) * 23 + 4;
            if (w.bed(x, z) >= -.1) continue;
            const double y = .015 + .008 * std::sin(w.elapsed + i);
            vertex(w, x, y, z); vertex(w, x + .25 + .2 * std::sin(w.elapsed * .6 + i), y, z + .1);
        }
        glEnd();
        if (w.effects.bubble_rate > 0) {
            const auto c = w.space.fermi(w.feet);
            glPointSize(3); glBegin(GL_POINTS); glColor4d(.77, .92, .89, .5);
            for (int i = 0; i < 18; ++i) {
                const double rise = std::fmod(w.elapsed * .8 + i * .37, 5.5);
                vertex(w, c[0] + .7 + .2 * std::sin(i * 2.4 + w.elapsed), std::min(-.03, c[2] + rise), c[1] + 1.1 + i * .11);
            }
            glEnd();
        }
        if (w.scenario == 8) {
            glColor4d(.61, .90, .86, .35); glBegin(GL_LINES);
            for (int i = 0; i < 64; ++i) {
                const double a = i * std::numbers::pi / 32, b = (i + 1) * std::numbers::pi / 32;
                vertex(w, 1.25 * std::cos(a), -2.45 + 1.25 * std::sin(a), 0);
                vertex(w, 1.25 * std::cos(b), -2.45 + 1.25 * std::sin(b), 0);
            }
            glEnd();
        }
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    }
    void post(const Workshop &w) {
        gl.ActiveTexture(texture0); glBindTexture(GL_TEXTURE_2D, scene_texture);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);
        gl.ActiveTexture(texture1); glBindTexture(GL_TEXTURE_2D, depth_texture);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);
        gl.UseProgram(program); glDisable(GL_DEPTH_TEST);
        auto scalar = [&](const char *key, double value) { gl.Uniform1f(gl.GetUniformLocation(program, key), static_cast<float>(value)); };
        const auto &f = w.effects;
        gl.Uniform1i(gl.GetUniformLocation(program, "uScene"), 0); gl.Uniform1i(gl.GetUniformLocation(program, "uDepth"), 1);
        scalar("uTime", w.elapsed); scalar("uWater", f.water_blend); scalar("uCameraDepth", f.camera_depth);
        scalar("uWetLens", f.wet_lens); scalar("uLowAir", f.low_air); scalar("uDamage", f.damage_flash);
        scalar("uRefraction", f.refraction); scalar("uVignette", f.vignette); scalar("uFogDensity", f.fog_density);
        scalar("uAspect", double(width) / height); scalar("uTanHalfFov", std::tan(65 * std::numbers::pi / 360));
        gl.Uniform2f(gl.GetUniformLocation(program, "uNearFar"), .1f, 180.f);
        gl.Uniform3f(gl.GetUniformLocation(program, "uFogColor"), f.fog_color[0], f.fog_color[1], f.fog_color[2]);
        gl.Uniform3f(gl.GetUniformLocation(program, "uUpInView"), 0, float(std::cos(look_pitch)), float(-std::sin(look_pitch)));
        glBegin(GL_QUADS);
        glTexCoord2f(0, 0); glVertex2f(-1, -1); glTexCoord2f(1, 0); glVertex2f(1, -1);
        glTexCoord2f(1, 1); glVertex2f(1, 1); glTexCoord2f(0, 1); glVertex2f(-1, 1);
        glEnd(); gl.UseProgram(0); gl.ActiveTexture(texture0); glBindTexture(GL_TEXTURE_2D, 0);
    }
    void rect(double x, double y, double w, double h, double r, double g, double b, double a = 1) {
        glColor4d(r, g, b, a); glBegin(GL_QUADS);
        glVertex2d(x, y); glVertex2d(x + w, y); glVertex2d(x + w, y + h); glVertex2d(x, y + h); glEnd();
    }
    void text(double x, double y, const std::string &value, double r = .80, double g = .87, double b = .85, bool large = false) {
        glColor3d(r, g, b); glRasterPos2d(x, y); glListBase(large ? heading_font : font);
        glCallLists(static_cast<GLsizei>(value.size()), GL_UNSIGNED_BYTE, value.data());
    }
    void label(double x, double y, const char *key, const std::string &value) {
        text(x, y, key, .48, .66, .64); text(x + 145, y, value);
    }
    void meter(double x, double y, const char *title, double fraction, double seconds, bool danger, bool infinite = false) {
        text(x, y, title, .65, .78, .75);
        char value[60]; std::snprintf(value, sizeof(value), infinite ? "UNLIMITED" : "%.1f seconds", seconds);
        text(x + 183, y, value, danger ? 1 : .68, danger ? .46 : .91, danger ? .38 : .85);
        rect(x, y + 12, 293, 8, .12, .21, .22);
        rect(x, y + 12, 293 * std::clamp(fraction, 0., 1.), 8, danger ? .91 : .25, danger ? .36 : .74, danger ? .28 : .68);
    }
    void hud(const Workshop &w) {
        glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, width, height, 0, -1, 1);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        rect(24, 22, 590, 151, .025, .085, .093, .91); rect(24, 22, 3, 151, .36, .82, .71);
        text(45, 50, "WATER / MECHANICS ATELIER", .55, .85, .77);
        text(43, 88, Workshop::titles[w.scenario - 1], .91, .94, .88, true);
        text(45, 117, "STANDALONE EXPERIMENT  -  GAME DISCONNECTED", .67, .75, .70);
        text(45, 148, reduced ? "Reduced motion on" : "Camera fog / refraction / wet lens / air warnings", .55, .72, .70);
        const double x = width - 353;
        rect(x, 22, 329, 441, .025, .085, .093, .92);
        text(x + 18, 51, "BODY / CAMERA / AIR", .55, .85, .77);
        label(x + 18, 85, "Locomotion", w.falling ? "Falling" : name(w.mode));
        char value[100]; std::snprintf(value, sizeof(value), "%.3f m/s", w.swim_speed);
        label(x + 18, 115, "Propulsion cap", value);
        std::snprintf(value, sizeof(value), "%.2f m", w.own.immersion.mouth_depth);
        label(x + 18, 145, "Mouth depth", value);
        std::snprintf(value, sizeof(value), "%.2f m", w.effects.camera_depth);
        label(x + 18, 175, "Camera depth", value);
        label(x + 18, 205, "Breath source", w.exposure.breathable_pocket ? "Air pocket" : w.exposure.mouth_wet ? "Underwater" : "Open air");
        rect(x + 18, 222, 293, 1, .19, .32, .30);
        meter(x + 18, 251, "BREATH", w.effects.breath_fraction, w.breath.remaining, w.effects.low_air > .2, w.caps.water_breathing);
        text(x + 18, 307, "HEALTH", .65, .78, .75);
        std::snprintf(value, sizeof(value), "%.1f / 100", w.health); text(x + 201, 307, value);
        rect(x + 18, 319, 293, 8, .12, .21, .22);
        rect(x + 18, 319, 293 * w.health / 100, 8, w.health < 40 ? .91 : .25, w.health < 40 ? .36 : .74, w.health < 40 ? .28 : .68);
        if (w.effects.show_fatigue) meter(x + 18, 363, "FATIGUE", w.effects.fatigue_fraction, w.breath.fatigue_remaining, w.effects.fatigue_fraction < .25);
        else {
            std::snprintf(value, sizeof(value), "%.2f / %.2f m", w.last_entry_depth, w.last_entry_need);
            label(x + 18, 364, "Entry / required", w.last_entry_depth > 0 ? value : "No impact yet");
        }
        std::snprintf(value, sizeof(value), "%.0f%%  %s", w.advice.urgency * 100, autopilot ? "ADVICE ACTIVE" : "ADVICE ONLY");
        text(x + 18, 409, "AI air urgency", .48, .66, .64); text(x + 18, 438, value, .72, .87, .76);
        const double bottom = height - 151;
        rect(24, bottom, width - 48, 125, .025, .085, .093, .93);
        text(44, bottom + 29, w.health > 0 ? w.outcome : "No health remaining. Press R to reset this experiment.", .89, .86, .68);
        text(44, bottom + 60, "WASD move    Space / C rise / dive    Right-drag look    Q / E pitch    R reset    Tab pause");
        text(44, bottom + 89, "1 shallows  2 surface  3 dive  4 breath  5 deep fall  6 shallow fall  7 water walk  8 air  9 AI  0 fatigue", .60, .76, .72);
        text(44, bottom + 112, "M reduced motion    T detach camera above water    P apply AI advice in this preview    Esc exit", .48, .65, .62);
        if (paused) text(width * .45, height * .48, "PAUSED", .94, .87, .65, true);
        if (w.exposure.mouth_wet && !w.exposure.breathable_pocket && w.breath.remaining < 18) {
            rect(width * .30, height * .53, width * .40, 43, .25, .07, .06, .88);
            text(width * .30 + 17, height * .53 + 28, w.breath.remaining > 0 ? "AIR LOW - return to the surface" : "DROWNING - find air now", 1, .72, .56);
        }
        glDisable(GL_BLEND);
    }
    void draw(const Workshop &w) { scene(w); post(w); hud(w); }
    void capture(const std::filesystem::path &path, const Workshop &w) {
        std::filesystem::create_directories(path.parent_path());
        const int stride = (width * 3 + 3) & ~3;
        std::vector<unsigned char> pixels(static_cast<std::size_t>(stride) * height);
        glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, width, height, 0x80E0, GL_UNSIGNED_BYTE, pixels.data());
        BITMAPFILEHEADER file{}; BITMAPINFOHEADER info{};
        file.bfType = 0x4D42; file.bfOffBits = sizeof(file) + sizeof(info); file.bfSize = file.bfOffBits + static_cast<DWORD>(pixels.size());
        info.biSize = sizeof(info); info.biWidth = width; info.biHeight = height; info.biPlanes = 1; info.biBitCount = 24;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char *>(&file), sizeof(file)); out.write(reinterpret_cast<const char *>(&info), sizeof(info));
        out.write(reinterpret_cast<const char *>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
        if (!out) throw std::runtime_error("Could not save capture");
        std::ofstream report(path.string() + ".json");
        report << "{\n  \"scenario\": " << w.scenario << ",\n  \"simulation_seconds\": " << w.elapsed
            << ",\n  \"mode\": \"" << name(w.mode) << "\",\n  \"health\": " << w.health
            << ",\n  \"breath_seconds\": " << w.breath.remaining << ",\n  \"fall_damage\": " << w.fall_damage
            << ",\n  \"camera_water_blend\": " << w.effects.water_blend << ",\n  \"mouth_wet\": " << w.exposure.mouth_wet
            << ",\n  \"refraction\": " << w.effects.refraction << ",\n  \"bubble_rate\": " << w.effects.bubble_rate
            << ",\n  \"damage_flash\": " << w.effects.damage_flash
            << ",\n  \"air_pocket\": " << w.exposure.breathable_pocket << ",\n  \"gl_error\": " << glGetError()
            << ",\n  \"shader_compiled\": true,\n  \"outcome\": \"" << w.outcome << "\"\n}\n";
    }
    ~Renderer() {
        if (program) gl.DeleteProgram(program);
        if (scene_texture) glDeleteTextures(1, &scene_texture);
        if (depth_texture) glDeleteTextures(1, &depth_texture);
        if (font) glDeleteLists(font, 256);
        if (heading_font) glDeleteLists(heading_font, 256);
    }
};
} // namespace
int main(int argc, char **argv) {
    try {
        int scenario = 2, frames = 120; std::filesystem::path capture;
        bool dry_camera = false, reduce_motion = false;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--scenario" && i + 1 < argc) scenario = std::stoi(argv[++i]);
            else if (arg == "--frames" && i + 1 < argc) frames = std::clamp(std::stoi(argv[++i]), 1, 1800);
            else if (arg == "--capture" && i + 1 < argc) capture = argv[++i];
            else if (arg == "--dry-camera") dry_camera = true;
            else if (arg == "--reduced-motion") reduce_motion = true;
            else throw std::invalid_argument("Usage: water_workshop [--scenario 1..10] [--frames 1..1800] [--capture absolute.bmp] [--dry-camera] [--reduced-motion]");
        }
        SetProcessDPIAware();
        const HINSTANCE instance = GetModuleHandleA(nullptr);
        WNDCLASSA wc{}; wc.style = CS_OWNDC; wc.lpfnWndProc = window_proc; wc.hInstance = instance;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = "CurvedWaterWorkshop";
        if (!RegisterClassA(&wc)) throw std::runtime_error("Cannot register preview window");
        RECT bounds{0, 0, 1280, 800}; AdjustWindowRect(&bounds, WS_OVERLAPPEDWINDOW, FALSE);
        const HWND window = CreateWindowA(wc.lpszClassName, "Water Mechanics Atelier - standalone experiment",
            WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, bounds.right - bounds.left, bounds.bottom - bounds.top,
            nullptr, nullptr, instance, nullptr);
        if (!window) throw std::runtime_error("Cannot create preview window");
        const HDC dc = GetDC(window);
        PIXELFORMATDESCRIPTOR pfd{}; pfd.nSize = sizeof(pfd); pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32; pfd.cDepthBits = 24;
        const int pixel_format = ChoosePixelFormat(dc, &pfd);
        if (!pixel_format || !SetPixelFormat(dc, pixel_format, &pfd)) throw std::runtime_error("Cannot set OpenGL pixel format");
        const HGLRC context = wglCreateContext(dc);
        if (!context || !wglMakeCurrent(dc, context)) throw std::runtime_error("Cannot create OpenGL context");
        ShowWindow(window, capture.empty() ? SW_SHOW : SW_HIDE);
        {
            Renderer renderer; renderer.init(dc);
            Workshop workshop; workshop.reset(scenario); detached = dry_camera; reduced = reduce_motion;
            auto previous = std::chrono::steady_clock::now(); double accumulator = capture.empty() ? tick : 0;
            int rendered = 0;
            while (!quit) {
                MSG msg{};
                while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
                if (requested_scenario) { workshop.reset(requested_scenario < 0 ? workshop.scenario : requested_scenario); requested_scenario = 0; }
                RECT client{}; GetClientRect(window, &client);
                if (client.right != renderer.width || client.bottom != renderer.height) renderer.resize(client.right, client.bottom);
                const auto now = std::chrono::steady_clock::now();
                const double wall = std::min(.1, std::chrono::duration<double>(now - previous).count()); previous = now;
                const double dt = capture.empty() ? wall : tick;
                accumulator += dt;
                if (!paused) while (accumulator >= tick) { workshop.step(); accumulator -= tick; }
                else accumulator = 0;
                workshop.presentation(std::max(.001, dt)); renderer.draw(workshop);
                if (!capture.empty() && ++rendered >= frames) { renderer.capture(capture, workshop); break; }
                SwapBuffers(dc);
                if (capture.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(12));
            }
        }
        wglMakeCurrent(nullptr, nullptr); wglDeleteContext(context); ReleaseDC(window, dc); DestroyWindow(window);
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Water workshop: " << e.what() << '\n';
        return 1;
    }
}
