#version 450

layout(location = 0) in vec4 fragColor;
layout(location = 1) in vec2 fragUV;

layout(set = 2, binding = 0) uniform sampler2D uTex;

layout(set = 3, binding = 0) uniform FragUniforms {
    vec4 uParams; // x = useTexture (0 or 1), y = alphaTest (0 or 1)
};

layout(location = 0) out vec4 outColor;

void main() {
    vec4 col = fragColor;
    if (uParams.x > 0.5) {
        vec4 texel = texture(uTex, fragUV);
        if (uParams.y > 0.5 && texel.a < 0.5) {
            discard;
        }
        col *= texel;
    }
    outColor = col;
}
