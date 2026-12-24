#version 450
/* Field phase detection, pass 1.
 * Every pixel of a 16x8 target tests 128 sample points and counts whether the other
 * field matches the same line, or the half line in between (normal interlacing).
 * Only static points with vertical detail take part.
 *
 * Only rows well inside the VI window are sampled. The window border sits on the same
 * row of both fields (it is fixed to the screen, not part of the picture), so it would
 * always vote "same lines" and could outvote the picture during motion.
 */

layout(set = 0, binding = 0) uniform sampler2D uField0;
layout(set = 0, binding = 1) uniform sampler2D uField1;
layout(set = 0, binding = 2) uniform sampler2D uField2;
layout(set = 0, binding = 3) uniform sampler2D uField3;

layout(location = 0) out vec4 FragColor;

layout(push_constant, std430) uniform Registers
{
    int line_step;
    int current_is_top;
    int first_row; // First and last field image row inside the VI window.
    int last_row;
} registers;

float max3(vec3 v)
{
    return max(max(v.r, v.g), v.b);
}

bool is_static(ivec2 p)
{
    float a = max3(abs(texelFetch(uField0, p, 0).rgb - texelFetch(uField2, p, 0).rgb));
    float b = max3(abs(texelFetch(uField1, p, 0).rgb - texelFetch(uField3, p, 0).rgb));
    return max(a, b) < 6.0 / 255.0;
}

void main()
{
    ivec2 size = textureSize(uField0, 0);
    ivec2 tile = ivec2(gl_FragCoord.xy);
    int step_y = registers.line_step;
    // Keep one native line away from both window borders.
    int top_row = registers.first_row + step_y;
    int lines = max((registers.last_row + 1 - step_y - top_row) / step_y - 1, 0);

    float same = 0.0;
    float half_line = 0.0;

    for (int j = 0; j < 16; j++)
    {
        int gy = tile.y * 16 + j;
        int line = top_row + ((2 * gy + 1) * lines) / 256 * step_y;

        for (int i = 0; i < 8; i++)
        {
            int gx = tile.x * 8 + i;
            ivec2 p = ivec2(((2 * gx + 1) * size.x) / 256, line);
            ivec2 q = p + ivec2(0, step_y);

            vec3 cur0 = texelFetch(uField0, p, 0).rgb;
            vec3 cur1 = texelFetch(uField0, q, 0).rgb;
            vec3 prv0 = texelFetch(uField1, p, 0).rgb;
            vec3 prv1 = texelFetch(uField1, q, 0).rgb;

            vec3 top0 = registers.current_is_top != 0 ? cur0 : prv0;
            vec3 top1 = registers.current_is_top != 0 ? cur1 : prv1;
            vec3 bot0 = registers.current_is_top != 0 ? prv0 : cur0;

            if (max3(abs(top1 - top0)) < 24.0 / 255.0 || !is_static(p) || !is_static(q))
                continue;

            float err_same = dot(abs(bot0 - top0), vec3(1.0));
            float err_half = dot(abs(bot0 - 0.5 * (top0 + top1)), vec3(1.0));

            if (err_same < 0.75 * err_half)
                same += 1.0;
            else if (err_half < 0.75 * err_same)
                half_line += 1.0;
        }
    }

    FragColor = vec4(same / 255.0, half_line / 255.0, 0.0, 1.0);
}
