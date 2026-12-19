#include "view/water_screen.hpp"
#include "view/scene_target.hpp"
#include "view/gl_api.hpp"
#include "sim/world.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved {
namespace {
constexpr const char *vertex = R"GLSL(#version 330 core
out vec2 vUV;
void main() {
    vec2 corner=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
    vUV=corner;
    gl_Position=vec4(corner*2.-1.,0.,1.);
}
)GLSL";
constexpr const char *fragment = R"GLSL(#version 330 core
in vec2 vUV;
out vec4 outColor;
uniform sampler2D uScene,uDepth;
uniform vec4 uEffects; // Camera wet blend, refraction, low air, damage flash.
uniform vec4 uLens; // Depth, wet lens, vignette, fog density.
uniform vec4 uProjection;
uniform vec2 uDepthMap;
uniform vec3 uUpInView;
uniform float uRadius,uGeometry,uTime,uBubbles;
float nativeDistance(vec2 uv,float depth) {
    vec2 screen=(uv*2.-1.-uProjection.zw)/uProjection.xy;
    float forward=1./sqrt(1.+dot(screen,screen));
    // The game's depth buffer stores native radial/forward ratios. Invert
    // that projection in the actual metric rather than assuming a flat lens.
    float ratio=(uDepthMap.x-(depth*2.-1.))/uDepthMap.y*forward;
    if(uGeometry<.5) return uRadius/max(.0001,ratio);
    if(uGeometry<1.5) return uRadius*atan(1.,ratio);
    return uRadius*.5*log(max(1.000001,(ratio+1.)/max(.000001,ratio-1.)));
}
void main() {
    vec2 uv=vUV;
    vec2 wave=vec2(sin(uv.y*31.+uTime*1.2),sin(uv.x*24.-uTime*.9));
    uv=clamp(uv+wave*uEffects.y*(uEffects.x+uLens.y*.4),vec2(.001),vec2(.999));
    vec3 color=texture(uScene,uv).rgb;
    float distance=nativeDistance(uv,texture(uDepth,uv).r);
    vec2 screen=(uv*2.-1.-uProjection.zw)/uProjection.xy;
    vec3 ray=normalize(vec3(screen,1.));
    float upwards=dot(ray,uUpInView);
    float waterLength=upwards>.001?min(distance,uLens.x/upwards):distance;
    float fog=(1.-exp(-max(0.,waterLength)*uLens.w))*uEffects.x;
    color*=mix(vec3(1.),vec3(.86,.97,1.),uEffects.x);
    color=mix(color,vec3(.055,.24,.28),fog*.91);
    float edge=smoothstep(.30,.82,length((vUV-.5)*vec2(1.1,1.)));
    color*=1.-edge*uLens.z;
    color=mix(color,vec3(.48,.055,.065),edge*uEffects.z*.30);
    color+=vec3(.17,.015,.01)*edge*uEffects.w;
    for(int i=0;i<5;++i) {
        float seed=float(i)*1.731;
        vec2 center=vec2(fract(seed*.37+.12*sin(uTime*.4+seed)),fract(seed-uTime*.075));
        float ring=abs(length((vUV-center)*vec2(1.55,1.))-.0025);
        color+=vec3(.1,.16,.15)*(1.-smoothstep(.0004,.0014,ring))*uBubbles;
    }
    outColor=vec4(color,1.);
}
)GLSL";
unsigned compile(GLenum type, const char *source) {
    const auto shader = gl::CreateShader(type);
    gl::ShaderSource(shader, 1, &source, nullptr); gl::CompileShader(shader);
    GLint success = 0; gl::GetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        char message[4096]{}; gl::GetShaderInfoLog(shader, sizeof(message), nullptr, message);
        gl::DeleteShader(shader); throw std::runtime_error(std::string("Water shader: ") + message);
    }
    return shader;
}
} // namespace
WaterScreen::~WaterScreen() {
    if (program_) gl::DeleteProgram(program_);
    if (vao_) gl::DeleteVertexArrays(1, &vao_);
}
bool WaterScreen::observe(const World &world, const Camera &camera, const SceneQuality &quality) {
    if (time_ > world.time()) state_ = {};
    const double dt = std::clamp(world.time() - time_, 1. / 60, .1);
    time_ = world.time();
    const auto column = world.water_column(camera.position);
    const double height = camera.space.height(camera.position);
    const bool wet = column.present && height < column.surface && height >= column.bed;
    const auto *actor = world.inspect(world.possessed() ? world.possessed() : camera.spectator);
    water::Breath breath;
    water::Exposure exposure;
    water::BreathResult events;
    if (actor) {
        breath = actor->water.breath;
        exposure.mouth_wet = actor->water.mouth_wet;
        if (world.time() - actor->water.damage_at < .15) events.drowning_ticks = 1;
    }
    frame_ = water::update_effects(state_, {wet, wet ? column.surface - height : 0}, breath, exposure, {}, events, dt,
                                   {quality.effects == Detail::Low});
    return frame_.water_blend > .001 || frame_.wet_lens > .001 || frame_.low_air > .001;
}
void WaterScreen::draw(const SceneTarget &target, const Camera &camera, int width, int height, double time) {
    if (!program_) {
        const auto vs = compile(GL_VERTEX_SHADER, vertex), fs = compile(GL_FRAGMENT_SHADER, fragment);
        program_ = gl::CreateProgram(); gl::AttachShader(program_, vs); gl::AttachShader(program_, fs);
        gl::LinkProgram(program_); gl::DeleteShader(vs); gl::DeleteShader(fs);
        GLint success = 0; gl::GetProgramiv(program_, GL_LINK_STATUS, &success);
        if (!success) throw std::runtime_error("Water screen program could not link");
        gl::GenVertexArrays(1, &vao_);
    }
    gl::BindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, width, height);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDepthMask(GL_FALSE);
    gl::UseProgram(program_); gl::BindVertexArray(vao_);
    const auto location = [&](const char *key) { return gl::GetUniformLocation(program_, key); };
    // Sampler defaults are unit zero; explicitly select the depth sampler's unit.
    static const auto uniform1i = reinterpret_cast<PFNGLUNIFORM1IPROC>(SDL_GL_GetProcAddress("glUniform1i"));
    if (!uniform1i) throw std::runtime_error("Missing water sampler uniform function");
    uniform1i(location("uScene"), 0); uniform1i(location("uDepth"), 1);
    gl::ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, target.color_texture());
    gl::ActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, target.depth_texture());
    const float effects[]{float(frame_.water_blend), float(frame_.refraction), float(frame_.low_air), float(frame_.damage_flash)};
    const float lens[]{float(frame_.camera_depth), float(frame_.wet_lens), float(frame_.vignette), float(frame_.fog_density)};
    gl::Uniform4fv(location("uEffects"), 1, effects); gl::Uniform4fv(location("uLens"), 1, lens);
    const double focal = 1 / std::tan(camera.fov * .5);
    const float projection[]{float(focal / camera.aspect), float(focal), float(camera.projection_offset[0]), float(camera.projection_offset[1])};
    gl::Uniform4fv(location("uProjection"), 1, projection);
    const auto [near_depth, far_depth] = camera.inverse_depth_bounds();
    const auto depth_range = near_depth - far_depth;
    gl::Uniform2f(location("uDepthMap"), float((near_depth + far_depth) / depth_range), float(2 / depth_range));
    const auto normal = camera.space.up(camera.position);
    gl::Uniform3f(location("uUpInView"), float(camera.space.dot(normal, camera.right)),
                   float(camera.space.dot(normal, camera.up)), float(camera.space.dot(normal, camera.forward)));
    gl::Uniform1f(location("uRadius"), float(camera.space.radius()));
    gl::Uniform1f(location("uGeometry"), camera.space.flat() ? 0.f : camera.space.spherical() ? 1.f : 2.f);
    gl::Uniform1f(location("uTime"), float(time)); gl::Uniform1f(location("uBubbles"), float(frame_.bubble_rate / 5));
    glDrawArrays(GL_TRIANGLES, 0, 3);
    gl::ActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0);
    gl::ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, 0);
    gl::BindVertexArray(0); gl::UseProgram(0); glDepthMask(GL_TRUE);
}
} // namespace curved
