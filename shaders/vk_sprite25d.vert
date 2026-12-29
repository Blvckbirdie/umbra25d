#version 460 core

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aTint;  // rgb = linear tint (or ghost_tint), a = effective alpha
layout(location = 3) in vec4 aExtra; // x = hit_flash, y = is_ghost, z = rim_strength, w = unused

layout(push_constant) uniform SpritePushConstants {
    vec2 cam_pos;
    float viewport_h;
    float aspect;
} pc;

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec4 vTint;
layout(location = 2) out vec4 vExtra;
layout(location = 3) out vec3 vWorldPos;

void main() {
    float world_h = max(pc.viewport_h, 0.5);
    float world_w = world_h * max(pc.aspect, 0.1);

    float ndc_x = (aPos.x - pc.cam_pos.x) / (world_w * 0.5);
    // Vulkan NDC Y points down (+1 bottom, -1 top), while Umbra25D world Y points up
    float ndc_y = -((aPos.y - pc.cam_pos.y) / (world_h * 0.5));
    // Larger world Z = closer to camera -> smaller Vulkan depth [0..1]
    float ndc_z = clamp(0.5 - aPos.z * 0.04, 0.001, 0.999);

    gl_Position = vec4(ndc_x, ndc_y, ndc_z, 1.0);
    vUv = aUv;
    vTint = aTint;
    vExtra = aExtra;
    vWorldPos = aPos;
}
