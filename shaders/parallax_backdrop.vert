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
    // Fullscreen triangle covering Vulkan NDC [-1, 1] with vUv (0,0)=top-left .. (1,1)=bottom-right
    vec2 uv = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    vec2 ndc = uv * 2.0 - 1.0;
    vUv = uv;
    vParallaxUv = vUv + uCameraPos * uParallaxFactor;
    gl_Position = vec4(ndc, clamp(uLayerDepth, 0.0, 0.9999), 1.0);
}
