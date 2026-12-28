#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vHdrColorAlpha;
layout(location = 2) in float vVfxMode;

layout(location = 0) out vec4 outHdrColor;

void main() {
    vec3 hdr = vHdrColorAlpha.rgb;
    float alpha = clamp(vHdrColorAlpha.a, 0.0, 1.0);

    if (vVfxMode < 0.5) {
        // Mode 0: Soft radial volumetric point-light scatter halo (vUv in [-1, 1])
        float d = length(vUv);
        if (d >= 1.0) {
            discard;
        }
        float t = 1.0 - d;
        float falloff = t * t * t;
        outHdrColor = vec4(hdr * falloff, alpha);
        return;
    }

    if (vVfxMode < 1.5) {
        // Mode 1: HDR Slash Ribbon crescent (vUv.x = 0 hilt..1 tip, vUv.y = life remaining)
        float u_blade = clamp(vUv.x, 0.0, 1.0);
        float v_life = clamp(vUv.y, 0.0, 1.0);
        float outer_arc = smoothstep(0.08, 0.88, u_blade) * (1.0 - smoothstep(0.92, 1.0, u_blade));
        float core_razor = smoothstep(0.70, 0.92, u_blade) * (1.0 - smoothstep(0.94, 1.0, u_blade));
        float life_curve = v_life * v_life;

        vec3 trail_col = mix(vec3(0.55, 0.14, 0.95), vec3(1.55, 0.28, 0.22), smoothstep(0.15, 0.78, u_blade));
        vec3 hot_core = vec3(4.2, 3.6, 3.2);
        vec3 slash = trail_col * (outer_arc * life_curve * 2.1) + hot_core * (core_razor * life_curve * 1.15);
        outHdrColor = vec4(slash, alpha);
        return;
    }

    if (vVfxMode < 2.5) {
        // Mode 2: HDR Motion-Streaked Spark capsule (vUv.x = 0 tail..1 head, vUv.y = -1..+1 cross)
        float t = clamp(vUv.x, 0.0, 1.0);
        float radial = abs(vUv.y);
        float width_taper = mix(0.45, 1.0, t);
        float norm_d = radial / max(width_taper, 0.05);
        if (norm_d >= 1.0) {
            discard;
        }
        float halo_w = 1.0 - smoothstep(0.0, 1.0, norm_d);
        float core_w = 1.0 - smoothstep(0.0, 0.42, norm_d);
        float tail_fade = mix(0.28, 1.0, t);

        float peak = max(max(hdr.r, hdr.g), max(hdr.b, 1.0));
        vec3 hot_core = vec3(1.0, 0.96, 0.88) * (peak * 1.35);
        vec3 spark = (hdr * (halo_w * halo_w * 0.85) + hot_core * (core_w * core_w * 0.95)) * tail_fade;
        outHdrColor = vec4(spark, alpha);
        return;
    }

    if (vVfxMode < 3.5) {
        // Mode 3: Spectral Afterimage / Flat additive quad
        outHdrColor = vec4(hdr, alpha);
        return;
    }

    // Mode 4: Non-additive alpha-blended dark blood droplet / stone dust (vUv in [-1, 1])
    float d = length(vUv);
    if (d >= 1.0) {
        discard;
    }
    float soft = 1.0 - smoothstep(0.25, 1.0, d);
    float edge_dark = mix(0.65, 1.0, 1.0 - d);
    outHdrColor = vec4(hdr * edge_dark, alpha * soft);
}
