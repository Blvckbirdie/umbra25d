#version 460 core

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec3 vWorldPos;
layout(location = 2) in float vFacing;
layout(location = 3) in float vPivotDepth;

// G-Buffer MRTs shared identically with 3D skinned meshes
layout(location = 0) out vec4 gAlbedoMetallic;  // RGB = linear albedo, A = metallic
layout(location = 1) out vec4 gNormalRoughness; // XYZ = encoded world normal, A = roughness
layout(location = 2) out vec4 gEmissiveRim;     // RGB = HDR emissive, A = AO * rimMask

layout(std140, set = 0, binding = 1) uniform SpriteInstance {
    mat4 uModel;
    vec4 uUvRect;
    float uFacing;
    float uPivotDepth;
    float uDepthScale;
    float uPixelSnap;
};

layout(std140, set = 0, binding = 2) uniform Material25DUniforms {
    vec4 uAlbedoTint;
    vec4 uRimColorPower;      // rgb = rim color, w = rim power
    vec4 uEmissiveIntensity;  // rgb = emissive color, w = emissive intensity
    vec4 uOutlineColorWidth;  // rgb = outline color, w = outline width (px)
    float uMetallic;
    float uRoughness;
    float uNormalStrength;
    float uHitFlash;
};

layout(set = 0, binding = 3) uniform sampler2D uAlbedoTex;
layout(set = 0, binding = 4) uniform sampler2D uNormalTex;
layout(set = 0, binding = 5) uniform sampler2D uDrmoTex;     // R=depth, G=roughness, B=metallic, A=ao
layout(set = 0, binding = 6) uniform sampler2D uEmissiveTex;

void main() {
    vec4 albedoSample = texture(uAlbedoTex, vUv);
    vec2 texel = 1.0 / vec2(textureSize(uAlbedoTex, 0));

    // Subtle alpha-edge outline for dark-fantasy silhouette separation
    float alpha = albedoSample.a * uAlbedoTint.a;
    bool isOutline = false;
    if (alpha < 0.15 && uOutlineColorWidth.w > 0.01) {
        vec2 stepUv = texel * uOutlineColorWidth.w;
        float nAlpha = max(
            max(texture(uAlbedoTex, vUv + vec2( stepUv.x, 0.0)).a,
                texture(uAlbedoTex, vUv + vec2(-stepUv.x, 0.0)).a),
            max(texture(uAlbedoTex, vUv + vec2(0.0,  stepUv.y)).a,
                texture(uAlbedoTex, vUv + vec2(0.0, -stepUv.y)).a)
        );
        if (nAlpha > 0.45) {
            isOutline = true;
        } else {
            discard;
        }
    } else if (alpha < 0.15) {
        discard;
    }

    vec4 drmo = texture(uDrmoTex, vUv);
    float heightDepth = drmo.r;
    float roughness = clamp(drmo.g * uRoughness / 0.30, 0.04, 1.0);
    float metallic = clamp(drmo.b * uMetallic / 0.78, 0.0, 1.0);
    float ao = drmo.a;

    // Reconstruct tangent/object-space normal and mirror X properly when flipped
    vec3 rawNormal = texture(uNormalTex, vUv).xyz * 2.0 - 1.0;
    rawNormal.xy *= uNormalStrength;
    rawNormal.x *= (vFacing < 0.0 ? -1.0 : 1.0);
    vec3 worldNormal = normalize(mat3(uModel) * normalize(rawNormal));

    vec3 albedo = albedoSample.rgb * uAlbedoTint.rgb;
    vec3 emissive = texture(uEmissiveTex, vUv).rgb * uEmissiveIntensity.rgb * uEmissiveIntensity.w;

    if (isOutline) {
        albedo = mix(uOutlineColorWidth.rgb, albedo * 0.25, 0.25);
        metallic = 0.05;
        roughness = 0.85;
        emissive = vec3(0.0);
        heightDepth = 0.25;
    }

    // Instant combat hit-flash feedback
    emissive += vec3(2.8, 2.4, 2.2) * clamp(uHitFlash, 0.0, 1.0);

    // Write shared depth buffer for true 2.5D intersection with 3D meshes & VFX
    // Closer height values map to smaller gl_FragDepth in standard [0, 1] Z
    float fragDepth = clamp(vPivotDepth - (heightDepth - 0.5) * uDepthScale, 0.0001, 0.9999);
    gl_FragDepth = fragDepth;

    gAlbedoMetallic = vec4(albedo, metallic);
    gNormalRoughness = vec4(worldNormal * 0.5 + 0.5, roughness);
    gEmissiveRim = vec4(emissive, clamp(ao, 0.0, 1.0));
}
