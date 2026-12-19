#version 450

struct RuleData
{
    vec2 pos_px;
    vec2 size_px;
    uint color_rgba;
    uint pad0;
};

layout(std430, set = 0, binding = 2) readonly buffer RuleBuffer
{
    RuleData instances[];
} g_rules;

layout(push_constant) uniform PushConstants
{
    vec2 inv_target_size;
    vec2 origin_offset_px;
} pc;

layout(location = 0) out vec4 v_color;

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

    vec2 px = inst.pos_px + pc.origin_offset_px + c * inst.size_px;
    vec2 ndc = px * pc.inv_target_size * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);

    uint col = inst.color_rgba;
    v_color = vec4(
        float((col >> 24) & 0xFFu),
        float((col >> 16) & 0xFFu),
        float((col >> 8) & 0xFFu),
        float(col & 0xFFu)
    ) / 255.0;
}
