#pragma once

namespace curved {

inline constexpr auto combat_sight_shader = R"HLSL(
struct Ray {
    float4 from;
    float4 to;
    uint samples;
    float angle;
};
struct Node {
    float4 bounds;
    int escape;
};

StructuredBuffer<Ray> rays : register(t0);
StructuredBuffer<float2> terrain : register(t1);
StructuredBuffer<Node> nodes : register(t2);
RWStructuredBuffer<uint> verdicts : register(u0);

cbuffer Batch : register(b0) {
    uint count;
    uint side;
    uint node_count;
    uint padding;
    float2 grid_min;
    float2 inverse_step;
};

bool overlaps(float2 from, float2 to, float4 bounds) {
    // An unnormalized segment/rectangle separating-axis test avoids divisions
    // and stays conservative even for a nearly axis-aligned sight ray.
    const float2 low = bounds.xz - 2e-6, high = bounds.yw + 2e-6;
    if (any(max(from, to) < low) || any(min(from, to) > high))
        return false;
    const float2 centre = (low + high) * .5;
    const float2 half_extents = (high - low) * .5;
    const float2 direction = to - from;
    const float2 normal = float2(-direction.y, direction.x);
    return abs(dot(normal, centre - from)) <= dot(abs(normal), half_extents) + 1e-6;
}

[numthreads(SIGHT_GROUP, 1, 1)]
void sight(uint3 thread_id : SV_DispatchThreadID) {
    const uint index = thread_id.x;
    if (index >= count)
        return;
    const Ray ray = rays[index];
    bool terrain_clear = true;
    const float step = ray.angle / float(ray.samples);
    const float exp_step = exp(step), inverse_exp_step = rcp(exp_step);
    const float exp_angle = exp(ray.angle), inverse_exp_angle = rcp(exp_angle);
    const float inverse_sinh = rcp(max(exp_angle - inverse_exp_angle, 1e-8));
    float forward = exp_step, backward = exp_angle * inverse_exp_step;
    [loop]
    for (uint sample = 1; sample < ray.samples; ++sample) {
        // The endpoints are close enough to use their chord directly when
        // the sinh ratio would lose precision in float.
        const float fraction = float(sample) / float(ray.samples);
        const float4 sample_point = ray.angle < .01 ? lerp(ray.from, ray.to, fraction) :
            ((backward - rcp(backward)) * ray.from + (forward - rcp(forward)) * ray.to) * inverse_sinh;
        forward *= exp_step;
        backward *= inverse_exp_step;
        const float2 ground = float2(sample_point.y * rsqrt(1 + sample_point.z * sample_point.z),
                                     sample_point.w / sample_point.x);
        const float2 cell = floor((ground - grid_min) * inverse_step);
        if (any(cell < 0) || any(cell >= float(side))) {
            terrain_clear = false;
            continue;
        }
        const float2 bounds = terrain[uint(cell.y) * side + uint(cell.x)];
        if (sample_point.z < bounds.x) {
            verdicts[index] = 2;
            return;
        }
        terrain_clear = terrain_clear && sample_point.z > bounds.y;
    }
    if (!terrain_clear) {
        verdicts[index] = 0;
        return;
    }

    const float2 from = ray.from.yw / ray.from.x;
    const float2 to = ray.to.yw / ray.to.x;
    uint i = 0;
    [loop]
    while (i < node_count) {
        const Node node = nodes[i];
        if (overlaps(from, to, node.bounds)) {
            if (node.escape < 0) {
                verdicts[index] = 3;
                return;
            }
            ++i;
        } else {
            i = node.escape < 0 ? i + 1 : uint(node.escape);
        }
    }
    verdicts[index] = 1;
}
)HLSL";

} // namespace curved
