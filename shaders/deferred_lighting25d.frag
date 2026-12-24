#version 460 core

layout(location = 0) in vec2 vUv;

layout(location = 0) out vec4 oHdrColor;

struct PointLight25D {
    vec4 posRadius;      // xyz = world position (z = 2.5D plane offset), w = radius
    vec4 colorIntensity; // rgb = linear color, w = intensity
};

layout(std140, set = 0, binding = 0) uniform Camera25D {
    mat4 uViewProj;
    mat4 uInvViewProj;
    vec4 uCameraWorldPos;
};

layout(std140, set = 0, binding = 1) uniform Lighting25DUniforms {
    vec4 uDirLightDir;      // xyz = normalized direction toward light, w = wrap factor
    vec4 uDirLightColor;    // rgb = linear color, w = intensity
    vec4 uSkyAmbient;       // rgb = upper hemisphere gothic moonlight, w = ambient strength
    vec4 uGroundAmbient;    // rgb = lower hemisphere crimson/shadow bounce, w = cel softness
    vec4 uRimColorPower;    // rgb = rim tint (Shadow Hunter blue/crimson), w = fresnel power
    float uRimIntensity;
    uint uPointLightCount;
    float uPad0;
    float uPad1;
};

layout(std430, set = 0, binding = 2) readonly buffer PointLightBuffer {
    PointLight25D uPointLights[];
};

layout(set = 0, binding = 3) uniform sampler2D gAlbedoMetallic;
layout(set = 0, binding = 4) uniform sampler2D gNormalRoughness;
layout(set = 0, binding = 5) uniform sampler2D gEmissiveRim;
layout(set = 0, binding = 6) uniform sampler2D gDepth;

const float kPi = 3.14159265359;

float distribution_ggx(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float denom = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
    return a2 / max(kPi * denom * denom, 1e-5);
}

float geometry_schlick_ggx(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
}

float geometry_smith(vec3 N, vec3 V, vec3 L, float roughness) {
    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    return geometry_schlick_ggx(NdotV, roughness) * geometry_schlick_ggx(NdotL, roughness);
}

vec3 fresnel_schlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 eval_cel_pbr(
    vec3 N,
    vec3 V,
    vec3 L,
    vec3 radiance,
    vec3 albedo,
    float metallic,
    float roughness,
    float celSoftness) {
    vec3 H = normalize(V + L);
    float rawNdotL = dot(N, L);
    float NdotL = max(rawNdotL, 0.0);
    float NdotV = max(dot(N, V), 1e-4);

    // Wrapped + smoothstep stylized diffuse ramp preserving dense dark-fantasy shadows
    float wrap = uDirLightDir.w;
    float wrapped = clamp((rawNdotL + wrap) / max(1.0 + wrap, 1e-4), 0.0, 1.0);
    float stylizedDiffuse = mix(NdotL, smoothstep(0.08, 0.08 + max(celSoftness, 0.15), wrapped), 0.45);

    vec3 F0 = mix(vec3(0.04), albedo, metallic);
    float D = distribution_ggx(N, H, roughness);
    float G = geometry_smith(N, V, L, roughness);
    vec3 F = fresnel_schlick(max(dot(H, V), 0.0), F0);

    vec3 specular = (D * G * F) / max(4.0 * NdotV * max(NdotL, 0.05), 1e-4);
    vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
    vec3 diffuse = (kD * albedo / kPi) * stylizedDiffuse;

    return (diffuse + specular * max(NdotL, 0.0)) * radiance;
}

vec3 reconstruct_world_pos(vec2 uv, float depth) {
    // Vulkan depth buffer stores NDC Z directly in [0, 1] (unlike OpenGL [-1, 1])
    vec4 ndc = vec4(uv * 2.0 - 1.0, depth, 1.0);
    vec4 world = uInvViewProj * ndc;
    return world.xyz / max(world.w, 1e-5);
}

void main() {
    float depth = texture(gDepth, vUv).r;
    if (depth >= 0.9999) {
        discard;
    }

    vec4 albedoMetal = texture(gAlbedoMetallic, vUv);
    vec4 normalRough = texture(gNormalRoughness, vUv);
    vec4 emissiveAo = texture(gEmissiveRim, vUv);

    vec3 albedo = albedoMetal.rgb;
    float metallic = clamp(albedoMetal.a, 0.0, 1.0);
    vec3 N = normalize(normalRough.xyz * 2.0 - 1.0);
    float roughness = clamp(normalRough.a, 0.04, 1.0);
    vec3 emissive = emissiveAo.rgb;
    float ao = clamp(emissiveAo.a, 0.0, 1.0);

    vec3 worldPos = reconstruct_world_pos(vUv, depth);
    vec3 V = normalize(uCameraWorldPos.xyz - worldPos);
    float celSoftness = uGroundAmbient.w;

    // 1. Directional moonlight / key light
    vec3 Ldir = normalize(uDirLightDir.xyz);
    vec3 dirRadiance = uDirLightColor.rgb * uDirLightColor.w;
    vec3 Lo = eval_cel_pbr(N, V, Ldir, dirRadiance, albedo, metallic, roughness, celSoftness);

    // 2. Dynamic 2D/2.5D point lights (torches, arcane orbs, slash flashes)
    uint count = min(uPointLightCount, 128u);
    for (uint i = 0u; i < count; ++i) {
        PointLight25D pl = uPointLights[i];
        vec3 toLight = pl.posRadius.xyz - worldPos;
        float dist = length(toLight);
        float radius = max(pl.posRadius.w, 0.001);
        if (dist >= radius) {
            continue;
        }
        vec3 L = toLight / max(dist, 1e-4);
        float ratio = clamp(dist / radius, 0.0, 1.0);
        float window = pow(max(1.0 - ratio * ratio * ratio * ratio, 0.0), 2.0);
        float atten = window / (1.0 + dist * dist);
        vec3 radiance = pl.colorIntensity.rgb * (pl.colorIntensity.w * atten);
        Lo += eval_cel_pbr(N, V, L, radiance, albedo, metallic, roughness, celSoftness);
    }

    // 3. Hemisphere dark-fantasy ambient + metallic grazing reflection hint
    float hemi = N.y * 0.5 + 0.5;
    vec3 ambientColor = mix(uGroundAmbient.rgb, uSkyAmbient.rgb, hemi) * uSkyAmbient.w;
    vec3 ambient = ambientColor * albedo * (1.0 - 0.55 * metallic) * ao;

    // 4. Dramatic Shadow Hunter Fresnel Rim Light for silhouette readability
    float ndotv = clamp(dot(N, V), 0.0, 1.0);
    float fresnelRim = pow(1.0 - ndotv, max(uRimColorPower.w, 1.0));
    float directionalRimGate = smoothstep(-0.35, 0.65, dot(N, Ldir) * 0.5 + 0.5);
    vec3 rimTint = mix(uRimColorPower.rgb, uRimColorPower.rgb * 0.7 + albedo * 0.6, metallic * 0.45);
    vec3 rimLight = rimTint * (fresnelRim * uRimIntensity * directionalRimGate * (0.45 + 0.55 * ao));

    vec3 color = ambient + Lo + rimLight + emissive;
    oHdrColor = vec4(color, 1.0);
}
