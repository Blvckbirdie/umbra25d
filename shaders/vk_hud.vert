#version 460 core

layout(location = 0) out vec2 vUv;

void main() {
    // Fullscreen triangle covering Vulkan NDC [-1, 1] with vUv (0,0)=top-left .. (1,1)=bottom-right
    vec2 uv = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    vUv = uv;
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
