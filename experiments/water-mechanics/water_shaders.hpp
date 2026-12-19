#pragma once
namespace curved::water {
inline constexpr const char *screen_vertex = R"GLSL(
#version 120
varying vec2 vUV;
void main() {
    gl_Position = gl_Vertex;
    vUV = gl_MultiTexCoord0.xy;
}
)GLSL";
// Input scene color and hardware depth. HUD is drawn AFTER this pass. No
// camera shake, FOV pumping, or view-direction changes are part of the effect.
inline constexpr const char *screen_fragment = R"GLSL(
#version 120
uniform sampler2D uScene, uDepth;
uniform float uTime, uWater, uCameraDepth, uWetLens, uLowAir, uDamage;
uniform float uRefraction, uVignette, uFogDensity, uAspect, uTanHalfFov;
uniform vec2 uNearFar;
uniform vec3 uFogColor, uUpInView;
varying vec2 vUV;
void main() {
    vec2 uv = vUV;
    vec2 wave = vec2(sin(uv.y * 31.0 + uTime * 1.2), sin(uv.x * 24.0 - uTime * .9));
    uv += wave * uRefraction * (uWater + uWetLens * .4);
    uv = clamp(uv, vec2(.001), vec2(.999));
    vec3 scene = texture2D(uScene, uv).rgb;
    float depth = texture2D(uDepth, uv).r;
    float z = depth * 2.0 - 1.0;
    float eyeDepth = 2.0 * uNearFar.x * uNearFar.y /
        (uNearFar.y + uNearFar.x - z * (uNearFar.y - uNearFar.x));
    vec3 ray = normalize(vec3((uv * 2.0 - 1.0) * vec2(uAspect, 1.0) * uTanHalfFov, -1.0));
    float distance = eyeDepth / max(.001, -ray.z);
    float upward = dot(ray, uUpInView);
    // Rays looking out through the surface only accumulate fog until exit.
    float waterDistance = upward > .001 ? min(distance, uCameraDepth / upward) : distance;
    float fog = (1.0 - exp(-max(0.0, waterDistance) * uFogDensity)) * uWater;
    vec3 filtered = scene * mix(vec3(1.0), vec3(.64, .91, 1.0), .38 * uWater);
    vec3 color = mix(filtered, uFogColor, fog * .91);
    float edge = smoothstep(.30, .82, length((vUV - .5) * vec2(1.1, 1.0)));
    color *= 1.0 - edge * uVignette;
    color = mix(color, vec3(.48, .055, .065), edge * uLowAir * .30);
    color += vec3(.17, .015, .01) * edge * uDamage;
    gl_FragColor = vec4(color, 1.0);
}
)GLSL";
} // namespace curved::water
