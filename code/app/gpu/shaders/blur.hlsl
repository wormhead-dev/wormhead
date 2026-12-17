// SPDX-License-Identifier: GPL-3.0-or-later
// One pass of the bloom grid's separable tent blur: along the rows or down
// the columns, each output cell weighing the cells around it by radius + 1 -
// steps away over (radius + 1)^2, the cells past the grid's edge none.
// Whole numbers, matching wh::renderer::gpu::blurred().
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the grid's cells.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer Blur : register(b0, space3)
{
    int4 grid;  // the grid's columns and rows, 0, 0
    int4 along; // the radius, 1 along the rows or 0 down the columns, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<uint4> cells : register(t0, space2);

static const int MOST_RADIUS = 16;

uint4 blur_ps(Placed placed) : SV_Target0
{
    const int column = int(placed.position.x);
    const int row = int(placed.position.y);
    const int radius = clamp(along.x, 0, MOST_RADIUS);
    const bool across = along.y != 0;
    const uint total = uint((radius + 1) * (radius + 1));
    uint3 sum = uint3(0u, 0u, 0u);

    for (int step = -radius; step <= radius; ++step) {
        const int from_column = across ? column + step : column;
        const int from_row = across ? row : row + step;
        if (from_column < 0 || from_row < 0 || from_column >= grid.x || from_row >= grid.y) {
            continue;
        }

        const uint weight = uint(radius + 1 - abs(step));
        const uint4 colour = cells[uint2(from_column, from_row)];
        sum.x += colour.x * weight;
        sum.y += colour.y * weight;
        sum.z += colour.z * weight;
    }

    return uint4(sum.x / total, sum.y / total, sum.z / total, 0u);
}
