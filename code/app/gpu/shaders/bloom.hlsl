// SPDX-License-Identifier: GPL-3.0-or-later
// The bloom's add-back: each world pixel adds the blurred glow around it,
// sampled between the cells' centres, capped at full white, matching
// wh::renderer::gpu::bloom() in whole numbers. Pixels outside the world keep
// their colour as it was.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the game image.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer Bloom : register(b0, space3)
{
    int4 image;    // the game image's width and height, 0, 0
    int4 grid;     // the grid's columns and rows, the cell's side, 0
    uint4 setting; // the strength in 256ths, 0, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<uint4> picture : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<uint> layers : register(t1, space2);
[[vk::binding(2, 2)]] Texture2D<uint4> glow : register(t2, space2);

struct Between
{
    int first;
    int second;
    uint on;
};

static const uint WHOLE = 256u;
static const uint BRIGHTEST = 255u;
static const uint LAYER_WATER_SHADOW = 4u;
static const uint MOST_STRENGTH = 512u;
static const int MOST_CELL = 16;

bool in_world(uint layer)
{
    return layer <= LAYER_WATER_SHADOW;
}

int floor_div(int value, int divisor)
{
    return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
}

Between between(int pixel, int origin, int cell, int count)
{
    const int place = floor_div(((pixel - origin) * int(WHOLE)) + 128, cell) - 128;
    const int first = floor_div(place, int(WHOLE));
    const int last = count - 1;
    Between made;
    made.first = min(max(first, 0), last);
    made.second = min(max(first + 1, 0), last);
    made.on = uint(place - (first * int(WHOLE)));
    return made;
}

uint3 grid_at(int2 at, int4 grid)
{
    const int cell = clamp(grid.z, 1, MOST_CELL);
    const Between across = between(at.x, 0, cell, grid.x);
    const Between down = between(at.y, 0, cell, grid.y);
    const uint3 c00 = glow[uint2(across.first, down.first)].rgb;
    const uint3 c10 = glow[uint2(across.second, down.first)].rgb;
    const uint3 c01 = glow[uint2(across.first, down.second)].rgb;
    const uint3 c11 = glow[uint2(across.second, down.second)].rgb;
    const uint w00 = (WHOLE - across.on) * (WHOLE - down.on);
    const uint w10 = across.on * (WHOLE - down.on);
    const uint w01 = (WHOLE - across.on) * down.on;
    const uint w11 = across.on * down.on;
    const uint area = WHOLE * WHOLE;
    // The four weights sum to area. Splitting each colour about that
    // denominator keeps both sums in 32 bits and rounds only at the end.
    const uint3 whole = ((c00 / area) * w00) + ((c10 / area) * w10) +
                        ((c01 / area) * w01) + ((c11 / area) * w11);
    const uint3 remainder = ((c00 % area) * w00) + ((c10 % area) * w10) +
                            ((c01 % area) * w01) + ((c11 % area) * w11);
    return whole + (remainder / area);
}

uint4 bloom_ps(Placed placed) : SV_Target0
{
    const int2 at = int2(int(placed.position.x), int(placed.position.y));
    const uint4 colour = picture[uint2(at)];
    if (!in_world(layers[uint2(at)])) {
        return colour;
    }

    // Anything higher already saturates the final colour at any nonzero
    // strength. Limit the product without changing the displayed result.
    const uint3 added = min(grid_at(at, grid), BRIGHTEST * WHOLE);
    const uint strength = min(setting.x, MOST_STRENGTH);
    const uint3 bright =
        uint3((added.x * strength) / WHOLE, (added.y * strength) / WHOLE, (added.z * strength) / WHOLE);
    const uint3 lit = min(uint3(colour.x, colour.y, colour.z) + bright, uint3(BRIGHTEST, BRIGHTEST, BRIGHTEST));
    return uint4(lit.x, lit.y, lit.z, colour.a);
}
