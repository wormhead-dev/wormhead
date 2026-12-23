// SPDX-License-Identifier: GPL-3.0-or-later
// The bloom's bright part on its coarse grid: each output cell sums what of
// the world pixels it covers is brighter than the threshold and divides the
// sum over the cell's area, matching wh::renderer::gpu::bloom_source() in
// whole numbers. When the radiometric cascades write 16-bit channels, their
// luma is held to the display's white before the glow is worked out.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the grid's cells.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer BloomSource : register(b0, space3)
{
    int4 image;    // the game image's width and height, 0, 0
    int4 grid;     // the grid's columns and rows, the cell's side, 0
    uint4 setting; // the threshold, 1 when radiometric output is normalized, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<uint4> picture : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<uint> layers : register(t1, space2);

static const uint WHOLE = 256u;
static const uint BRIGHTEST = 255u;
static const uint RED_WEIGHT = 77u;
static const uint GREEN_WEIGHT = 150u;
static const uint BLUE_WEIGHT = 29u;
static const uint LAYER_WATER_SHADOW = 4u;
static const uint MOST_THRESHOLD = 254u;
static const int MOST_CELL = 16;

bool in_world(uint layer)
{
    return layer <= LAYER_WATER_SHADOW;
}

uint4 bloom_source_ps(Placed placed) : SV_Target0
{
    const int column = int(placed.position.x);
    const int row = int(placed.position.y);
    const int cell = clamp(grid.z, 1, MOST_CELL);
    const uint threshold = min(setting.x, MOST_THRESHOLD);
    const uint span = BRIGHTEST - threshold;
    const int first_x = column * cell;
    const int first_y = row * cell;
    const uint area = uint(cell * cell);
    uint3 whole = uint3(0u, 0u, 0u);
    uint3 remainder = uint3(0u, 0u, 0u);

    for (int y = first_y; y < first_y + cell && y < image.y; ++y) {
        for (int x = first_x; x < first_x + cell && x < image.x; ++x) {
            if (!in_world(layers[uint2(x, y)])) {
                continue;
            }

            const uint4 colour = picture[uint2(x, y)];
            uint luma = ((colour.x * RED_WEIGHT) + (colour.y * GREEN_WEIGHT) + (colour.z * BLUE_WEIGHT)) / WHOLE;
            if (setting.y != 0u) {
                // The cascades write radiometric 16-bit channels; normalize
                // their luma to display white so glow stays bounded without
                // clipping the bright pixels themselves.
                luma = min(luma, BRIGHTEST);
            }
            if (luma <= threshold) {
                continue;
            }

            const uint bright = luma - threshold;
            const uint3 part = (colour.rgb * bright) / span;
            // Keep the cell sum divided by its area, including the
            // remainder, so overbright pixels cannot overflow the sum.
            whole += part / area;
            remainder += part % area;
        }
    }

    return uint4(whole + (remainder / area), 0u);
}
