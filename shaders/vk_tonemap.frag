#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outSrgbColor;

layout(set = 0, binding = 0) uniform sampler2D uHdrTex;

layout(push_constant) uniform TonemapPushConstants {
    vec2 texel_size;
    float exposure;
    float bloom_strength;
    vec2 motion_vel;                // #6/#16 Motion blur screen-space velocity
    float motion_blur_strength;     // #6/#16 Desfoque de movimento [0..1]
    float planar_reflection_strength; // #13 Planar reflection blend [0..1]
    float reflection_line_v;        // #13 Ground/water mirror horizon in UV [0..1]
    float time_sec;
    float contrast;                 // #17 Color grading contrast
    float saturation;               // #17 Color grading saturation
    float temperature;              // #17 Color temperature [-1 cool .. +1 warm]
    float vignette_strength;        // #17 Vignette strength
    float light_scatter;            // #14/#18 Screen-space radial scatter
    float chromatic_aberration;     // #17 Subtle RGB lens fringe
} pc;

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

vec3 extract_bright(vec3 c) {
    const float kThreshold = 1.05;
    const float kKnee = 0.30;
    float br = max(c.r, max(c.g, c.b));
    if (br <= kThreshold - kKnee) {
        return vec3(0.0);
    }
    float soft = clamp(br - kThreshold + kKnee, 0.0, 2.0 * kKnee);
    float soft_term = (soft * soft) / (4.0 * kKnee + 1e-5);
    float contrib = max(soft_term, br - kThreshold) / max(br, 1e-5);
    return c * contrib;
}

vec3 aces_filmic(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec3 linear_to_srgb(vec3 linear_col) {
    vec3 c = clamp(linear_col, 0.0, 1.0);
    vec3 lo = 12.92 * c;
    vec3 hi = 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055;
    return mix(hi, lo, lessThanEqual(c, vec3(0.0031308)));
}

vec3 sample_scene_hdr(vec2 uv) {
    vec2 c_uv = clamp(uv, vec2(0.0), vec2(1.0));
    if (pc.chromatic_aberration > 0.001) {
        vec2 dir = (c_uv - vec2(0.5)) * (pc.chromatic_aberration * 0.006);
        float r = max(texture(uHdrTex, clamp(c_uv + dir, vec2(0.0), vec2(1.0))).r, 0.0);
        float g = max(texture(uHdrTex, c_uv).g, 0.0);
        float b = max(texture(uHdrTex, clamp(c_uv - dir, vec2(0.0), vec2(1.0))).b, 0.0);
        return vec3(r, g, b);
    }
    return max(texture(uHdrTex, c_uv).rgb, vec3(0.0));
}

void main() {
    vec3 hdr = max(texture(uHdrTex, vUv).rgb, vec3(0.0));
    if (pc.chromatic_aberration > 0.001) {
        hdr = sample_scene_hdr(vUv);
    }

    // #6 / #16 Motion Blur / Desfoque de Movimento (9-tap directional Gaussian, center-preserving)
    float vel_len = length(pc.motion_vel);
    if (pc.motion_blur_strength > 0.001 && vel_len > 1e-4) {
        float hud_guard = smoothstep(0.10, 0.24, vUv.y);
        float edge_weight = mix(0.28, 1.0, smoothstep(0.12, 0.85, length(vUv - vec2(0.5)) * 1.45));
        float mb_amt = pc.motion_blur_strength * edge_weight * hud_guard;
        vec2 step_uv = clamp(pc.motion_vel * mb_amt * 0.45, vec2(-0.014), vec2(0.014)) / 4.0;
        vec3 mb_sum = hdr * 0.42;
        float w_sum = 0.42;
        for (int i = -4; i <= 4; ++i) {
            if (i == 0) continue;
            float w = exp(-float(i * i) * 0.34);
            mb_sum += sample_scene_hdr(vUv + step_uv * float(i)) * w;
            w_sum += w;
        }
        hdr = mb_sum / w_sum;
    }

    // #13 Planar Reflection with soft horizon fade, animated procedural water ripples + Fresnel
    if (pc.planar_reflection_strength > 0.001 && vUv.y > pc.reflection_line_v) {
        float dist_below = vUv.y - pc.reflection_line_v;
        float depth_norm = clamp(dist_below / max(1.0 - pc.reflection_line_v, 0.05), 0.0, 1.0);
        float horizon_fade = smoothstep(0.0, 0.075, depth_norm);
        float ripple_a = value_noise(vec2(vUv.x * 24.0 + pc.time_sec * 1.05, dist_below * 44.0 - pc.time_sec * 0.75));
        float ripple_b = sin(dist_below * 130.0 - pc.time_sec * 3.6 + vUv.x * 16.0) * 0.5 + 0.5;
        vec2 refl_uv = vec2(
            clamp(vUv.x + ((ripple_a - 0.5) * 0.009 + (ripple_b - 0.5) * 0.003) * (0.25 + depth_norm), 0.0, 1.0),
            clamp(pc.reflection_line_v - dist_below * 0.94, 0.01, pc.reflection_line_v)
        );
        vec3 refl_hdr = max(texture(uHdrTex, refl_uv).rgb, vec3(0.0));
        float fresnel_r = mix(0.22, 0.85, pow(depth_norm, 0.75));
        float refl_mix = clamp(pc.planar_reflection_strength * fresnel_r * horizon_fade * (1.0 - 0.40 * depth_norm), 0.0, 0.65);
        vec3 wet_tint = mix(vec3(0.55, 0.68, 0.86), vec3(0.45, 0.62, 0.58), 0.35);
        hdr = mix(hdr, refl_hdr * wet_tint + hdr * 0.30, refl_mix);
    }

    // Multi-ring Bloom gather over HDR bright-pass (> 1.05) + #14 Light Scattering
    vec3 bloom = extract_bright(hdr) * 0.18;
    const vec2 kRing8[8] = vec2[8](
        vec2( 1.0,  0.0), vec2(-1.0,  0.0), vec2( 0.0,  1.0), vec2( 0.0, -1.0),
        vec2( 0.7071,  0.7071), vec2(-0.7071,  0.7071),
        vec2( 0.7071, -0.7071), vec2(-0.7071, -0.7071)
    );

    for (int i = 0; i < 8; ++i) {
        vec2 off = kRing8[i] * pc.texel_size * 2.5;
        bloom += extract_bright(texture(uHdrTex, clamp(vUv + off, vec2(0.0), vec2(1.0))).rgb) * 0.065;
    }
    for (int i = 0; i < 8; ++i) {
        vec2 off = kRing8[i] * pc.texel_size * 6.5;
        bloom += extract_bright(texture(uHdrTex, clamp(vUv + off, vec2(0.0), vec2(1.0))).rgb) * 0.032;
    }
    for (int i = 0; i < 4; ++i) {
        vec2 off = kRing8[i + 4] * pc.texel_size * 13.0;
        bloom += extract_bright(texture(uHdrTex, clamp(vUv + off, vec2(0.0), vec2(1.0))).rgb) * 0.018;
    }

    // #18 Screen-space volumetric radial scatter toward bright sky/moon
    vec3 scatter_col = vec3(0.0);
    if (pc.light_scatter > 0.001) {
        vec2 to_light = (vec2(0.76, 0.21) - vUv) * 0.032;
        vec2 suv = vUv;
        float w = 1.0;
        for (int i = 0; i < 6; ++i) {
            suv += to_light;
            scatter_col += extract_bright(texture(uHdrTex, clamp(suv, vec2(0.0), vec2(1.0))).rgb) * (w * 0.035);
            w *= 0.80;
        }
    }

    vec3 color = (hdr + bloom * pc.bloom_strength + scatter_col * pc.light_scatter) * pc.exposure;

    // #17 Color Correction / Grading (White balance temperature, contrast, saturation, shadow cool grade)
    float temp = clamp(pc.temperature, -1.0, 1.0);
    color *= vec3(1.0 + temp * 0.14, 1.0 + temp * 0.02, 1.0 - temp * 0.14);

    float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
    float shadow_weight = 1.0 - smoothstep(0.05, 0.55, luma);
    float hi_weight = smoothstep(0.55, 1.35, luma);
    color *= mix(vec3(1.0), vec3(0.94, 0.98, 1.08), shadow_weight);
    color *= mix(vec3(1.0), vec3(1.04, 1.01, 0.97), hi_weight * 0.5);

    // Mid-gray pivot contrast & Rec.709 saturation
    const float kPivot = 0.18;
    color = max(kPivot + (color - kPivot) * max(pc.contrast, 0.2), vec3(0.0));
    float luma_c = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = max(mix(vec3(luma_c), color, max(pc.saturation, 0.0)), vec3(0.0));

    // ACES Filmic Tonemapping
    vec3 mapped = aces_filmic(color);

    // Gothic radial vignette
    vec2 ndc = vUv * 2.0 - 1.0;
    float r2 = ndc.x * ndc.x * 0.82 + ndc.y * ndc.y;
    float vignette = 1.0 - clamp(pc.vignette_strength, 0.0, 0.9) * smoothstep(0.42, 1.38, r2);
    mapped *= vignette;

    outSrgbColor = vec4(linear_to_srgb(mapped), 1.0);
}
