#version 450

layout(set = 1, binding = 1) uniform sampler2D uTex;

layout(location = 0) in vec4 inColor;
layout(location = 1) in vec2 inUV;

layout(location = 0) out vec4 outColor;

void main()
{
    outColor = texture(uTex, inUV) * inColor;
}
