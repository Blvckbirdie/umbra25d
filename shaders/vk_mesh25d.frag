#version 460 core

layout(location = 0) in vec3 vWorldPos;
layout(location = 1) in vec3 vWorldNormal;
layout(location = 2) in vec4 vAlbedoAlpha;
layout(location = 3) in vec4 vDrmo;      // x=depth_hint, y=roughness, z=metallic, w=ao
layout(location = 4) in vec3 vEmissive;
layout(location = 5) in float vRimMask;

layout(location = 0) out vec4 outHdrColor;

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

const float kPi = 3.14159265359;

float hash21(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float value_noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(hash21(i), hash21(i + vec2(1.0, 0.0)), u.x),
        mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), u.x),
        u.y);
}

vec3 eval_pbr_ggx(vec3 albedo, vec3 n, vec3 v, vec3 l, vec3 radiance, float roughness, float metallic) {
    float ndotl = clamp(dot(n, l), 0.0, 1.0);
    if (ndotl <= 0.0) {
        return vec3(0.0);
    }
    float ndotv = max(dot(n, v), 0.001);
    vec3 h = normalize(v + l);
    float ndoth = clamp(dot(n, h), 0.0, 1.0);
    float hdotv = clamp(dot(h, v), 0.0, 1.0);

    float r = clamp(roughness, 0.05, 1.0);
    float a = r * r;
    float a2 = a * a;

    float denom_d = ndoth * ndoth * (a2 - 1.0) + 1.0;
    float d_ggx = a2 / max(kPi * denom_d * denom_d, 1e-5);

    float k = (r + 1.0) * (r + 1.0) * 0.125;
    float g_v = ndotv / (ndotv * (1.0 - k) + k);
    float g_l = ndotl / (ndotl * (1.0 - k) + k);
    float g_term = g_v * g_l;

    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    float omhv = 1.0 - hdotv;
    float pow5 = omhv * omhv * omhv * omhv * omhv;
    vec3 fresnel = f0 + (vec3(1.0) - f0) * pow5;

    vec3 spec = fresnel * (d_ggx * g_term / max(4.0 * ndotv * ndotl, 1e-4));
    vec3 kd = (vec3(1.0) - fresnel) * (1.0 - metallic);
    vec3 diffuse = albedo * kd * (1.0 / kPi);

    // Subtle Cel-PBR ramp blend for Shadow Hunter high-contrast readability
    float cel_ndotl = mix(ndotl, smoothstep(0.05, 0.65, ndotl), 0.22);
    return (diffuse * cel_ndotl + spec * ndotl) * radiance;
}

void main() {
    if (vAlbedoAlpha.a < 0.25) {
        discard;
    }

    vec3 albedo = vAlbedoAlpha.rgb;
    vec3 n = normalize(vWorldNormal);
    float roughness = clamp(vDrmo.y, 0.05, 0.98);
    float metallic = clamp(vDrmo.z, 0.0, 1.0);
    float ao = clamp(vDrmo.w, 0.1, 1.0);
    bool is_platform = (vRimMask < 0.0);
    float rim_strength = abs(vRimMask);

    // Procedural gothic ashlar stone detail & brick bevel normals for platform geometry
    if (is_platform) {
        float brick_h = 0.55;
        float brick_w = 1.15;
        float row_idx = floor(vWorldPos.y / brick_h);
        float bx = fract((vWorldPos.x + mod(abs(row_idx), 2.0) * 0.5 * brick_w) / brick_w);
        float by = fract(vWorldPos.y / brick_h);
        float mortar = smoothstep(0.0, 0.045, bx) * smoothstep(0.0, 0.045, 1.0 - bx)
                     * smoothstep(0.0, 0.07, by) * smoothstep(0.0, 0.07, 1.0 - by);
        float grain = 0.6 * value_noise(vWorldPos.xy * 5.2) + 0.4 * value_noise(vWorldPos.xy * 11.4);
        float brick_id = hash21(vec2(floor(vWorldPos.x / brick_w), row_idx));

        albedo *= mix(0.76, 1.18, 0.45 * brick_id + 0.55 * grain) * mix(0.42, 1.0, mortar);
        ao *= mix(0.35, 1.0, mortar);

        vec3 bn = n;
        if (bx < 0.08) bn.x -= 0.35;
        else if (bx > 0.92) bn.x += 0.35;
        if (by < 0.10) bn.y -= 0.35;
        else if (by > 0.90) bn.y += 0.35;
        bn.x += (grain - 0.5) * 0.24;
        bn.y += (value_noise(vWorldPos.xy * 9.0 + vec2(3.1, 0.0)) - 0.5) * 0.24;
        n = normalize(bn);
    }

    // Shallow perspective view vector for subtle 2.5D specular parallax
    vec3 v = normalize(vec3(
        (ubo.camera_info.x - vWorldPos.x) * 0.14,
        (ubo.camera_info.y - vWorldPos.y) * 0.14,
        1.0
    ));

    // Nocturnal hemisphere ambient + steel armor reflection bounce
    float hemi_t = clamp(n.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 ambient_col = mix(vec3(0.032, 0.030, 0.052), vec3(0.088, 0.118, 0.200), hemi_t);
    vec3 color = albedo * ambient_col * (ao * (1.0 - metallic * 0.55));

    if (metallic > 0.15) {
        vec3 refl = reflect(-v, n);
        float env_up = clamp(refl.y * 0.5 + 0.5, 0.0, 1.0);
        vec3 env_col = mix(vec3(0.03, 0.04, 0.07), vec3(0.28, 0.38, 0.65), env_up);
        color += albedo * env_col * (metallic * (1.0 - roughness * 0.72) * ao * 0.58);
    }

    // Directional moonlight
    vec3 sun_l = normalize(-ubo.sun_dir_int.xyz);
    vec3 sun_rad = ubo.sun_color_time.rgb * ubo.sun_dir_int.w;
    color += eval_pbr_ggx(albedo, n, v, sun_l, sun_rad, roughness, metallic) * ao;

    // Dynamic point lights (up to 8)
    int light_count = clamp(int(ubo.fog_color_count.w + 0.5), 0, 8);
    float rim_boost = clamp(dot(n, sun_l) * 0.5 + 0.5, 0.0, 1.0) * 0.75;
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
        vec3 rad = ubo.lights[i].color_intensity.rgb * (ubo.lights[i].color_intensity.w * att);

        color += eval_pbr_ggx(albedo, n, v, l, rad, roughness, metallic);

        float side_wrap = clamp(dot(n, l) * 0.55 + 0.45, 0.0, 1.0);
        rim_boost += att * side_wrap * 0.85;
        rim_accum += ubo.lights[i].color_intensity.rgb * (att * side_wrap * 0.65 * rim_strength);
    }

    // Dramatic Fresnel Rim Lighting (Shadow Hunter: Lost World signature)
    float ndotv = clamp(dot(n, v), 0.0, 1.0);
    float rim_power = max(ubo.rim_color_power.w, 0.5);
    float fresnel = pow(1.0 - ndotv, rim_power);
    if (!is_platform) {
        color += rim_accum * (fresnel * (0.48 + 0.85 * clamp(rim_boost, 0.0, 1.0)));
    } else {
        float top_mask = smoothstep(0.22, 0.75, n.y);
        color += ubo.rim_color_power.rgb * (rim_strength * fresnel * top_mask * 0.65);
    }

    // HDR Emissive (glowing eyes, arcane runes, hit flash)
    color += vEmissive;

    // Subtle animated atmospheric ground mist
    float world_h = max(ubo.camera_info.z, 0.5);
    float screen_v = clamp(0.5 - (vWorldPos.y - ubo.camera_info.y) / world_h, 0.0, 1.0);
    float ground_band = smoothstep(0.45, 0.98, screen_v);
    if (ground_band > 0.001) {
        vec2 mist_p = vec2(vWorldPos.x * 0.36 + ubo.sun_color_time.w * 0.16, vWorldPos.y * 0.52);
        float wisps = 0.65 * value_noise(mist_p) + 0.35 * value_noise(mist_p * 2.13 + vec2(1.7, -0.9));
        float fog_alpha = clamp(ground_band * wisps * (is_platform ? 0.24 : 0.11), 0.0, 0.45);
        color = mix(color, ubo.fog_color_count.rgb, fog_alpha);
    }

    outHdrColor = vec4(color, 1.0);
}
