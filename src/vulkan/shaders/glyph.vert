#version 450

struct GlyphData
{
    vec2 pos_px;
    vec2 size_px;
    vec2 uv_min;
    vec2 uv_max;
};

layout(std430, set = 0, binding = 1) readonly buffer GlyphBuffer
{
    GlyphData instances[];
} g_glyphs;

layout(push_constant) uniform PushConstants
{
    vec4 color; // premultiplied alpha
    vec2 inv_target_size;
} pc;

layout(location = 0) out vec2 v_uv;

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
    GlyphData inst = g_glyphs.instances[gl_InstanceIndex];

    vec2 px = inst.pos_px + c * inst.size_px;
    vec2 ndc = px * pc.inv_target_size * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);

    v_uv = mix(inst.uv_min, inst.uv_max, c);
}
