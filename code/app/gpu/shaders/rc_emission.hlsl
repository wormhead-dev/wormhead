// SPDX-License-Identifier: GPL-3.0-or-later
// The frame's lights as the radiance cascades' emission field: each world
// pixel's radiance from the frame's explosion and fire lights, in the same
// whole-number light model as resolve.hlsl's light_given(), scaled down so
// half-precision cascade targets hold many lights. Pixels past every light's
// reach are black.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// buffers in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the game image.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer RcEmission : register(b0, space3)
{
    int4 image;         // the game image's width and height, 0, 0
    uint4 light_limits; // 0, the lights uploaded, 0, the records' byte offset
};

// The lights as a grid of 64-by-64 pixel tiles, as resolve.hlsl reads them.
[[vk::binding(0, 2)]] ByteAddressBuffer light_words : register(t0, space2);

static const uint WHOLE = 256u;
static const uint LIGHT_TILE = 64u;
static const float EMISSION_SCALE = 64.0;

// lighting.hh's light_reach().
uint light_reach(uint4 place, int2 at)
{
    const int radius = int(place.z & 0xFFFFu);
    const int2 apart = at - int2(asint(place.x), asint(place.y));
    if (radius == 0 || abs(apart.x) >= radius || abs(apart.y) >= radius)
    {
        return 0u;
    }

    const uint reach = uint(radius * radius);
    const uint distance = uint((apart.x * apart.x) + (apart.y * apart.y));
    if (distance >= reach)
    {
        return 0u;
    }

    const uint fall = ((reach - distance) * WHOLE) / reach;
    return (fall * fall) / WHOLE;
}

// resolve.hlsl's light_given(), which is lighting.hh's light_given().
uint3 light_given(int2 at)
{
    if (light_limits.y == 0u)
    {
        return uint3(0u, 0u, 0u);
    }

    const uint tiles_x = (uint(image.x) + LIGHT_TILE - 1u) / LIGHT_TILE;
    const uint tiles_y = (uint(image.y) + LIGHT_TILE - 1u) / LIGHT_TILE;
    const uint tile = ((uint(at.y) / LIGHT_TILE) * tiles_x) + (uint(at.x) / LIGHT_TILE);
    const uint4 tile_range = light_words.Load4(16u * tile);
    const uint entries_offset_words = tiles_x * tiles_y * 4u;
    uint3 low = uint3(0u, 0u, 0u);
    uint3 high = uint3(0u, 0u, 0u);
    for (uint slot = 0u; slot < tile_range.y; ++slot)
    {
        const uint index = light_words.Load((entries_offset_words + tile_range.x + slot) * 4u);
        const uint4 light = light_words.Load4(light_limits.w + (index * 16u));
        const uint reach = light_reach(light, at) * (light.z >> 16);
        const uint3 colour = uint3(light.w & 0xFFu, (light.w >> 8) & 0xFFu, (light.w >> 16) & 0xFFu);
        const uint3 term = colour * reach;
        const uint3 next = low + term;
        high += uint3(next.x < low.x ? 1u : 0u, next.y < low.y ? 1u : 0u, next.z < low.z ? 1u : 0u);
        low = next;
    }

    return (high << 16u) + (low >> 16u);
}

float4 rc_emission_ps(Placed placed) : SV_Target0
{
    const int2 at = int2(int(placed.position.x), int(placed.position.y));
    const uint3 given = light_given(at);
    return float4(float3(given) / EMISSION_SCALE, 1.0);
}
