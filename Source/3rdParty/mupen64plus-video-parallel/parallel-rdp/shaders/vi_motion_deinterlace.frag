#version 450
/* Motion adaptive deinterlacer.
 *
 * Inputs are the current field (F0) and the three fields before it (F1..F3).
 * F1 and F3 have the opposite parity of F0, F2 has the same parity.
 * Only past fields are used, so no latency is added.
 *
 * - Where nothing moves, F0 and F1 are woven together (full vertical resolution, no bobbing).
 * - Where something moves, only F0 is used and interpolated vertically (same result as bob, no combing).
 * - Some games output the same lines in both fields. vi_field_phase_*.frag detect that,
 *   and then the half line bob offset is not applied, so the picture does not bounce.
 *
 * The border of the VI window is fixed to the screen, so it must not follow the bob offset.
 * Lines inside the window only sample rows inside it, and lines outside only rows outside.
 *
 * All vertical coordinates below are in texel index units of the field images.
 */

layout(set = 0, binding = 0) uniform sampler2D uField0;
layout(set = 0, binding = 1) uniform sampler2D uField1;
layout(set = 0, binding = 2) uniform sampler2D uField2;
layout(set = 0, binding = 3) uniform sampler2D uField3;
layout(set = 0, binding = 4) uniform sampler2D uPhase;

layout(location = 0) out vec4 FragColor;

layout(push_constant, std430) uniform Registers
{
    vec2 inv_output_size;
    float field_offset; // Bob offset of F0. F1 uses the negated value.
    int line_step;      // Texels per native field line (upscaling factor).
    int history_valid;
    int first_row;      // First and last field image row inside the VI window.
    int last_row;
} registers;

const float MOTION_LO = 5.0 / 255.0;
const float MOTION_HI = 14.0 / 255.0;

float max3(vec3 v)
{
    return max(max(v.r, v.g), v.b);
}

// pos is the position of the output line without bob offset, y the row to sample.
float keep_side_of_border(float y, float pos)
{
    float first = float(registers.first_row);
    float last = float(registers.last_row);

    if (pos < first - 0.5)
        return min(y, first - 1.0);
    else if (pos > last + 0.5)
        return max(y, last + 1.0);
    else
        return clamp(y, first, last);
}

vec3 sample_field(sampler2D field, float x, float y, float pos)
{
    y = keep_side_of_border(y, pos);
    float inv_height = 1.0 / float(textureSize(field, 0).y);
    return textureLod(field, vec2(x, (y + 0.5) * inv_height), 0.0).rgb;
}

void main()
{
    vec2 uv = gl_FragCoord.xy * registers.inv_output_size;
    ivec2 size = textureSize(uField0, 0);

    // Position of this output line without any bob offset.
    float pos = uv.y * float(size.y) - 0.5;
    float s0 = pos + registers.field_offset;
    float s1 = pos - registers.field_offset;

    vec3 current = sample_field(uField0, uv.x, s0, pos);

    if (registers.history_valid == 0)
    {
        // Not enough history yet: plain bob.
        FragColor = vec4(current, 1.0);
        return;
    }

    ivec2 center = ivec2(uv.x * float(size.x), uv.y * float(size.y));
    int step_y = registers.line_step;
    ivec2 taps[5] = ivec2[](ivec2(0, 0), ivec2(-1, 0), ivec2(1, 0), ivec2(0, -step_y), ivec2(0, step_y));

    float motion = 0.0;     // Change over time between fields of equal parity.
    float field_diff = 0.0; // Difference between the two parities at the same line.

    for (int i = 0; i < 5; i++)
    {
        ivec2 p = clamp(center + taps[i], ivec2(0), size - 1);
        vec3 f0 = texelFetch(uField0, p, 0).rgb;
        vec3 f1 = texelFetch(uField1, p, 0).rgb;
        vec3 f2 = texelFetch(uField2, p, 0).rgb;
        vec3 f3 = texelFetch(uField3, p, 0).rgb;
        motion = max(motion, max(max3(abs(f0 - f2)), max3(abs(f1 - f3))));
        field_diff = max(field_diff, max3(abs(f0 - f1)));
    }

    bool same_lines = texelFetch(uPhase, ivec2(0), 0).g > 0.5;
    float moving = smoothstep(MOTION_LO, MOTION_HI, motion);

    // Weave: take the line from whichever field actually has it.
    vec3 previous = sample_field(uField1, uv.x, s1, pos);
    float d0 = abs(s0 - floor(s0 + 0.5));
    float d1 = abs(s1 - floor(s1 + 0.5));
    vec3 woven;
    if (d0 < d1 - 0.01)
        woven = current;
    else if (d1 < d0 - 0.01)
        woven = previous;
    else
        woven = 0.5 * (current + previous);

    vec3 unshifted = sample_field(uField0, uv.x, pos, pos);
    vec3 result = mix(woven, same_lines ? unshifted : current, moving);

    if (same_lines)
    {
        // Both fields carry the same lines here: show them at one fixed position.
        vec3 fixed_pos = mix(unshifted, sample_field(uField1, uv.x, pos, pos), 0.5 * (1.0 - moving));
        result = mix(fixed_pos, result, smoothstep(MOTION_LO, MOTION_HI, field_diff));
    }

    FragColor = vec4(result, 1.0);
}
