// SPDX-License-Identifier: GPL-3.0-or-later
// One jump-flooding pass over the radiance cascades' occlusion seeds: each
// pixel keeps the nearest seed among its own and its eight neighbours' at the
// jump distance, as an offset in pixels (x, y) with its fourth channel 1
// where there is one. Jumping halves each pass, down to one pixel.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the game image.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer RcFlood : register(b0, space3)
{
    int4 image; // the game image's width and height, 0, 0
    int4 jump;  // the jump distance in pixels, 0, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<float4> nearest : register(t0, space2);

float4 rc_flood_ps(Placed placed) : SV_Target0
{
    const int2 at = int2(int(placed.position.x), int(placed.position.y));
    const int2 dims = int2(image.x, image.y);
    float4 best = nearest[uint2(at)];
    float best_length = 1.0e30;
    if (best.w > 0.5)
    {
        best_length = dot(best.xy, best.xy);
    }
    else
    {
        best = float4(0.0, 0.0, 0.0, 0.0);
    }

    const int distance = jump.x;
    for (int down = -1; down <= 1; ++down)
    {
        for (int across = -1; across <= 1; ++across)
        {
            if (across == 0 && down == 0)
            {
                continue;
            }

            const int2 from = at + int2(across * distance, down * distance);
            if (from.x < 0 || from.y < 0 || from.x >= dims.x || from.y >= dims.y)
            {
                continue;
            }

            const float4 found = nearest[uint2(from)];
            if (found.w < 0.5)
            {
                continue;
            }

            const float2 offset = found.xy + float2(float(from.x - at.x), float(from.y - at.y));
            const float length = dot(offset, offset);
            if (length < best_length)
            {
                best_length = length;
                best = float4(offset, 0.0, 1.0);
            }
        }
    }

    return best;
}
