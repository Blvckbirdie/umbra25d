#version 460 core

layout(location = 0) in vec2 vUv;

layout(location = 0) out vec4 oBloomColor;

layout(std140, set = 0, binding = 0) uniform BloomKawaseUniforms {
    vec2 uTexelSize;
    float uThreshold;
    float uSoftKnee;
    float uFilterRadius;
    int uPassMode; // 0 = Prefilter + Downsample, 1 = Dual Kawase Downsample, 2 = Dual Kawase Upsample
    float uPad0;
    float uPad1;
};

layout(set = 0, binding = 1) uniform sampler2D uSourceTex;

vec3 karis_prefilter(vec3 color) {
    float brightness = max(color.r, max(color.g, color.b));
    float knee = uThreshold * uSoftKnee + 1e-5;
    float soft = clamp(brightness - uThreshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee);
    float contrib = max(soft, brightness - uThreshold) / max(brightness, 1e-5);
    return color * max(contrib, 0.0);
}

vec3 sample_source(vec2 uv, bool prefilter) {
    vec3 c = texture(uSourceTex, clamp(uv, vec2(0.0), vec2(1.0))).rgb;
    return prefilter ? karis_prefilter(c) : c;
}

void main() {
    vec2 halfPixel = uTexelSize * max(uFilterRadius, 0.5);

    if (uPassMode == 0 || uPassMode == 1) {
        // Dual Kawase 5-tap Downsample (with optional soft-knee HDR prefilter on pass 0)
        bool doPrefilter = (uPassMode == 0);
        vec3 sum = sample_source(vUv, doPrefilter) * 4.0;
        sum += sample_source(vUv - halfPixel, doPrefilter);
        sum += sample_source(vUv + halfPixel, doPrefilter);
        sum += sample_source(vUv + vec2( halfPixel.x, -halfPixel.y), doPrefilter);
        sum += sample_source(vUv + vec2(-halfPixel.x,  halfPixel.y), doPrefilter);
        oBloomColor = vec4(sum / 8.0, 1.0);
    } else {
        // Dual Kawase 8-tap Tent Upsample
        vec2 hp = halfPixel;
        vec3 sum = vec3(0.0);
        sum += texture(uSourceTex, vUv + vec2(-hp.x * 2.0,  0.0)).rgb;
        sum += texture(uSourceTex, vUv + vec2(-hp.x,        hp.y)).rgb * 2.0;
        sum += texture(uSourceTex, vUv + vec2( 0.0,         hp.y * 2.0)).rgb;
        sum += texture(uSourceTex, vUv + vec2( hp.x,        hp.y)).rgb * 2.0;
        sum += texture(uSourceTex, vUv + vec2( hp.x * 2.0,  0.0)).rgb;
        sum += texture(uSourceTex, vUv + vec2( hp.x,       -hp.y)).rgb * 2.0;
        sum += texture(uSourceTex, vUv + vec2( 0.0,        -hp.y * 2.0)).rgb;
        sum += texture(uSourceTex, vUv + vec2(-hp.x,       -hp.y)).rgb * 2.0;
        oBloomColor = vec4(sum / 12.0, 1.0);
    }
}
