#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D uHudTex;

void main() {
    vec4 hud = texture(uHudTex, vUv);
    if (hud.a < 0.004) {
        discard;
    }
    outColor = hud;
}
