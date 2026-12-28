#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vTint;
layout(location = 2) in vec4 vExtra; // x = hit_flash, y = is_ghost, z = rim_strength, w = signed normal_strength (0 = unlit UI)
layout(location = 3) in vec3 vWorldPos;

layout(location = 0) out vec4 outHdrColor;

// Atlas texture uses VK_FORMAT_R8G8B8A8_SRGB so hardware sampling decodes sRGB -> linear RGB
layout(set = 0, binding = 0) uniform sampler2D uAtlasTex;
// Normal map uses VK_FORMAT_R8G8B8A8_UNORM (tangent-space normal, fallback 1x1 flat {0.5, 0.5, 1.0, 1.0})
layout(set = 0, binding = 1) uniform sampler2D uNormalTex;

struct GpuPointLight {
    vec4 pos_radius;      // xyz = world pos, w = radius
    vec4 color_intensity; // rgb = color, w = intensity
};

layout(std140, set = 1, binding = 0) uniform SceneLightingUBO {
    vec4 camera_info;     // xy = camera_pos, z = viewport_world_height, w = aspect
    vec4 sun_dir_int;     // xyz = sun dir, w = sun intensity
    vec4 sun_color_time;  // rgb = sun color, w = time_sec
    vec4 rim_color_power; // rgb = rim color, w = rim power
    vec4 fog_color_count; // rgb = fog color, w = float(point_light_count)
    GpuPointLight lights[8];
} ubo;

void main() {
    vec4 texel = texture(uAtlasTex, vUv);
    float out_alpha = clamp(texel.a * vTint.a, 0.0, 1.0);
    if (out_alpha < 0.02) {
        discard;
    }

    vec3 color_hdr = texel.rgb * vTint.rgb;
    float hit_flash = clamp(vExtra.x, 0.0, 1.0);
    float is_ghost = vExtra.y;
    float rim_strength = max(vExtra.z, 0.0);
    float signed_normal_strength = vExtra.w;

    if (is_ghost > 0.5) {
        float luma = dot(texel.rgb, vec3(0.2126, 0.7152, 0.0722));
        color_hdr = vTint.rgb * (0.55 + 1.15 * luma);
    } else if (abs(signed_normal_strength) > 0.001) {
        vec3 albedo = color_hdr;

        vec3 raw_n = texture(uNormalTex, vUv).xyz * 2.0 - 1.0;
        float flip_sign = (signed_normal_strength < 0.0) ? -1.0 : 1.0;
        raw_n.x *= flip_sign;
        float n_strength = clamp(abs(signed_normal_strength), 0.0, 2.0);
        vec3 n = normalize(mix(vec3(0.0, 0.0, 1.0), raw_n, n_strength));

        // Shallow perspective view vector matching vk_mesh25d.frag
        vec3 v = normalize(vec3(
            (ubo.camera_info.x - vWorldPos.x) * 0.14,
            (ubo.camera_info.y - vWorldPos.y) * 0.14,
            1.0
        ));

        // Nocturnal hemisphere ambient
        float hemi_t = clamp(n.y * 0.5 + 0.5, 0.0, 1.0);
        vec3 ambient_col = mix(vec3(0.14, 0.13, 0.20), vec3(0.32, 0.36, 0.48), hemi_t);
        color_hdr = albedo * ambient_col;

        // Directional sun / moonlight diffuse + specular
        vec3 sun_l = normalize(-ubo.sun_dir_int.xyz);
        float sun_ndotl = clamp(dot(n, sun_l), 0.0, 1.0);
        float sun_wrap = clamp(dot(n, sun_l) * 0.65 + 0.35, 0.0, 1.0);
        vec3 sun_h = normalize(v + sun_l);
        float sun_spec = pow(clamp(dot(n, sun_h), 0.0, 1.0), 28.0) * 0.35 * sun_ndotl;
        vec3 sun_rad = ubo.sun_color_time.rgb * max(ubo.sun_dir_int.w, 0.0);
        color_hdr += (albedo * sun_wrap + vec3(sun_spec)) * sun_rad;

        // Dynamic point lights (up to 8)
        int light_count = clamp(int(ubo.fog_color_count.w + 0.5), 0, 8);
        float rim_boost = sun_ndotl * 0.75;
        vec3 rim_accum = ubo.rim_color_power.rgb * rim_strength * (0.65 + 0.35 * ubo.sun_color_time.rgb);

        for (int i = 0; i < light_count; ++i) {
            vec3 lpos = ubo.lights[i].pos_radius.xyz;
            float radius = max(ubo.lights[i].pos_radius.w, 0.01);
            vec3 to_light = lpos - vWorldPos;
            float dist = length(to_light);
            if (dist >= radius) {
                continue;
            }
            vec3 l = to_light / max(dist, 1e-4);
            float norm_d = dist / radius;
            float window = clamp(1.0 - norm_d * norm_d, 0.0, 1.0);
            float att = (window * window) / (1.0 + 0.28 * dist * dist);
            float ndotl = clamp(dot(n, l), 0.0, 1.0);
            float wrap_ndotl = clamp(dot(n, l) * 0.65 + 0.35, 0.0, 1.0);
            vec3 h = normalize(v + l);
            float spec = pow(clamp(dot(n, h), 0.0, 1.0), 24.0) * 0.32 * ndotl;
            vec3 rad = ubo.lights[i].color_intensity.rgb * (ubo.lights[i].color_intensity.w * att);
            color_hdr += (albedo * wrap_ndotl + vec3(spec)) * rad;

            float side_wrap = clamp(dot(n, l) * 0.55 + 0.45, 0.0, 1.0);
            rim_boost += att * side_wrap * 0.85;
            rim_accum += ubo.lights[i].color_intensity.rgb * (att * side_wrap * 0.65 * rim_strength);
        }

        // Fresnel Rim + 4-tap Alpha Silhouette Rim
        if (rim_strength > 0.01) {
            float ndotv = clamp(dot(n, v), 0.0, 1.0);
            float rim_power = max(ubo.rim_color_power.w, 0.5);
            float fresnel = pow(1.0 - ndotv, rim_power);
            color_hdr += rim_accum * (fresnel * (0.48 + 0.85 * clamp(rim_boost, 0.0, 1.0)));

            vec2 texel_step = vec2(1.0) / max(vec2(textureSize(uAtlasTex, 0)), vec2(1.0));
            float a_l = texture(uAtlasTex, vUv + vec2(-texel_step.x * 2.0, 0.0)).a;
            float a_r = texture(uAtlasTex, vUv + vec2( texel_step.x * 2.0, 0.0)).a;
            float a_u = texture(uAtlasTex, vUv + vec2(0.0, -texel_step.y * 2.0)).a;
            float a_d = texture(uAtlasTex, vUv + vec2(0.0,  texel_step.y * 2.0)).a;
            float silhouette_edge = clamp(1.0 - min(min(a_l, a_r), min(a_u, a_d)), 0.0, 1.0);
            float top_bias = clamp(0.65 + (a_d - a_u) * 0.45, 0.30, 1.25);
            color_hdr += mix(ubo.rim_color_power.rgb, vec3(1.0, 0.92, 0.85), 0.25) * (silhouette_edge * top_bias * rim_strength * 0.45);
        }

        if (hit_flash > 0.001) {
            color_hdr = mix(color_hdr, vec3(1.0, 0.94, 0.85), hit_flash * 0.85);
            color_hdr += vec3(1.8, 1.5, 1.15) * hit_flash;
        }
    } else {
        // Crisp unlit UI flipbooks (z_layer >= 7.0f without normal map)
        if (hit_flash > 0.001) {
            color_hdr = mix(color_hdr, vec3(1.0, 0.94, 0.85), hit_flash * 0.85);
            color_hdr += vec3(1.8, 1.5, 1.15) * hit_flash;
        }
    }

    outHdrColor = vec4(color_hdr, out_alpha);
}
