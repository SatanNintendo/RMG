#version 450
/* Field phase detection, pass 2.
 * Adds up the votes and keeps the decision in a 1x1 image with hysteresis.
 * r = accumulator, g = decision (1 = both fields carry the same lines).
 */

layout(set = 0, binding = 0) uniform sampler2D uTiles;
layout(set = 0, binding = 1) uniform sampler2D uPrevious;

layout(location = 0) out vec4 FragColor;

layout(push_constant, std430) uniform Registers
{
    int has_previous;
} registers;

void main()
{
    float same = 0.0;
    float half_line = 0.0;

    for (int y = 0; y < 8; y++)
    {
        for (int x = 0; x < 16; x++)
        {
            vec2 v = texelFetch(uTiles, ivec2(x, y), 0).rg;
            same += floor(v.r * 255.0 + 0.5);
            half_line += floor(v.g * 255.0 + 0.5);
        }
    }

    vec2 state = vec2(0.0);
    if (registers.has_previous != 0)
        state = texelFetch(uPrevious, ivec2(0), 0).rg;

    float total = same + half_line;

    // Too few usable points (black screen, everything moving): keep the last decision.
    if (total >= 48.0)
    {
        float ratio = same / total;
        if (ratio > 0.6)
            state.r = min(state.r + 0.34, 1.0);
        else if (ratio < 0.4)
            state.r = max(state.r - 0.34, 0.0);

        if (state.r > 0.9)
            state.g = 1.0;
        else if (state.r < 0.1)
            state.g = 0.0;
    }

    FragColor = vec4(state, 0.0, 1.0);
}
