// SPDX-License-Identifier: GPL-3.0-or-later
// One jump-flooding pass over the radiance cascades' occlusion seeds: each
// pixel keeps the nearest seed among its own and its eight neighbours' at the
// jump distance, as an offset in pixels (x, y). Invalid entries carry the
// sentinel (65504, 65504), so the pair fits an R16G16_FLOAT target; an entry
// with x >= 32768 is invalid. The first pass (jump.y != 0) reads the frame's
// caster mask directly instead of a separate seed texture.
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
    int4 jump;  // the jump distance in pixels, whether to seed from casts, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<float2> nearest : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<uint> casts : register(t1, space2);

static const float SENTINEL = 65504.0;
static const float VALID_LIMIT = 32768.0;

bool in_image(int2 at, int2 dims)
{
    return at.x >= 0 && at.y >= 0 && at.x < dims.x && at.y < dims.y;
}

float4 rc_flood_ps(Placed placed) : SV_Target0
{
    const int2 at = int2(int(placed.position.x), int(placed.position.y));
    const int2 dims = int2(image.x, image.y);
    if (!in_image(at, dims))
    {
        return float4(SENTINEL, SENTINEL, 0.0, 1.0);
    }

    const int distance = jump.x;
    if (jump.y != 0)
    {
        // Seed fused into the first flood: a caster is its own nearest seed.
        if (casts[uint2(at)] != 0u)
        {
            return float4(0.0, 0.0, 0.0, 1.0);
        }

        float2 best = float2(SENTINEL, SENTINEL);
        float best_length = 1.0e30;
        for (int down = -1; down <= 1; ++down)
        {
            for (int across = -1; across <= 1; ++across)
            {
                if (across == 0 && down == 0)
                {
                    continue;
                }

                const int2 from = at + int2(across * distance, down * distance);
                if (!in_image(from, dims) || casts[uint2(from)] == 0u)
                {
                    continue;
                }

                const float2 offset = float2(float(from.x - at.x), float(float(from.y - at.y)));
                const float length = dot(offset, offset);
                if (length < best_length)
                {
                    best_length = length;
                    best = offset;
                }
            }
        }

        return float4(best, 0.0, 1.0);
    }

    const float2 self = nearest[uint2(at)];
    float2 best = float2(SENTINEL, SENTINEL);
    float best_length = 1.0e30;
    if (self.x < VALID_LIMIT)
    {
        best = self;
        best_length = dot(self, self);
        if (best_length == 0.0)
        {
            return float4(best, 0.0, 1.0);
        }
    }

    for (int down = -1; down <= 1; ++down)
    {
        for (int across = -1; across <= 1; ++across)
        {
            if (across == 0 && down == 0)
            {
                continue;
            }

            const int2 from = at + int2(across * distance, down * distance);
            if (!in_image(from, dims))
            {
                continue;
            }

            const float2 found = nearest[uint2(from)];
            if (found.x >= VALID_LIMIT)
            {
                continue;
            }

            const float2 offset = found + float2(float(from.x - at.x), float(float(from.y - at.y)));
            const float length = dot(offset, offset);
            if (length < best_length)
            {
                best_length = length;
                best = offset;
            }
        }
    }

    return float4(best, 0.0, 1.0);
}
