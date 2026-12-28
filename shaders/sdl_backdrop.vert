#version 460 core

layout(location = 0) out vec2 vUv;

void main() {
    // SDL3 GPU uses Y-up NDC (+1 = top, -1 = bottom) while textures/frag uv use (0,0) = top-left
    vec2 uv = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    vUv = vec2(uv.x, 1.0 - uv.y);
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
