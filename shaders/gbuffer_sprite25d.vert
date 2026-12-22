#version 460 core

layout(location = 0) in vec2 aQuadPos; // [-0.5, 0.5]
layout(location = 1) in vec2 aQuadUv;  // [0.0, 1.0]

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec3 vWorldPos;
layout(location = 2) out float vFacing;
layout(location = 3) out float vPivotDepth;

layout(std140, set = 0, binding = 0) uniform Camera25D {
    mat4 uViewProj;
    mat4 uInvViewProj;
    vec4 uCameraWorldPos;
};

layout(std140, set = 0, binding = 1) uniform SpriteInstance {
    mat4 uModel;
    vec4 uUvRect;      // xy = offset, zw = scale
    float uFacing;     // +1.0 right, -1.0 left
    float uPivotDepth; // Normalized depth [0, 1] from Y/Z-sorting
    float uDepthScale; // Depth relief thickness in NDC depth units
    float uPixelSnap;  // > 0.5 enables pixel-grid snapping
};

void main() {
    vec2 localPos = vec2(aQuadPos.x * uFacing, aQuadPos.y);
    vec4 worldPos = uModel * vec4(localPos, 0.0, 1.0);

    vec4 clipPos = uViewProj * worldPos;
    if (uPixelSnap > 0.5) {
        clipPos.xy = floor(clipPos.xy * 256.0 + 0.5) / 256.0;
    }

    vUv = uUvRect.xy + aQuadUv * uUvRect.zw;
    vWorldPos = worldPos.xyz;
    vFacing = uFacing;
    vPivotDepth = uPivotDepth;
    gl_Position = clipPos;
}
