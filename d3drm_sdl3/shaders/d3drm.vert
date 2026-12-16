#version 450

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec4 inColor;
layout(location = 2) in vec2 inUV;

layout(set = 1, binding = 0) uniform VertexUniforms {
    mat4 uMVP;
};

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec2 fragUV;

void main() {
    gl_Position = uMVP * vec4(inPos, 1.0);
    fragColor = inColor;
    fragUV = inUV;
}
