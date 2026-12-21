#version 450

struct RuleData
{
    vec2 pos_px;
    vec2 size_px;
};

layout(std430, set = 0, binding = 2) readonly buffer RuleBuffer
{
    RuleData instances[];
} g_rules;

layout(push_constant) uniform PushConstants
{
    vec4 color; // premultiplied alpha
    vec2 inv_target_size;
} pc;

void main()
{
    const vec2 corners[6] = vec2[](
        vec2(0.0, 0.0),
        vec2(1.0, 0.0),
        vec2(1.0, 1.0),
        vec2(0.0, 0.0),
        vec2(1.0, 1.0),
        vec2(0.0, 1.0)
    );
    vec2 c = corners[gl_VertexIndex];
    RuleData inst = g_rules.instances[gl_InstanceIndex];

    vec2 px = inst.pos_px + c * inst.size_px;
    vec2 ndc = px * pc.inv_target_size * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
