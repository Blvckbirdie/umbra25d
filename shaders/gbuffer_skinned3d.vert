#version 460 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aTangent; // xyz = tangent, w = bitangent handedness
layout(location = 3) in vec2 aUv;
layout(location = 4) in uvec4 aJoints;
layout(location = 5) in vec4 aWeights;

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec3 vWorldPos;
layout(location = 2) out vec3 vWorldNormal;
layout(location = 3) out vec3 vWorldTangent;
layout(location = 4) out float vBitangentSign;

layout(std140, set = 0, binding = 0) uniform Camera25D {
    mat4 uViewProj;
    mat4 uInvViewProj;
    vec4 uCameraWorldPos;
};

layout(std140, set = 0, binding = 1) uniform SkinnedInstance {
    mat4 uModel;
    uint uBoneOffset;
    float uDepthBias;
    float uFacing;
    float uPad;
};

layout(std430, set = 0, binding = 3) readonly buffer BonePalette {
    mat4 uBones[];
};

void main() {
    // Normalize LBS weights defensively against unnormalized glTF imports
    float weightSum = max(aWeights.x + aWeights.y + aWeights.z + aWeights.w, 1e-5);
    vec4 w = aWeights / weightSum;

    mat4 skinMatrix =
        w.x * uBones[uBoneOffset + aJoints.x] +
        w.y * uBones[uBoneOffset + aJoints.y] +
        w.z * uBones[uBoneOffset + aJoints.z] +
        w.w * uBones[uBoneOffset + aJoints.w];

    vec4 skinnedPos = skinMatrix * vec4(aPosition, 1.0);
    mat3 skinRot = mat3(skinMatrix);

    vec4 worldPos = uModel * skinnedPos;
    mat3 normalMatrix = transpose(inverse(mat3(uModel) * skinRot));

    vWorldPos = worldPos.xyz;
    vWorldNormal = normalize(normalMatrix * aNormal);
    vWorldTangent = normalize(mat3(uModel) * (skinRot * aTangent.xyz));
    vBitangentSign = aTangent.w;
    vUv = aUv;

    vec4 clipPos = uViewProj * worldPos;
    clipPos.z += uDepthBias * clipPos.w;
    gl_Position = clipPos;
}
