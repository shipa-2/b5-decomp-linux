#version 450

layout(location = 0) in vec4 inPos;
layout(location = 1) in vec4 inColor;
layout(location = 2) in vec2 inUV;

layout(push_constant) uniform VsParams
{
    vec4 screenScale;
    vec4 flags;
} params;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUV;

void main()
{
    vec4 pos = inPos;
    if (params.flags.x > 0.5)
    {
        float rhw = pos.w > 0.00001 ? pos.w : 1.0;
        pos = vec4((pos.x * params.screenScale.x + params.screenScale.z) * rhw,
                   (pos.y * params.screenScale.y + params.screenScale.w) * rhw,
                   pos.z * rhw, rhw);
    }
    gl_Position = pos;
    gl_PointSize = 1.0;
    outColor = params.flags.y > 0.5 ? inColor : vec4(1.0);
    outUV = inUV;
}
