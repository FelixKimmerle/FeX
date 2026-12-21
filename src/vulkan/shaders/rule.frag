#version 450

layout(push_constant) uniform PushConstants
{
    vec4 color; // premultiplied alpha
    vec2 inv_target_size;
} pc;

layout(location = 0) out vec4 out_color;

void main()
{
    out_color = pc.color;
}
