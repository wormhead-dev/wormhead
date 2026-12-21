// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' occlusion seeds: each pixel that the frame marked as
// a caster is its own nearest caster, its offset (0, 0); any other starts
// with none.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the game image.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer RcSeed : register(b0, space3)
{
    int4 image; // the game image's width and height, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<uint> casts : register(t0, space2);

float4 rc_seed_ps(Placed placed) : SV_Target0
{
    const int2 at = int2(int(placed.position.x), int(placed.position.y));
    if (at.x >= image.x || at.y >= image.y)
    {
        return float4(0.0, 0.0, 0.0, 0.0);
    }

    const uint cast = casts[uint2(at)];
    return float4(0.0, 0.0, 0.0, cast != 0u ? 1.0 : 0.0);
}
