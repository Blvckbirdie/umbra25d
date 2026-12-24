#version 460 core

layout(location = 0) in vec3 aPosition; // xy = world pos, z = depth plane
layout(location = 1) in vec2 aUv;       // u = trail age [0..1], v = blade width [0=base..1=tip]
layout(location = 2) in vec4 aColor;    // rgb = HDR tint, a = opacity
layout(location = 3) in float aAgeNorm; // [0..1] normalized lifetime

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec4 vColor;
layout(location = 2) out float vAgeNorm;
layout(location = 3) out vec2 vScreenUv;
layout(location = 4) out float vFragDepth;

layout(std140, set = 0, binding = 0) uniform Camera25D {
    mat4 uViewProj;
    mat4 uInvViewProj;
    vec4 uCameraWorldPos;
};

void main() {
    vec4 clipPos = uViewProj * vec4(aPosition, 1.0);
    vUv = aUv;
    vColor = aColor;
    vAgeNorm = aAgeNorm;
    vec3 ndc = clipPos.xyz / max(clipPos.w, 1e-5);
    vScreenUv = ndc.xy * 0.5 + 0.5;
    // Vulkan clip-space depth is already in [0, 1] (unlike OpenGL [-1, 1])
    vFragDepth = clamp(ndc.z, 0.0, 1.0);
    gl_Position = clipPos;
}
