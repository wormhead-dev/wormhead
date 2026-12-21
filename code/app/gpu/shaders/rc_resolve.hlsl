// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' resolve pass: each world pixel samples the lit
// radiance between its four nearest cascade-0 probes, scales it into the
// ambient/back_share rules resolve.hlsl uses, applies the palette's colour
// and draws the particles after it as resolve.hlsl's scattered() does. Pixels
// off the world keep the base picture as it is. The result is the integer
// game image the bloom or present pass reads.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures, then its storage buffers, in (t, space2) and its uniforms in (b,
// space3). The quad is ops.hlsl's quad_vs over the game image.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer RcResolve : register(b0, space3)
{
    int4 image;          // the game image's width and height, the channel cap, 0
    int4 probes;         // probe spacing, probes across, probes down, 0
    uint4 light_rig;     // the ambient red, green and blue (128..256), the background's share (0..256)
    uint4 light_limits;  // the most a channel takes (256..1024), 0, 0, 0
    int4 particle_count; // the particles (at most 256), their strength (0..256), the records' byte offset, 0
    uint4 fade;          // the screen flash and fade to black, both 16.16 (0..65536), 0, 0
    int4 sky_grid;       // sky grid cells across, cells down, cell side, 0
};

// The game image before the lights (the palette's colours after the drop
// shadow), the layer each pixel was drawn by, the averaged cascade-0 probes,
// the sky's open-ray grid, and the particles as a grid of 16-by-16 pixel
// tiles.
[[vk::binding(0, 2)]] Texture2D<uint4> picture : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<uint> layers : register(t1, space2);
[[vk::binding(2, 2)]] Texture2D<float4> lit_probes : register(t2, space2);
[[vk::binding(3, 2)]] Texture2D<uint4> sky : register(t3, space2);
[[vk::binding(4, 2)]] ByteAddressBuffer particle_words : register(t4, space2);

static const uint WHOLE = 256u;
static const uint LAYER_BACK = 0u;
static const uint LAYER_LAND = 1u;
static const uint LAYER_OBJECT = 2u;
static const uint LAYER_WATER_SHADOW = 4u;
static const uint TILE = 16u;
static const uint LEAST_AMBIENT = 128u;
static const uint SUN_DIM = 48u;
// The emission field is scaled down by 64 so half-precision cascades hold
// many lights. A gain of 8 makes the cascades' light clearly visible above
// the ambient, and the lighting rig's raised ceiling lets it stay readable.
static const float TRANSPORT_SCALE = 8.0;
static const float MOST_ADDED = 65535.0;

bool in_world(uint layer)
{
    return layer <= LAYER_WATER_SHADOW;
}

// Bilinear interpolation of the cascade-0 probe radiance at a pixel.
float4 probe_radiance(int2 at, int4 probe_grid)
{
    const int spacing = max(probe_grid.x, 1);
    const int across = max(probe_grid.y, 1);
    const int down = max(probe_grid.z, 1);
    const float coordinate_x = (float(at.x) - ((float(spacing) - 1.0) * 0.5)) / float(spacing);
    const float coordinate_y = (float(at.y) - ((float(spacing) - 1.0) * 0.5)) / float(spacing);
    const int x0 = int(floor(coordinate_x));
    const int y0 = int(floor(coordinate_y));
    const float tx = coordinate_x - float(x0);
    const float ty = coordinate_y - float(y0);
    const int cx0 = clamp(x0, 0, across - 1);
    const int cx1 = clamp(x0 + 1, 0, across - 1);
    const int cy0 = clamp(y0, 0, down - 1);
    const int cy1 = clamp(y0 + 1, 0, down - 1);
    const float4 c00 = lit_probes[uint2(cx0, cy0)];
    const float4 c10 = lit_probes[uint2(cx1, cy0)];
    const float4 c01 = lit_probes[uint2(cx0, cy1)];
    const float4 c11 = lit_probes[uint2(cx1, cy1)];
    return (c00 * ((1.0 - tx) * (1.0 - ty))) + (c10 * (tx * (1.0 - ty))) +
           (c01 * ((1.0 - tx) * ty)) + (c11 * (tx * ty));
}

// particles.hh's particle_cover(): `reach` the radius in 16ths.
uint particle_cover(int2 centre, int reach, int2 at)
{
    const int2 apart = (at * 16) + 8 - centre;
    if (any(apart <= -reach) || any(apart >= reach))
    {
        return 0u;
    }

    const int inside = (reach * reach) - (apart.x * apart.x) - (apart.y * apart.y);
    return uint(clamp((inside * 16) / reach, 0, 256));
}

// A particle's colour after the palette's fade (palette.cc's fade_toward()).
int3 faded_colour(int3 colour)
{
    colour += ((int3(255, 255, 255) - colour) * int(fade.x)) >> 16;
    colour += ((int3(0, 0, 0) - colour) * int(fade.y)) >> 16;
    return colour;
}

// effects.hh's particles over `channels`, in the world, in order.
uint3 scattered(int2 at, uint layer, uint3 channels)
{
    const uint tiles_x = (uint(image.x) + TILE - 1u) / TILE;
    const uint tiles_y = (uint(image.y) + TILE - 1u) / TILE;
    const uint tile = ((uint(at.y) / TILE) * tiles_x) + (uint(at.x) / TILE);
    const uint4 tile_range = particle_words.Load4(16u * tile);
    const uint entries_offset_words = tiles_x * tiles_y * 4u;
    for (uint slot = 0u; slot < tile_range.y; ++slot)
    {
        const uint index = particle_words.Load((entries_offset_words + tile_range.x + slot) * 4u);
        const uint4 words = particle_words.Load4(uint(particle_count.z) + (index * 16u));
        const uint blend = (words.z >> 8) & 0xFFu;
        if (layer == LAYER_OBJECT && blend == 0u)
        {
            continue;
        }

        const uint cover = particle_cover(int2(asint(words.x), asint(words.y)), int(words.z & 0xFFu) * 16, at);
        if (cover == 0u)
        {
            continue;
        }

        const int amount = (int(words.z >> 16) * int(cover) * particle_count.y) / 256;
        const int3 colour =
            faded_colour(int3(int(words.w & 0xFFu), int((words.w >> 8) & 0xFFu), int((words.w >> 16) & 0xFFu)));
        const int3 under = int3(channels);
        if (blend == 0u)
        {
            const int3 difference = colour - under;
            const int3 up = int3((uint3(max(difference, 0)) * uint(amount)) / 65536u);
            const int3 down = int3((uint3(max(-difference, 0)) * uint(amount)) / 65536u);
            channels = uint3(under + up - down);
        }
        else
        {
            channels = uint3(min(under + ((colour * amount) / 65536), image.z));
        }
    }

    return channels;
}

// The blurred share of open sky around `at`: 25 cells of the grid, each
// holding 0..5 rays seen, so the sum is 0..125.
uint sky_open_sum(int2 at, int4 grid)
{
    const int cell = max(grid.z, 1);
    const int column = clamp(at.x / cell, 0, max(grid.x - 1, 0));
    const int row = clamp(at.y / cell, 0, max(grid.y - 1, 0));
    uint total = 0u;
    for (int down = -2; down <= 2; ++down)
    {
        for (int across = -2; across <= 2; ++across)
        {
            const int2 sample = int2(clamp(column + across, 0, max(grid.x - 1, 0)),
                                     clamp(row + down, 0, max(grid.y - 1, 0)));
            total += sky[uint2(sample)].x;
        }
    }

    return total;
}

uint4 rc_resolve_ps(Placed placed) : SV_Target0
{
    const int2 at = int2(int(placed.position.x), int(placed.position.y));
    const uint4 base = picture[uint2(at)];
    const uint layer = layers[uint2(at)];
    uint3 channels = min(uint3(base.x, base.y, base.z), uint3(255u, 255u, 255u));
    if (!in_world(layer))
    {
        return uint4(channels, 255u);
    }

    const float4 radiance = probe_radiance(at, probes);
    const float3 added_float = max(radiance.rgb, float3(0.0, 0.0, 0.0)) * TRANSPORT_SCALE;
    uint3 added = uint3(min(added_float, float3(MOST_ADDED, MOST_ADDED, MOST_ADDED)) + float3(0.5, 0.5, 0.5));
    if (layer == LAYER_BACK)
    {
        added = (added * light_rig.w) / WHOLE;
    }

    uint3 ambient = light_rig.xyz;
    if (layer == LAYER_LAND || layer == LAYER_OBJECT)
    {
        const uint open = sky_open_sum(at, sky_grid);
        const uint dim = (((125u - open) * SUN_DIM) + 62u) / 125u;
        ambient = uint3(max(int(ambient.x) - int(dim), int(LEAST_AMBIENT)),
                        max(int(ambient.y) - int(dim), int(LEAST_AMBIENT)),
                        max(int(ambient.z) - int(dim), int(LEAST_AMBIENT)));
    }

    const uint3 taken = min(ambient + added, light_limits.xxx);
    channels = min((channels * taken) / WHOLE, uint(image.z));
    if (particle_count.x != 0)
    {
        channels = scattered(at, layer, channels);
    }

    return uint4(channels.x, channels.y, channels.z, 255u);
}
