#version 460 core

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec2 vParallaxUv;

layout(std140, set = 0, binding = 0) uniform ParallaxUniforms {
    vec2 uCameraPos;
    vec2 uParallaxFactor;
    vec2 uViewportSize;
    float uLayerDepth;
    float uTime;
};

void main() {
    // Fullscreen triangle without vertex buffer
    const vec2 positions[3] = vec2[3](
        vec2(-1.0, -1.0),
        vec2( 3.0, -1.0),
        vec2(-1.0,  3.0)
    );
    vec2 ndc = positions[gl_VertexIndex];
    vUv = ndc * 0.5 + 0.5;
    vParallaxUv = vUv + uCameraPos * uParallaxFactor;
    gl_Position = vec4(ndc, clamp(uLayerDepth, 0.0, 0.9999), 1.0);
}
