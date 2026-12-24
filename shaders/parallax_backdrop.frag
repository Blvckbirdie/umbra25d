#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec2 vParallaxUv;

layout(location = 0) out vec4 oHdrColor;

layout(std140, set = 0, binding = 0) uniform ParallaxUniforms {
    vec2 uCameraPos;
    vec2 uParallaxFactor;
    vec2 uViewportSize;
    float uLayerDepth;
    float uTime;
};

layout(std140, set = 0, binding = 1) uniform BackdropStyle {
    vec4 uZenithColor;    // Deep obsidian night sky
    vec4 uHorizonColor;   // Gothic crimson-slate horizon mist
    vec4 uMoonPosRadius;  // xy = uv pos, z = radius, w = intensity
    vec4 uMoonColor;      // rgb = tint, a = haze strength
    float uUseTexture;
    float uFogDensity;
    float uPad0;
    float uPad1;
};

layout(set = 0, binding = 2) uniform sampler2D uBackdropTex;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise2d(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * noise2d(p);
        p = p * 2.04 + vec2(1.7, 9.2);
        a *= 0.5;
    }
    return v;
}

void main() {
    // Vulkan UV: vUv.y = 0 at top (zenith), 1 at bottom (horizon/ground)
    float zenithFactor = smoothstep(0.05, 0.92, 1.0 - vUv.y);
    vec3 sky = mix(uHorizonColor.rgb, uZenithColor.rgb, zenithFactor);

    // Blood/pale gothic moon with volumetric cloud drift
    vec2 aspect = vec2(max(uViewportSize.x / max(uViewportSize.y, 1.0), 1.0), 1.0);
    vec2 moonDelta = (vUv - uMoonPosRadius.xy) * aspect;
    float moonDist = length(moonDelta);
    float moonRadius = max(uMoonPosRadius.z, 1e-4);
    float moonDisc = 1.0 - smoothstep(moonRadius * 0.88, moonRadius, moonDist);
    float moonHalo = exp(-moonDist * 5.2) * uMoonColor.a;

    vec2 cloudUv = vParallaxUv * vec2(3.5, 2.2) + vec2(uTime * 0.015, 0.0);
    float clouds = fbm(cloudUv);
    sky += uMoonColor.rgb * (moonDisc * uMoonPosRadius.w + moonHalo * (0.65 + 0.55 * clouds));
    sky = mix(sky, uHorizonColor.rgb * 0.55, smoothstep(0.45, 0.85, clouds) * 0.35);

    // Optional layered gothic architecture silhouette texture
    vec4 texSample = texture(uBackdropTex, fract(vParallaxUv));
    vec3 finalRgb = mix(sky, mix(sky, texSample.rgb, texSample.a), clamp(uUseTexture, 0.0, 1.0));

    // Distant atmospheric ground haze near bottom of screen (vUv.y -> 1.0)
    float groundFog = smoothstep(0.48, 1.0, vUv.y) * uFogDensity;
    finalRgb = mix(finalRgb, uHorizonColor.rgb * 1.15, clamp(groundFog, 0.0, 0.85));

    oHdrColor = vec4(finalRgb, 1.0);
}
