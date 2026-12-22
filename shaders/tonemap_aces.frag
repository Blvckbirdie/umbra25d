#version 460 core

layout(location = 0) in vec2 vUv;

layout(location = 0) out vec4 oSrgbColor;

layout(std140, set = 0, binding = 0) uniform TonemapUniforms {
    vec4 uShadowTint;      // Subtle cold slate tint for dark shadows
    vec4 uHighlightTint;   // Warm crimson/amber lift for highlights
    float uExposure;
    float uBloomIntensity;
    float uContrast;
    float uSaturation;
    float uVignetteStrength;
    float uVignetteRadius;
    float uPad0;
    float uPad1;
};

layout(set = 0, binding = 1) uniform sampler2D uSceneHdrTex;
layout(set = 0, binding = 2) uniform sampler2D uBloomTex;

vec3 aces_filmic(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec3 dark_fantasy_grade(vec3 color) {
    float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
    // Split-toning: obsidian-blue shadows, ember-warm highlights
    vec3 splitTint = mix(uShadowTint.rgb, uHighlightTint.rgb, smoothstep(0.12, 0.78, luma));
    color *= mix(vec3(1.0), splitTint, 0.35);

    // S-curve contrast around mid-grey
    color = clamp((color - 0.5) * uContrast + 0.5, 0.0, 1.0);

    // Saturation control preserving intense crimson/arcane emissives
    float gradedLuma = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = mix(vec3(gradedLuma), color, uSaturation);
    return clamp(color, 0.0, 1.0);
}

vec3 linear_to_srgb(vec3 linearColor) {
    vec3 lo = linearColor * 12.92;
    vec3 hi = 1.055 * pow(max(linearColor, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055;
    return mix(hi, lo, lessThanEqual(linearColor, vec3(0.0031308)));
}

void main() {
    vec3 sceneHdr = texture(uSceneHdrTex, vUv).rgb;
    vec3 bloomHdr = texture(uBloomTex, vUv).rgb;

    vec3 hdr = (sceneHdr + bloomHdr * uBloomIntensity) * uExposure;
    vec3 mapped = aces_filmic(hdr);
    vec3 graded = dark_fantasy_grade(mapped);

    // Cinematic gothic vignette
    vec2 centered = vUv * 2.0 - 1.0;
    float dist = length(centered);
    float vignette = 1.0 - smoothstep(uVignetteRadius, uVignetteRadius + 0.65, dist) * uVignetteStrength;
    graded *= clamp(vignette, 0.0, 1.0);

    oSrgbColor = vec4(linear_to_srgb(graded), 1.0);
}
