// SPDX-License-Identifier: GPL-3.0-or-later
// Builds one level of the radiance cascades' exact occupancy pyramid from the
// level below: each output texel is a 16-bit mask of its 4 by 4 source texels,
// bit (i + j*4) set when the source texel at (cell*4 + i, cell*4 + j) is
// non-empty. Applied to the pixel caster mask it makes the 4x4 pixel mask; to
// that it makes the 16x16 mask of non-empty 4x4 children; and to that the
// 64x64 mask of non-empty 16x16 children.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the output grid.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer RcOccupancy : register(b0, space3)
{
    int4 source; // source grid width, height, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<uint> tiles : register(t0, space2);

uint occupancy_mask(int2 cell)
{
    uint mask = 0u;
    const int2 origin = cell * 4;
    for (int j = 0; j < 4; ++j)
    {
        for (int i = 0; i < 4; ++i)
        {
            const int2 at = origin + int2(i, j);
            if (at.x >= 0 && at.y >= 0 && at.x < source.x && at.y < source.y)
            {
                if (tiles[uint2(at)] != 0u)
                {
                    mask |= 1u << (i + (j * 4));
                }
            }
        }
    }

    return mask;
}

uint4 rc_occupancy_ps(Placed placed) : SV_Target0
{
    const int2 cell = int2(int(placed.position.x), int(placed.position.y));
    return uint4(occupancy_mask(cell), 0u, 0u, 0u);
}
