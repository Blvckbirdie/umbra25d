#version 460 core

layout(location = 0) in vec3 aWorldPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aHdrColorAlpha;
layout(location = 3) in float aVfxMode; // 0=radial halo, 1=slash ribbon, 2=spark capsule, 3=ghost/flat

struct GpuPointLight {
    vec4 pos_radius;
    vec4 color_intensity;
};

layout(std140, set = 0, binding = 0) uniform SceneLightingUBO {
    vec4 camera_info;
    vec4 sun_dir_int;
    vec4 sun_color_time;
    vec4 rim_color_power;
    vec4 fog_color_count;
    GpuPointLight lights[8];
} ubo;

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec4 vHdrColorAlpha;
layout(location = 2) out float vVfxMode;

void main() {
    float world_h = max(ubo.camera_info.z, 0.5);
    float world_w = world_h * max(ubo.camera_info.w, 0.1);

    float ndc_x = (aWorldPos.x - ubo.camera_info.x) / (world_w * 0.5);
    float ndc_y = -((aWorldPos.y - ubo.camera_info.y) / (world_h * 0.5));
    float ndc_z = clamp(0.5 - aWorldPos.z * 0.04, 0.001, 0.999);

    gl_Position = vec4(ndc_x, ndc_y, ndc_z, 1.0);
    vUv = aUv;
    vHdrColorAlpha = aHdrColorAlpha;
    vVfxMode = aVfxMode;
}
