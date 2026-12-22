#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec3 vWorldPos;
layout(location = 2) in vec3 vWorldNormal;
layout(location = 3) in vec3 vWorldTangent;
layout(location = 4) in float vBitangentSign;

// Identical G-Buffer MRT layout to gbuffer_sprite25d.frag for unified lighting
layout(location = 0) out vec4 gAlbedoMetallic;  // RGB = linear albedo, A = metallic
layout(location = 1) out vec4 gNormalRoughness; // XYZ = encoded world normal, A = roughness
layout(location = 2) out vec4 gEmissiveRim;     // RGB = HDR emissive, A = AO * rimMask

layout(std140, set = 0, binding = 2) uniform Material25DUniforms {
    vec4 uAlbedoTint;
    vec4 uRimColorPower;      // rgb = rim color, w = rim power
    vec4 uEmissiveIntensity;  // rgb = emissive color, w = emissive intensity
    vec4 uOutlineColorWidth;  // rgb = outline color, w = outline width
    float uMetallic;
    float uRoughness;
    float uNormalStrength;
    float uHitFlash;
};

layout(set = 0, binding = 4) uniform sampler2D uAlbedoTex;
layout(set = 0, binding = 5) uniform sampler2D uNormalTex;
layout(set = 0, binding = 6) uniform sampler2D uOrmTex;      // R=AO, G=Roughness, B=Metallic
layout(set = 0, binding = 7) uniform sampler2D uEmissiveTex;

void main() {
    vec4 albedoSample = texture(uAlbedoTex, vUv);
    if (albedoSample.a * uAlbedoTint.a < 0.2) {
        discard;
    }

    vec3 orm = texture(uOrmTex, vUv).rgb;
    float ao = orm.r;
    float roughness = clamp(orm.g * uRoughness / 0.30, 0.04, 1.0);
    float metallic = clamp(orm.b * uMetallic / 0.78, 0.0, 1.0);

    // Gram-Schmidt orthonormalized TBN frame
    vec3 N = normalize(vWorldNormal);
    vec3 T = normalize(vWorldTangent - dot(vWorldTangent, N) * N);
    vec3 B = cross(N, T) * vBitangentSign;
    mat3 tbn = mat3(T, B, N);

    vec3 mapN = texture(uNormalTex, vUv).xyz * 2.0 - 1.0;
    mapN.xy *= uNormalStrength;
    vec3 worldNormal = normalize(tbn * normalize(mapN));

    vec3 albedo = albedoSample.rgb * uAlbedoTint.rgb;
    vec3 emissive = texture(uEmissiveTex, vUv).rgb * uEmissiveIntensity.rgb * uEmissiveIntensity.w;
    emissive += vec3(2.8, 2.4, 2.2) * clamp(uHitFlash, 0.0, 1.0);

    gAlbedoMetallic = vec4(albedo, metallic);
    gNormalRoughness = vec4(worldNormal * 0.5 + 0.5, roughness);
    gEmissiveRim = vec4(emissive, clamp(ao, 0.0, 1.0));
}
