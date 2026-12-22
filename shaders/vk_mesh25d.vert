#version 460 core

layout(location = 0) in vec3 aWorldPos;
layout(location = 1) in vec3 aWorldNormal;
layout(location = 2) in vec4 aAlbedoAlpha;
layout(location = 3) in vec4 aDrmo;      // x=depth_hint, y=roughness, z=metallic, w=ao
layout(location = 4) in vec3 aEmissive;
layout(location = 5) in float aRimMask;  // < 0 marks gothic stone platform (world-space ashlar)

struct GpuPointLight {
    vec4 pos_radius;      // xyz = world pos, w = radius
    vec4 color_intensity; // rgb = color, w = intensity
};

layout(std140, set = 0, binding = 0) uniform SceneLightingUBO {
    vec4 camera_info;     // xy = camera_pos, z = viewport_world_height, w = aspect
    vec4 sun_dir_int;     // xyz = sun dir, w = sun intensity
    vec4 sun_color_time;  // rgb = sun color, w = time_sec
    vec4 rim_color_power; // rgb = rim color, w = rim power
    vec4 fog_color_count; // rgb = fog color, w = float(point_light_count)
    GpuPointLight lights[8];
} ubo;

layout(location = 0) out vec3 vWorldPos;
layout(location = 1) out vec3 vWorldNormal;
layout(location = 2) out vec4 vAlbedoAlpha;
layout(location = 3) out vec4 vDrmo;
layout(location = 4) out vec3 vEmissive;
layout(location = 5) out float vRimMask;

void main() {
    float world_h = max(ubo.camera_info.z, 0.5);
    float world_w = world_h * max(ubo.camera_info.w, 0.1);

    float ndc_x = (aWorldPos.x - ubo.camera_info.x) / (world_w * 0.5);
    // Vulkan NDC Y points down (+1 bottom, -1 top), while Umbra25D world Y points up
    float ndc_y = -((aWorldPos.y - ubo.camera_info.y) / (world_h * 0.5));
    // Larger world Z = closer to camera -> smaller Vulkan depth [0..1]
    float ndc_z = clamp(0.5 - aWorldPos.z * 0.04, 0.001, 0.999);

    gl_Position = vec4(ndc_x, ndc_y, ndc_z, 1.0);
    vWorldPos = aWorldPos;
    vWorldNormal = aWorldNormal;
    vAlbedoAlpha = aAlbedoAlpha;
    vDrmo = aDrmo;
    vEmissive = aEmissive;
    vRimMask = aRimMask;
}
