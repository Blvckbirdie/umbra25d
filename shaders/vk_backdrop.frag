#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outHdrColor;

layout(push_constant) uniform BackdropPushConstants {
    vec2 camera_pos;
    float viewport_world_height;
    float time_sec;
    float aspect;
    float pad0;
    float pad1;
    float pad2;
} pc;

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

float fbm3(vec2 p) {
    float sum = 0.0;
    float amp = 0.55;
    float freq = 1.0;
    for (int i = 0; i < 3; ++i) {
        sum += amp * value_noise(p * freq);
        freq *= 2.07;
        amp *= 0.48;
    }
    return sum;
}

void main() {
    float u = vUv.x;
    float v = vUv.y; // 0 = top sky, 1 = bottom ground
    float world_w = max(pc.viewport_world_height, 0.5) * max(pc.aspect, 0.1);

    // Layer 3 (Near, parallax 0.45): Pointed Gothic Ogive Arches & Columns
    {
        float p3_x = (u - 0.5) * world_w + pc.camera_pos.x * 0.45;
        float local3 = fract(p3_x / 4.2);
        float pillar_dist = min(local3, 1.0 - local3);
        float arch_cx = local3 - 0.5;
        float arch_apex = 0.25 + 0.32 * pow(abs(arch_cx) * 2.0, 1.55);

        bool solid_arch = false;
        float edge_glow = 0.0;
        if (pillar_dist < 0.085 && v > 0.18) {
            solid_arch = true;
            if (pillar_dist > 0.068) {
                edge_glow = 1.0;
            }
        } else if (v > 0.16 && v < 0.42 && v < arch_apex) {
            solid_arch = true;
            if (arch_apex - v < 0.016) {
                edge_glow = 1.0;
            }
        } else if (v > 0.85) {
            solid_arch = true;
        }

        if (solid_arch) {
            float mist = smoothstep(0.55, 1.0, v);
            vec3 arch_col = mix(vec3(0.013, 0.016, 0.032), vec3(0.038, 0.048, 0.088), mist * 0.72);
            arch_col += vec3(0.055, 0.075, 0.135) * edge_glow;
            outHdrColor = vec4(arch_col, 1.0);
            return;
        }
    }

    // Layer 2 (Mid, parallax 0.24): Gothic Castle Towers, Battlements & Stained Glass
    {
        float p2_x = (u - 0.5) * world_w + pc.camera_pos.x * 0.24;
        float sector = floor(p2_x * 0.28);
        float local2 = fract(p2_x * 0.28);
        float h_rand = hash11(sector * 3.17 + 5.1);

        float roof_y = 0.64 - 0.05 * sin(p2_x * 0.35);
        bool in_tower = false;
        if (local2 > 0.18 && local2 < 0.46) {
            in_tower = true;
            float tower_center = abs(local2 - 0.32) / 0.14;
            float tower_top = 0.34 + h_rand * 0.12;
            float spire = tower_top - (1.0 - tower_center) * 0.11;
            roof_y = min(roof_y, spire);
        } else if (local2 > 0.62 && local2 < 0.86) {
            float crenel = sin(local2 * 55.0) > 0.0 ? 0.014 : 0.0;
            roof_y = min(roof_y, 0.50 + h_rand * 0.06 - crenel);
        }

        if (v > roof_y) {
            float depth_mist = clamp((v - 0.45) * 1.4, 0.0, 1.0);
            vec3 mid_col = mix(vec3(0.024, 0.031, 0.065), vec3(0.054, 0.070, 0.128), depth_mist * 0.6);
            if (v - roof_y < 0.012) {
                mid_col += vec3(0.08, 0.11, 0.20);
            }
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
            outHdrColor = vec4(mid_col, 1.0);
            return;
        }
    }

    // Layer 1 (Far, parallax 0.10): Jagged Mountains & Distant Cathedral Spires
    {
        float p1_x = (u - 0.5) * world_w + pc.camera_pos.x * 0.10;
        float ridge = 0.50
            - 0.12 * sin(p1_x * 0.23)
            - 0.065 * sin(p1_x * 0.61 + 1.4)
            - 0.035 * abs(sin(p1_x * 1.15));
        float spire_cell = floor(p1_x * 0.18);
        float spire_local = fract(p1_x * 0.18) - 0.5;
        float has_spire = hash11(spire_cell + 17.3) > 0.52 ? 1.0 : 0.0;
        float spire_shape = max(0.0, 1.0 - abs(spire_local) * 14.0) * 0.19 * has_spire;
        float layer1_y = ridge - spire_shape;

        if (v > layer1_y) {
            float fog_t = clamp((v - layer1_y) * 2.5, 0.0, 1.0);
            vec3 far_col = mix(vec3(0.038, 0.052, 0.105), vec3(0.068, 0.088, 0.155), fog_t * 0.65);
            outHdrColor = vec4(far_col, 1.0);
            return;
        }
    }

    // Nocturnal indigo sky gradient
    float sky_t = clamp(v * 1.18, 0.0, 1.0);
    vec3 zenith_col = vec3(0.014, 0.018, 0.052);
    vec3 mid_sky_col = vec3(0.036, 0.050, 0.115);
    vec3 horizon_col = vec3(0.072, 0.088, 0.165);
    vec3 col = sky_t < 0.6
        ? mix(zenith_col, mid_sky_col, sky_t / 0.6)
        : mix(mid_sky_col, horizon_col, (sky_t - 0.6) / 0.4);

    // Subtle upper-sky starfield
    if (v < 0.52) {
        vec2 star_cell = floor(vec2(u * 180.0 + pc.camera_pos.x * 0.15, v * 110.0));
        float star_h = hash21(star_cell);
        if (star_h > 0.9935) {
            float twinkle = 0.65 + 0.35 * sin(pc.time_sec * 2.4 + star_h * 90.0);
            float fade = (1.0 - v / 0.52) * twinkle;
            col += vec3(0.55, 0.68, 1.0) * (fade * 0.55);
        }
    }

    // Full Moon with HDR core + Mie atmospheric halo
    vec2 moon_uv = vec2(0.76 - pc.camera_pos.x * 0.003, 0.21);
    vec2 d_moon = vec2((u - moon_uv.x) * pc.aspect, v - moon_uv.y);
    float dist_m = length(d_moon);
    float moon_radius = 0.072;

    col += vec3(0.34, 0.48, 0.85) * (exp(-dist_m * 3.8) * 0.24);
    col += vec3(0.72, 0.84, 1.00) * (exp(-dist_m * 14.0) * 0.55);

    if (dist_m < moon_radius * 1.05) {
        float disc = 1.0 - smoothstep(moon_radius * 0.94, moon_radius * 1.03, dist_m);
        float maria = fbm3(d_moon * 28.0 + vec2(4.1, 1.7));
        vec3 moon_core = vec3(1.48, 1.56, 1.80) * mix(0.74, 1.06, maria);
        col = mix(col, moon_core, disc);
    }

    // Drifting nocturnal clouds backlit by moonlight
    float cloud_fade = 1.0 - smoothstep(0.22, 0.66, v);
    if (cloud_fade > 0.001) {
        vec2 cloud_p = vec2(u * 4.5 + pc.camera_pos.x * 0.018 + pc.time_sec * 0.014, v * 6.5);
        float c_noise = 0.65 * value_noise(cloud_p) + 0.35 * value_noise(cloud_p * 2.13 + vec2(1.7, -0.9));
        float cloud_mask = smoothstep(0.52, 0.78, c_noise) * cloud_fade;
        if (cloud_mask > 0.001) {
            float moon_backlit = exp(-dist_m * 4.5);
            vec3 cloud_col = mix(vec3(0.032, 0.040, 0.078), vec3(0.28, 0.38, 0.62), moon_backlit);
            col = mix(col, cloud_col, cloud_mask * 0.52);
        }
    }

    outHdrColor = vec4(col, 1.0);
}
