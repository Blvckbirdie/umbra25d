#version 460 core

layout(location = 0) in vec2 vUv; // [-1, 1] x [-1, 1] normalized ellipse coordinates
layout(location = 1) in vec4 vHdrColorAlpha; // rgb = dark shadow color, a = 0.72 * height_fade
layout(location = 2) in float vVfxMode;

layout(location = 0) out vec4 outHdrColor;

// #12 Soft Shadows: dual-lobe Gaussian penumbra + contact umbra core
void main() {
    float d2 = dot(vUv, vUv);
    if (d2 >= 1.0) {
        discard;
    }
    float umbra = exp(-d2 * 5.2);
    float penumbra = (1.0 - d2) * (1.0 - d2);
    float falloff = mix(penumbra, umbra, 0.45);
    float shadow_alpha = clamp(falloff * vHdrColorAlpha.a, 0.0, 1.0);
    outHdrColor = vec4(vHdrColorAlpha.rgb, shadow_alpha);
}
