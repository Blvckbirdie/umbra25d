#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

// SDL3 GPU SPIR-V fragment uniform buffers live at set = 3, binding = 0
layout(std140, set = 3, binding = 0) uniform SdlBackdropUBO {
    vec4 cam_vh_time;            // xy = camera_pos, z = viewport_world_height, w = time_sec
    vec4 aspect_biome_atmo_vol;  // x = aspect, y = biome_id, z = atmosphere_density, w = volumetric_light
    vec4 hdri_fog_scat_refl;     // x = hdri_intensity, y = volumetric_fog, z = light_scatter, w = planar_reflection
    vec4 fog_rgb_exposure;       // xyz = fog_tint, w = exposure
    vec4 grading;                // x = contrast, y = saturation, z = temperature, w = vignette
} u;

const float kPi = 3.14159265359;

float hash11(float p) {
    p = fract(p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return fract(p);
}

float hash21(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float value_noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 s = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(hash21(i), hash21(i + vec2(1.0, 0.0)), s.x),
        mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), s.x),
        s.y);
}

float fbm4(vec2 p) {
    float sum = 0.0;
    float amp = 0.50;
    for (int i = 0; i < 4; ++i) {
        sum += amp * value_noise(p);
        p *= 2.07;
        amp *= 0.49;
    }
    return sum;
}

float eval_occ(float uu, float vv, float world_w, float cam_x, bool is_forest) {
    float p2_x = (uu - 0.5) * world_w + cam_x * 0.24;
    if (is_forest) {
        float trunk = smoothstep(0.08, 0.03, abs(fract(p2_x * 0.42) - 0.5));
        float canopy = smoothstep(0.46, 0.22, vv + (fbm4(vec2(p2_x * 0.55, vv * 2.0)) - 0.5) * 0.24);
        return max(trunk * step(0.18, vv), canopy * 0.72);
    }
    float sector = floor(p2_x * 0.28);
    float local2 = fract(p2_x * 0.28);
    float hr = hash11(sector * 3.17 + 5.1);
    float roof_y = 0.64 - 0.05 * sin(p2_x * 0.35);
    if (local2 > 0.18 && local2 < 0.46) {
        float tc = abs(local2 - 0.32) / 0.14;
        roof_y = min(roof_y, 0.34 + hr * 0.12 - (1.0 - tc) * 0.11);
    } else if (local2 > 0.62 && local2 < 0.86) {
        roof_y = min(roof_y, 0.50 + hr * 0.06 - (sin(local2 * 55.0) > 0.0 ? 0.014 : 0.0));
    }
    return step(roof_y, vv);
}

vec3 eval_scene(vec2 uv) {
    float cam_x = u.cam_vh_time.x;
    float world_h = max(u.cam_vh_time.z, 0.5);
    float time_sec = u.cam_vh_time.w;
    float aspect = max(u.aspect_biome_atmo_vol.x, 0.1);
    bool is_forest = u.aspect_biome_atmo_vol.y > 0.5;
    float atmo = clamp(u.aspect_biome_atmo_vol.z, 0.0, 2.5);
    float vol_light = clamp(u.aspect_biome_atmo_vol.w, 0.0, 2.5);
    float hdri_i = clamp(u.hdri_fog_scat_refl.x, 0.0, 2.5);
    float vol_fog = clamp(u.hdri_fog_scat_refl.y, 0.0, 2.5);
    float scatter = clamp(u.hdri_fog_scat_refl.z, 0.0, 2.5);
    float world_w = world_h * aspect;

    vec2 moon_uv = vec2(0.76 - cam_x * 0.003, is_forest ? 0.18 : 0.21);
    vec2 d_moon = vec2((uv.x - moon_uv.x) * aspect, uv.y - moon_uv.y);
    float dist_m = length(d_moon);
    vec3 moon_tint = is_forest ? vec3(0.56, 1.00, 0.78) : vec3(0.74, 0.86, 1.00);
    vec3 fog_base = mix(is_forest ? vec3(0.06, 0.15, 0.11) : vec3(0.075, 0.095, 0.175), u.fog_rgb_exposure.rgb, 0.55);

    // Rayleigh sky gradient + Mie scattering
    float sky_t = clamp(uv.y * 1.18, 0.0, 1.0);
    vec3 z_col = is_forest ? vec3(0.014, 0.036, 0.044) : vec3(0.014, 0.018, 0.056);
    vec3 m_col = is_forest ? vec3(0.036, 0.088, 0.082) : vec3(0.036, 0.052, 0.125);
    vec3 h_col = is_forest ? vec3(0.082, 0.165, 0.125) : vec3(0.082, 0.105, 0.205);
    vec3 col = (sky_t < 0.58 ? mix(z_col, m_col, sky_t / 0.58) : mix(m_col, h_col, (sky_t - 0.58) / 0.42)) * hdri_i;

    float cos_t = clamp(1.0 - dist_m * 1.35, -1.0, 1.0);
    float g = 0.76;
    float hg = (1.0 - g * g) / max(4.0 * kPi * pow(1.0 + g * g - 2.0 * g * cos_t, 1.5), 1e-4);
    col += moon_tint * (min(hg * 0.28, 1.5) * 0.52 * atmo + exp(-dist_m * 13.5) * 0.55 * hdri_i);

    if (dist_m < 0.075) {
        float disc = 1.0 - smoothstep(0.066, 0.074, dist_m);
        float maria = fbm4(d_moon * 28.0 + vec2(4.1, 1.7));
        col = mix(col, vec3(1.52, 1.60, 1.82) * mix(0.75, 1.08, maria) * hdri_i, disc);
    }

    // Backlit drifting clouds
    float cf = 1.0 - smoothstep(0.20, 0.68, uv.y);
    if (cf > 0.001) {
        float cn = fbm4(vec2(uv.x * 4.2 + cam_x * 0.018 + time_sec * 0.014, uv.y * 6.0));
        float cm = smoothstep(0.50, 0.78, cn) * cf;
        col = mix(col, mix(z_col * 1.8, moon_tint * 0.45, exp(-dist_m * 4.2) * scatter), cm * 0.52);
    }

    // Mid silhouettes + stained glass windows
    float p2_x = (uv.x - 0.5) * world_w + cam_x * 0.24;
    if (eval_occ(uv.x, uv.y, world_w, cam_x, is_forest) > 0.5) {
        col = mix(is_forest ? vec3(0.025, 0.055, 0.048) : vec3(0.024, 0.032, 0.068), fog_base * 0.85, clamp((uv.y - 0.40) * 1.2, 0.0, 1.0) * 0.6);
        if (!is_forest) {
            float sector = floor(p2_x * 0.28);
            float local2 = fract(p2_x * 0.28);
            float hr = hash11(sector * 3.17 + 5.1);
            if (local2 > 0.18 && local2 < 0.46 && hr > 0.32) {
                float wx = abs(local2 - 0.32);
                float wy = uv.y - (0.43 + hr * 0.09);
                if (wx < 0.018 && wy > 0.0 && wy < 0.058) {
                    col = vec3(1.35, 0.58, 0.22) * (0.85 + 0.15 * sin(time_sec * 5.0 + sector * 7.0));
                }
            }
        }
    }

    // Near open gothic ogive arches
    if (!is_forest) {
        float p3_x = (uv.x - 0.5) * world_w + cam_x * 0.45;
        float local3 = fract(p3_x / 4.2);
        float pdist = min(local3, 1.0 - local3);
        float apex = 0.25 + 0.32 * pow(abs(local3 - 0.5) * 2.0, 1.55);
        if ((pdist < 0.075 && uv.y > 0.20) || (uv.y > 0.16 && uv.y < 0.46 && uv.y < apex && uv.y > apex - 0.060)) {
            float gr = fbm4(vec2(p3_x * 2.4, uv.y * 8.0));
            col = vec3(0.018, 0.024, 0.046) * (0.75 + 0.5 * gr);
            if (pdist > 0.058 || apex - uv.y < 0.018) col += moon_tint * 0.09;
        }
    }

    // Volumetric god rays (8-tap radial march)
    if (vol_light > 0.001) {
        vec2 duv = (moon_uv - uv) * (0.80 / 8.0);
        vec2 suv = uv;
        float illum = 0.0;
        float dec = 1.0;
        for (int i = 0; i < 8; ++i) {
            suv += duv;
            illum += (1.0 - eval_occ(suv.x, suv.y, world_w, cam_x, is_forest)) * dec;
            dec *= 0.82;
        }
        col += moon_tint * (illum * 0.045 * exp(-dist_m * 1.4) * vol_light);
    }

    // Volumetric fog
    if (vol_fog > 0.001) {
        float hexp = exp(-max(0.0, 1.0 - uv.y) * 3.0);
        float wisp = fbm4(vec2((uv.x - 0.5) * 4.5 + cam_x * 0.12 + time_sec * 0.04, uv.y * 3.2));
        col = mix(col, fog_base, clamp(hexp * (0.4 + 0.6 * wisp) * 0.52 * vol_fog, 0.0, 0.72));
    }
    return col;
}

vec3 aces_filmic(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

vec3 linear_to_srgb(vec3 c) {
    c = clamp(c, 0.0, 1.0);
    return mix(1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, 12.92 * c, lessThanEqual(c, vec3(0.0031308)));
}

void main() {
    float refl_str = clamp(u.hdri_fog_scat_refl.w, 0.0, 1.0);
    vec3 hdr = eval_scene(vUv);

    // Procedural planar water reflection below horizon line (v = 0.78)
    const float kLine = 0.78;
    if (refl_str > 0.001 && vUv.y > kLine) {
        float db = vUv.y - kLine;
        float dn = clamp(db / (1.0 - kLine), 0.0, 1.0);
        float rip = sin(db * 120.0 - u.cam_vh_time.w * 3.5 + vUv.x * 16.0) * 0.005 * (0.25 + dn);
        vec3 refl = eval_scene(vec2(vUv.x + rip, clamp(kLine - db * 0.94, 0.01, kLine)));
        float mix_f = clamp(refl_str * mix(0.28, 0.85, dn) * smoothstep(0.0, 0.08, dn), 0.0, 0.72);
        hdr = mix(hdr, refl * vec3(0.55, 0.68, 0.88), mix_f);
    }

    // Color grading + ACES Filmic -> sRGB
    vec3 color = hdr * u.fog_rgb_exposure.w;
    float temp = clamp(u.grading.z, -1.0, 1.0);
    color *= vec3(1.0 + temp * 0.14, 1.0 + temp * 0.02, 1.0 - temp * 0.14);
    color = max(0.18 + (color - 0.18) * max(u.grading.x, 0.2), vec3(0.0));
    float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = max(mix(vec3(luma), color, max(u.grading.y, 0.0)), vec3(0.0));

    vec3 mapped = aces_filmic(color);
    vec2 ndc = vUv * 2.0 - 1.0;
    float r2 = ndc.x * ndc.x * 0.82 + ndc.y * ndc.y;
    mapped *= 1.0 - clamp(u.grading.w, 0.0, 0.9) * smoothstep(0.42, 1.38, r2);
    outColor = vec4(linear_to_srgb(mapped), 1.0);
}
