#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outSrgbColor;

layout(set = 0, binding = 0) uniform sampler2D uHdrTex;

layout(push_constant) uniform TonemapPushConstants {
    vec2 texel_size;
    float exposure;
    float bloom_strength;
} pc;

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

void main() {
    vec3 hdr = max(texture(uHdrTex, vUv).rgb, vec3(0.0));

    // Multi-ring Bloom gather over HDR bright-pass (> 0.85)
    vec3 bloom = extract_bright(hdr) * 0.18;
    const vec2 kRing8[8] = vec2[8](
        vec2( 1.0,  0.0), vec2(-1.0,  0.0), vec2( 0.0,  1.0), vec2( 0.0, -1.0),
        vec2( 0.7071,  0.7071), vec2(-0.7071,  0.7071),
        vec2( 0.7071, -0.7071), vec2(-0.7071, -0.7071)
    );

    // Inner tight glow ring
    for (int i = 0; i < 8; ++i) {
        vec2 off = kRing8[i] * pc.texel_size * 2.5;
        bloom += extract_bright(texture(uHdrTex, vUv + off).rgb) * 0.065;
    }
    // Mid halo ring
    for (int i = 0; i < 8; ++i) {
        vec2 off = kRing8[i] * pc.texel_size * 6.5;
        bloom += extract_bright(texture(uHdrTex, vUv + off).rgb) * 0.032;
    }
    // Wide outer atmospheric bloom ring
    for (int i = 0; i < 4; ++i) {
        vec2 off = kRing8[i + 4] * pc.texel_size * 13.0;
        bloom += extract_bright(texture(uHdrTex, vUv + off).rgb) * 0.018;
    }

    vec3 color = (hdr + bloom * pc.bloom_strength) * pc.exposure;

    // Subtle dark-fantasy cool shadow grade
    float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
    float shadow_weight = 1.0 - smoothstep(0.05, 0.55, luma);
    color *= mix(vec3(1.0), vec3(0.94, 0.98, 1.08), shadow_weight);

    // ACES Filmic Tonemapping
    vec3 mapped = aces_filmic(color);

    // Gothic radial vignette
    vec2 ndc = vUv * 2.0 - 1.0;
    float r2 = ndc.x * ndc.x * 0.82 + ndc.y * ndc.y;
    float vignette = 1.0 - 0.36 * smoothstep(0.42, 1.38, r2);
    mapped *= vignette;

    outSrgbColor = vec4(linear_to_srgb(mapped), 1.0);
}
