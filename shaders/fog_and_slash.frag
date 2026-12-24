#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vColor;
layout(location = 2) in float vAgeNorm;
layout(location = 3) in vec2 vScreenUv;
layout(location = 4) in float vFragDepth;

layout(location = 0) out vec4 oHdrColor;

layout(std140, set = 0, binding = 1) uniform FogSlashUniforms {
    vec4 uCoreColor;        // Hot inner slash edge (HDR white/crimson)
    vec4 uOuterColor;       // Outer arcane trail color (crimson/indigo)
    vec4 uFogColorDensity;  // rgb = ground mist tint, w = fog density
    float uTime;
    float uMode;            // 0.0 = HDR Slash Ribbon, 1.0 = Atmospheric Ground Fog
    float uSoftDepthRange;
    float uHdrBoost;
};

layout(set = 0, binding = 2) uniform sampler2D uSceneDepth;

float hash21(vec2 p) {
    p = fract(p * vec2(234.34, 435.345));
    p += dot(p, p + 34.23);
    return fract(p.x * p.y);
}

float noise2d(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(hash21(i), hash21(i + vec2(1.0, 0.0)), u.x),
        mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), u.x),
        u.y
    );
}

float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * noise2d(p);
        p = p * 2.07 + vec2(3.1, 7.4);
        a *= 0.5;
    }
    return v;
}

void main() {
    float sceneDepth = texture(uSceneDepth, vScreenUv).r;
    float depthFade = clamp((sceneDepth - vFragDepth) / max(uSoftDepthRange, 1e-4), 0.0, 1.0);

    if (uMode < 0.5) {
        // HDR Sword Slash Arc Ribbon Trail (Castlevania SoTN / Shadow Hunter energy arc)
        float lifeFade = pow(clamp(1.0 - vAgeNorm, 0.0, 1.0), 1.65);
        vec2 noiseUv = vec2(vUv.x * 5.5 - uTime * 7.0, vUv.y * 2.8);
        float streakNoise = fbm(noiseUv);

        // Concentrate brilliance along blade tip edge (v -> 1.0) with eroded tail
        float tipMask = smoothstep(0.08, 0.88, vUv.y);
        float hotEdge = smoothstep(0.72, 0.98, vUv.y) * (1.0 - smoothstep(0.15, 0.95, vAgeNorm));
        float erosion = smoothstep(vAgeNorm * 0.78, vAgeNorm * 0.78 + 0.28, streakNoise + tipMask * 0.45);
        float alpha = clamp(lifeFade * tipMask * erosion * vColor.a, 0.0, 1.0);

        if (alpha < 0.01) {
            discard;
        }

        vec3 arcColor = mix(uOuterColor.rgb, uCoreColor.rgb, clamp(hotEdge + streakNoise * 0.35, 0.0, 1.0));
        vec3 hdrRgb = arcColor * vColor.rgb * (uHdrBoost * (0.65 + 1.35 * hotEdge));
        oHdrColor = vec4(hdrRgb * alpha, alpha);
    } else {
        // Volumetric-feeling 2D gothic ground mist with soft depth intersection
        vec2 drift1 = vUv * vec2(4.2, 2.0) + vec2(uTime * 0.08, -uTime * 0.02);
        vec2 drift2 = vUv * vec2(7.5, 3.2) + vec2(-uTime * 0.05, uTime * 0.015);
        float mist = fbm(drift1) * 0.65 + fbm(drift2) * 0.35;
        float verticalMask = (1.0 - smoothstep(0.08, 1.0, vUv.y)) * smoothstep(0.0, 0.18, vUv.y);
        float alpha = clamp(mist * verticalMask * uFogColorDensity.w * depthFade * vColor.a, 0.0, 0.85);
        vec3 fogRgb = uFogColorDensity.rgb * vColor.rgb;
        oHdrColor = vec4(fogRgb, alpha);
    }
}
