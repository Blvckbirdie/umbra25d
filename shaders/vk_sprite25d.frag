#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vTint;
layout(location = 2) in vec4 vExtra; // x = hit_flash, y = is_ghost, z = rim_strength, w = unused

layout(location = 0) out vec4 outHdrColor;

// Atlas texture uses VK_FORMAT_R8G8B8A8_SRGB so hardware sampling decodes sRGB -> linear RGB
layout(set = 0, binding = 0) uniform sampler2D uAtlasTex;

void main() {
    vec4 texel = texture(uAtlasTex, vUv);
    float out_alpha = clamp(texel.a * vTint.a, 0.0, 1.0);
    if (out_alpha < 0.02) {
        discard;
    }

    vec3 color_hdr = texel.rgb * vTint.rgb;
    float hit_flash = clamp(vExtra.x, 0.0, 1.0);
    float is_ghost = vExtra.y;
    float rim_strength = max(vExtra.z, 0.0);

    if (is_ghost > 0.5) {
        float luma = dot(texel.rgb, vec3(0.2126, 0.7152, 0.0722));
        color_hdr = vTint.rgb * (0.55 + 1.15 * luma);
    } else {
        if (rim_strength > 0.01) {
            float edge_lift = clamp(1.0 - texel.a, 0.0, 1.0);
            color_hdr += vTint.rgb * (edge_lift * rim_strength * 0.35);
        }
        if (hit_flash > 0.001) {
            color_hdr = mix(color_hdr, vec3(1.0, 0.94, 0.85), hit_flash * 0.85);
            color_hdr += vec3(1.8, 1.5, 1.15) * hit_flash;
        }
    }

    outHdrColor = vec4(color_hdr, out_alpha);
}
