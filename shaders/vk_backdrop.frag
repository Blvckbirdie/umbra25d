#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outHdrColor;

layout(push_constant) uniform BackdropPushConstants {
    vec2 camera_pos;
    float viewport_world_height;
    float time_sec;
    float aspect;
    float biome_id;           // 0 = GothicCastle, 1 = ForestSwamp
    float atmosphere_density; // #3 Rayleigh/Mie scattering
    float volumetric_light;   // #18 Volumetric god rays
    float hdri_intensity;     // #11 HDRI sky intensity
    float volumetric_fog;     // #4 Volumetric fog layers
    float light_scatter;      // #14 In-scattering strength
    float sun_dir_x;
    float sun_dir_y;
    float fog_tint_r;
    float fog_tint_g;
    float fog_tint_b;
} pc;

const float kPi = 3.14159265359;

// #7 Procedural Noise (Hash, Value, Worley, FBM, Domain Warp)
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
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float worley2d(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    float min_d2 = 4.0;
    for (int oy = -1; oy <= 1; ++oy) {
        for (int ox = -1; ox <= 1; ++ox) {
            vec2 o = vec2(float(ox), float(oy));
            vec2 pt = o + vec2(hash21(i + o), hash21(i + o + vec2(19.1, 7.3)));
            vec2 d = pt - f;
            min_d2 = min(min_d2, dot(d, d));
        }
    }
    return clamp(sqrt(min_d2), 0.0, 1.0);
}

float fbm4(vec2 p) {
    float sum = 0.0;
    float amp = 0.50;
    float freq = 1.0;
    for (int i = 0; i < 4; ++i) {
        sum += amp * value_noise(p * freq);
        freq *= 2.07;
        amp *= 0.49;
    }
    return sum;
}

vec2 domain_warp(vec2 p, float strength) {
    vec2 q = vec2(fbm4(p), fbm4(p + vec2(5.2, 1.3)));
    return p + (q - 0.5) * strength;
}

// Evaluates silhouette occlusion mask for volumetric god rays (#18)
float eval_silhouette_mask(float u, float v, float world_w, bool is_forest) {
    float p2_x = (u - 0.5) * world_w + pc.camera_pos.x * 0.24;
    if (is_forest) {
        float trunk_x = fract(p2_x * 0.42);
        float trunk = smoothstep(0.08, 0.03, abs(trunk_x - 0.5));
        float canopy = smoothstep(0.46, 0.22, v + (fbm4(vec2(p2_x * 0.55, v * 2.0)) - 0.5) * 0.24);
        return max(trunk * step(0.18, v), canopy * 0.72);
    }
    float sector = floor(p2_x * 0.28);
    float local2 = fract(p2_x * 0.28);
    float h_rand = hash11(sector * 3.17 + 5.1);
    float roof_y = 0.64 - 0.05 * sin(p2_x * 0.35);
    if (local2 > 0.18 && local2 < 0.46) {
        float tc = abs(local2 - 0.32) / 0.14;
        roof_y = min(roof_y, 0.34 + h_rand * 0.12 - (1.0 - tc) * 0.11);
    } else if (local2 > 0.62 && local2 < 0.86) {
        float crenel = sin(local2 * 55.0) > 0.0 ? 0.014 : 0.0;
        roof_y = min(roof_y, 0.50 + h_rand * 0.06 - crenel);
    }
    return step(roof_y, v);
}

void main() {
    float u = vUv.x;
    float v = vUv.y; // 0 = top sky, 1 = bottom ground
    float world_w = max(pc.viewport_world_height, 0.5) * max(pc.aspect, 0.1);
    bool is_forest = (pc.biome_id > 0.5);
    float atmo = clamp(pc.atmosphere_density, 0.0, 2.5);
    float vol_fog = clamp(pc.volumetric_fog, 0.0, 2.5);
    float vol_light = clamp(pc.volumetric_light, 0.0, 2.5);
    float scatter = clamp(pc.light_scatter, 0.0, 2.5);
    float hdri_i = clamp(pc.hdri_intensity, 0.0, 2.5);

    vec2 moon_uv = vec2(0.76 - pc.camera_pos.x * 0.003, is_forest ? 0.18 : 0.21);
    vec2 d_moon = vec2((u - moon_uv.x) * pc.aspect, v - moon_uv.y);
    float dist_m = length(d_moon);
    vec3 moon_tint = is_forest ? vec3(0.56, 1.00, 0.78) : vec3(0.74, 0.86, 1.00);
    vec3 fog_col_base = mix(is_forest ? vec3(0.06, 0.15, 0.11) : vec3(0.075, 0.095, 0.175), vec3(pc.fog_tint_r, pc.fog_tint_g, pc.fog_tint_b), 0.55);

    // #3 Atmospheric Rayleigh gradient + #11 HDRI Sky
    float sky_t = clamp(v * 1.18, 0.0, 1.0);
    vec3 zenith_col = is_forest ? vec3(0.014, 0.036, 0.044) : vec3(0.014, 0.018, 0.056);
    vec3 mid_sky_col = is_forest ? vec3(0.036, 0.088, 0.082) : vec3(0.036, 0.052, 0.125);
    vec3 horizon_col = is_forest ? vec3(0.082, 0.165, 0.125) : vec3(0.082, 0.105, 0.205);
    vec3 sky_col = (sky_t < 0.58
        ? mix(zenith_col, mid_sky_col, sky_t / 0.58)
        : mix(mid_sky_col, horizon_col, (sky_t - 0.58) / 0.42)) * hdri_i;

    // Henyey-Greenstein Mie scattering (#3 & #14)
    float cos_theta = clamp(1.0 - dist_m * 1.35, -1.0, 1.0);
    float g = 0.76;
    float hg_phase = (1.0 - g * g) / max(4.0 * kPi * pow(1.0 + g * g - 2.0 * g * cos_theta, 1.5), 1e-4);
    float mie_halo = min(hg_phase * 0.28, 1.5) * atmo;
    float horizon_band = pow(clamp(v, 0.0, 1.0), 3.0);
    sky_col += moon_tint * (mie_halo * 0.52 + exp(-dist_m * 3.6) * 0.24 * atmo);
    sky_col += fog_col_base * (horizon_band * 0.45 * atmo);

    // Upper-sky starfield
    if (v < 0.52) {
        vec2 star_cell = floor(vec2(u * 180.0 + pc.camera_pos.x * 0.15, v * 110.0));
        float star_h = hash21(star_cell);
        if (star_h > 0.9935) {
            float twinkle = 0.65 + 0.35 * sin(pc.time_sec * 2.4 + star_h * 90.0);
            float fade = (1.0 - v / 0.52) * twinkle * hdri_i;
            sky_col += moon_tint * (fade * 0.58);
        }
    }

    // Moon HDR disc with procedural FBM + Worley craters
    float moon_radius = 0.072;
    sky_col += moon_tint * (exp(-dist_m * 13.5) * 0.58 * hdri_i);
    if (dist_m < moon_radius * 1.06) {
        float disc = 1.0 - smoothstep(moon_radius * 0.94, moon_radius * 1.04, dist_m);
        float maria = fbm4(d_moon * 28.0 + vec2(4.1, 1.7));
        float craters = worley2d(d_moon * 46.0 + vec2(1.3, 2.7));
        vec3 moon_core = mix(vec3(1.18, 1.32, 1.58), vec3(1.62, 1.68, 1.88), maria * 0.75 + craters * 0.25);
        if (is_forest) moon_core *= vec3(0.84, 1.06, 0.94);
        sky_col = mix(sky_col, moon_core * hdri_i, disc);
    }

    // Drifting domain-warped volumetric clouds backlit by moonlight (#4, #7, #14)
    float cloud_fade = 1.0 - smoothstep(0.20, 0.68, v);
    if (cloud_fade > 0.001) {
        vec2 cloud_p = vec2(u * 4.2 + pc.camera_pos.x * 0.018 + pc.time_sec * 0.014, v * 6.0);
        vec2 wp = domain_warp(cloud_p, 0.85);
        float c_noise = fbm4(wp);
        float cloud_mask = smoothstep(0.49, 0.78, c_noise) * cloud_fade;
        if (cloud_mask > 0.001) {
            float moon_backlit = exp(-dist_m * 4.2) * scatter;
            vec3 cloud_col = mix(zenith_col * 1.8, moon_tint * 0.42, clamp(moon_backlit, 0.0, 1.0));
            sky_col = mix(sky_col, cloud_col, cloud_mask * 0.56);
        }
    }

    vec3 col = sky_col;
    float depth_hint = 1.0;

    // Layer 1 (Far, parallax 0.10): Jagged Mountains & Spires / Misty Pines
    {
        float p1_x = (u - 0.5) * world_w + pc.camera_pos.x * 0.10;
        float ridge = 0.50
            - 0.12 * sin(p1_x * 0.23)
            - 0.065 * sin(p1_x * 0.61 + 1.4)
            - 0.035 * abs(sin(p1_x * 1.15))
            - (fbm4(vec2(p1_x * 0.45, 1.2)) - 0.5) * 0.08;
        float spire_cell = floor(p1_x * 0.18);
        float spire_local = fract(p1_x * 0.18) - 0.5;
        float has_spire = hash11(spire_cell + 17.3) > 0.52 ? 1.0 : 0.0;
        float spire_shape = max(0.0, 1.0 - abs(spire_local) * (is_forest ? 8.5 : 14.0)) * 0.19 * has_spire;
        float layer1_y = ridge - spire_shape;
        if (v > layer1_y) {
            float fog_t = clamp((v - layer1_y) * 2.5, 0.0, 1.0);
            vec3 far_col = is_forest
                ? mix(vec3(0.032, 0.072, 0.062), fog_col_base, fog_t * 0.68)
                : mix(vec3(0.036, 0.050, 0.102), fog_col_base, fog_t * 0.65);
            col = far_col;
            depth_hint = 0.72;
        }
    }

    // Layer 2 (Mid, parallax 0.24): Gothic Castle Towers OR Ancient Swamp Trees
    {
        float p2_x = (u - 0.5) * world_w + pc.camera_pos.x * 0.24;
        if (is_forest) {
            float trunk_x = fract(p2_x * 0.42);
            float sector = floor(p2_x * 0.42);
            float lean = (hash11(sector * 4.7) - 0.5) * 0.08;
            float dist_t = abs(trunk_x - 0.5 - lean * (1.0 - v));
            float w_trunk = 0.045 + 0.055 * pow(v, 2.0) + (fbm4(vec2(p2_x * 2.0, v * 5.0)) - 0.5) * 0.025;
            if (dist_t < w_trunk && v > 0.12) {
                float bark_ao = smoothstep(0.0, w_trunk, dist_t);
                col = mix(vec3(0.022, 0.044, 0.038), vec3(0.048, 0.085, 0.068), bark_ao * 0.65);
                if (dist_t > w_trunk * 0.76) col += moon_tint * 0.09;
                depth_hint = 0.48;
            }
        } else {
            float sector = floor(p2_x * 0.28);
            float local2 = fract(p2_x * 0.28);
            float h_rand = hash11(sector * 3.17 + 5.1);
            float roof_y = 0.64 - 0.05 * sin(p2_x * 0.35);
            bool in_tower = false;
            if (local2 > 0.18 && local2 < 0.46) {
                in_tower = true;
                float tc = abs(local2 - 0.32) / 0.14;
                roof_y = min(roof_y, 0.34 + h_rand * 0.12 - (1.0 - tc) * 0.11);
            } else if (local2 > 0.62 && local2 < 0.86) {
                float crenel = sin(local2 * 55.0) > 0.0 ? 0.014 : 0.0;
                roof_y = min(roof_y, 0.50 + h_rand * 0.06 - crenel);
            }
            if (v > roof_y) {
                float depth_mist = clamp((v - 0.45) * 1.4, 0.0, 1.0);
                vec3 mid_col = mix(vec3(0.024, 0.031, 0.065), fog_col_base * 0.85, depth_mist * 0.58);
                if (v - roof_y < 0.012) mid_col += vec3(0.08, 0.11, 0.20);
                if (in_tower && h_rand > 0.32) {
                    float win_x = abs(local2 - 0.32);
                    float win_y = v - (0.43 + h_rand * 0.09);
                    if (win_x < 0.018 && win_y > 0.0 && win_y < 0.058) {
                        bool arch_top = (win_y > 0.014) || (win_x < 0.018 * (win_y / 0.014));
                        if (arch_top) {
                            float flicker = 0.85 + 0.15 * sin(pc.time_sec * 5.0 + sector * 7.0);
                            mid_col = vec3(1.25, 0.52, 0.20) * flicker;
                        }
                    }
                }
                col = mid_col;
                depth_hint = 0.46;
            }
        }
    }

    // Layer 3 (Near, parallax 0.45): Pointed Gothic Ogive Arches (#1 Procedural Geometry)
    if (!is_forest) {
        float p3_x = (u - 0.5) * world_w + pc.camera_pos.x * 0.45;
        float local3 = fract(p3_x / 4.2);
        float pillar_dist = min(local3, 1.0 - local3);
        float arch_cx = local3 - 0.5;
        float arch_apex = 0.25 + 0.32 * pow(abs(arch_cx) * 2.0, 1.55);
        bool solid_arch = false;
        float edge_glow = 0.0;
        if (pillar_dist < 0.080 && v > 0.20) {
            solid_arch = true;
            if (pillar_dist > 0.062) edge_glow = 1.0;
        } else if (v > 0.16 && v < 0.46 && v < arch_apex && v > arch_apex - 0.065) {
            solid_arch = true;
            if (arch_apex - v < 0.018) edge_glow = 1.0;
        } else if (v > 0.85) {
            solid_arch = true;
        }
        if (solid_arch) {
            float stone_grain = fbm4(vec2(p3_x * 2.4, v * 8.0));
            float mist = smoothstep(0.55, 1.0, v);
            vec3 arch_col = mix(vec3(0.013, 0.016, 0.032), vec3(0.038, 0.048, 0.088), mist * 0.72) * (0.78 + 0.44 * stone_grain);
            arch_col += moon_tint * (0.085 * edge_glow);
            col = arch_col;
            depth_hint = 0.20;
        }
    }

    // #18 Volumetric God Rays (10-tap radial raymarch from moon through silhouettes)
    if (vol_light > 0.001) {
        vec2 delta_uv = (moon_uv - vUv) * (0.85 / 10.0);
        vec2 sample_uv = vUv;
        float illum = 0.0;
        float decay = 1.0;
        for (int i = 0; i < 10; ++i) {
            sample_uv += delta_uv;
            float occ = eval_silhouette_mask(sample_uv.x, sample_uv.y, world_w, is_forest);
            float n_shaft = 0.65 + 0.35 * value_noise(sample_uv * 9.0 + vec2(pc.time_sec * 0.05, 0.0));
            illum += (1.0 - occ) * decay * n_shaft;
            decay *= 0.84;
        }
        float radial_fade = exp(-dist_m * 1.45);
        col += moon_tint * (illum * 0.042 * radial_fade * vol_light * (0.45 + 0.55 * depth_hint));
    }

    // #4 Volumetric Ground & Mid-Air Fog Layers (domain-warped exponential altitude fog)
    if (vol_fog > 0.001) {
        float h_exp = exp(-max(0.0, 1.0 - v) * 3.1);
        vec2 fog_p = domain_warp(vec2((u - 0.5) * 4.5 + pc.camera_pos.x * 0.12 + pc.time_sec * 0.04, v * 3.2), 0.70);
        float wisp = fbm4(fog_p);
        float fog_density = clamp(h_exp * (0.40 + 0.60 * wisp) * 0.56 * vol_fog * (0.55 + 0.45 * depth_hint), 0.0, 0.72);
        vec3 lit_fog = fog_col_base + moon_tint * (exp(-dist_m * 2.4) * 0.18 * scatter);
        col = mix(col, lit_fog, fog_density);
    }

    outHdrColor = vec4(col, 1.0);
}
