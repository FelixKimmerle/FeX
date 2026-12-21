#version 450

layout(set = 0, binding = 0) uniform sampler2D u_atlas;

layout(push_constant) uniform PushConstants
{
    vec4 color; // premultiplied alpha
    vec2 inv_target_size;
} pc;

layout(location = 0) in vec2 v_uv;

layout(location = 0) out vec4 out_color;

void main()
{
    out_color = pc.color * texture(u_atlas, v_uv).r;
}
