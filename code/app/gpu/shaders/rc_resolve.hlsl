// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' resolve pass: each world pixel samples the lit
// radiance between its four nearest cascade-0 probes, scales it into the
// ambient/back_share rules resolve.hlsl uses, applies the palette's colour
// and draws the particles after it as resolve.hlsl's scattered() does.
// Readable marks keep their colours without radiance or particles, but take
// the same sky enclosure dim as the world around them. Exposed backdrop takes
// a stronger share of local light than enclosed backdrop, while its ambient
// keeps the weaker sky enclosure dim. Pixels in front and the HUD keep the
// base picture as it is. The result is the integer game image the bloom or
// present pass reads.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures, then its storage buffers, in (t, space2) and its uniforms in (b,
// space3). The quad is ops.hlsl's quad_vs over the game image.

struct Placed {
    float4 position : SV_Position;
};

cbuffer RcResolve : register(b0, space3) {
    int4 image;          // the game image's width and height, the channel cap, 0
    int4 probes;         // probe spacing, probes across, probes down, 0
    uint4 light_rig;     // the ambient red, green and blue (128..256), the background's base share (0..256)
    uint4 light_limits;  // the most a channel takes (256..1024), whether radiance is present, 0, 0
    int4 particle_count; // the particles (at most 256), their strength (0..256), the records' byte offset, 0
    uint4 fade;          // the screen flash and fade to black, both 16.16 (0..65536), 0, 0
    int4 sky_grid;       // sky grid cells across, cells down, cell side, 0
    int4 sky_anchor;     // map coordinate at picture (0, 0): left, top, first map cell column, row
    int4 sky_map;        // the sky terrain map's width, height, 0, 0
};

// The game image before the lights (the palette's colours after the drop
// shadow), the layer each pixel was drawn by, the averaged cascade-0 probes,
// the sky's open-ray count grid, and the particles as a grid of 16-by-16 pixel
// tiles.
[[vk::binding(0, 2)]] Texture2D<uint4> picture : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<uint> layers : register(t1, space2);
[[vk::binding(2, 2)]] Texture2D<float4> lit_probes : register(t2, space2);
[[vk::binding(3, 2)]] Texture2D<uint> sky : register(t3, space2);
[[vk::binding(4, 2)]] ByteAddressBuffer particle_words : register(t4, space2);

static const uint WHOLE = 256u;
static const uint LAYER_BACK = 0u;
static const uint LAYER_LAND = 1u;
static const uint LAYER_OBJECT = 2u;
static const uint LAYER_WATER_SHADOW = 4u;
static const uint LAYER_READABLE = 5u;
static const uint TILE = 16u;
static const uint LEAST_AMBIENT = 128u;
// Enclosed terrain and objects dim most of the way to the ambient floor, so
// caves, overhangs and pits read clearly darker; the background behind them
// dims slightly more weakly, eased in from fully open sky so isolated ridges
// leave no outline.
static const uint SKY_SHADE = 96u;
static const uint BACK_SKY_SHADE = 88u;
// Fully exposed backdrop takes more of the local radiance than the enclosed
// backdrop's share: an explosion across a crater lights the background seen
// through the destroyed land, while roofed backdrop stays controlled.
static const uint EXPOSED_BACK_SHARE = 320u;
// The emission field is scaled down by 64 so half-precision cascades hold
// many lights. A gain of 8 makes the cascades' light clearly visible above
// the ambient, and the lighting rig's raised ceiling lets it stay readable.
static const float TRANSPORT_SCALE = 8.0;
static const float MOST_ADDED = 65535.0;

bool in_world(uint layer) { return layer <= LAYER_WATER_SHADOW; }

// Bilinear interpolation of the cascade-0 probe radiance at a pixel.
float4 probe_radiance(int2 at, int4 probe_grid) {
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
    return (c00 * ((1.0 - tx) * (1.0 - ty))) + (c10 * (tx * (1.0 - ty))) + (c01 * ((1.0 - tx) * ty)) +
           (c11 * (tx * ty));
}

// particles.hh's particle_cover(): `reach` the radius in 16ths.
uint particle_cover(int2 centre, int reach, int2 at) {
    const int2 apart = (at * 16) + 8 - centre;
    if (any(apart <= -reach) || any(apart >= reach)) {
        return 0u;
    }

    const int inside = (reach * reach) - (apart.x * apart.x) - (apart.y * apart.y);
    return uint(clamp((inside * 16) / reach, 0, 256));
}

// A particle's colour after the palette's fade (palette.cc's fade_toward()).
int3 faded_colour(int3 colour) {
    colour += ((int3(255, 255, 255) - colour) * int(fade.x)) >> 16;
    colour += ((int3(0, 0, 0) - colour) * int(fade.y)) >> 16;
    return colour;
}

// effects.hh's particles over `channels`, in the world, in order.
uint3 scattered(int2 at, uint layer, uint3 channels) {
    const uint tiles_x = (uint(image.x) + TILE - 1u) / TILE;
    const uint tiles_y = (uint(image.y) + TILE - 1u) / TILE;
    const uint tile = ((uint(at.y) / TILE) * tiles_x) + (uint(at.x) / TILE);
    const uint4 tile_range = particle_words.Load4(16u * tile);
    const uint entries_offset_words = tiles_x * tiles_y * 4u;
    for (uint slot = 0u; slot < tile_range.y; ++slot) {
        const uint index = particle_words.Load((entries_offset_words + tile_range.x + slot) * 4u);
        const uint4 words = particle_words.Load4(uint(particle_count.z) + (index * 16u));
        const uint blend = (words.z >> 8) & 0xFFu;
        if (layer == LAYER_OBJECT && blend == 0u) {
            continue;
        }

        const uint cover = particle_cover(int2(asint(words.x), asint(words.y)), int(words.z & 0xFFu) * 16, at);
        if (cover == 0u) {
            continue;
        }

        const int amount = (int(words.z >> 16) * int(cover) * particle_count.y) / 256;
        const int3 colour =
            faded_colour(int3(int(words.w & 0xFFu), int((words.w >> 8) & 0xFFu), int((words.w >> 16) & 0xFFu)));
        const int3 under = int3(channels);
        if (blend == 0u) {
            const int3 difference = colour - under;
            const int3 up = int3((uint3(max(difference, 0)) * uint(amount)) / 65536u);
            const int3 down = int3((uint3(max(-difference, 0)) * uint(amount)) / 65536u);
            channels = uint3(under + up - down);
        } else {
            channels = uint3(min(under + ((colour * amount) / 65536), image.z));
        }
    }

    return channels;
}

int floor_div(int value, int divisor) { return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor); }

// One sky grid cell's open share in 256ths, from the R8 open-ray count,
// clamped to the map's own cells and then to the grid's cells, so the map's
// edges repeat the edge cell.
uint sky_cell(int column, int row, int4 grid, int4 anchor, int2 map_cells) {
    const int columns = max(grid.x, 1);
    const int rows = max(grid.y, 1);
    const int map_column = clamp(column, 0, map_cells.x);
    const int map_row = clamp(row, 0, map_cells.y);
    const int x = clamp(map_column - anchor.z, 0, columns - 1);
    const int y = clamp(map_row - anchor.w, 0, rows - 1);
    return sky[uint2(x, y)] * 16u;
}

int axis_last_cell(int map_size, int cell) {
    return map_size > 0 ? (map_size - 1) / cell : 0;
}

// The map cell whose full-width centre is at or before `map_pixel`,
// clamped to the map's own cells.
int axis_cell(int map_pixel, int map_size, int cell) {
    const int nominal = floor_div((map_pixel * 2) - (cell - 1), 2 * cell);
    return clamp(nominal, 0, axis_last_cell(map_size, cell));
}

// A map cell's centre in half pixels, clipped to the map's covered pixels
// at its partial edge cells, as rc_sky places its ray origins.
int axis_center2(int map_cell, int map_size, int cell) {
    const int start = map_cell * cell;
    const int end = min(start + cell, map_size);
    const int covered = max(end - start, 1);
    return (start * 2) + covered - 1;
}

// How far, in 256ths, `map_pixel` lies from the lower cell's centre to the
// next cell's centre, clamped at the map's edge cells.
uint axis_weight(int map_pixel, int map_cell, int map_size, int cell) {
    const int last = axis_last_cell(map_size, cell);
    const int next = min(map_cell + 1, last);
    if (next == map_cell) {
        return 0u;
    }

    const int p2 = map_pixel * 2;
    const int low = axis_center2(map_cell, map_size, cell);
    const int high = axis_center2(next, map_size, cell);
    if (high <= low || p2 <= low) {
        return 0u;
    }

    if (p2 >= high) {
        return 256u;
    }

    return uint((((p2 - low) * 256) + ((high - low) / 2)) / (high - low));
}

int round_divide(int numerator, int denominator) {
    return numerator >= 0 ? ((numerator + (denominator / 2)) / denominator)
                          : -(((-numerator) + (denominator / 2)) / denominator);
}

// Catmull-Rom weights, in 256ths, for samples at -1, 0, 1 and 2 around `t`
// (0..256 between the middle two). The four weights sum to 256 exactly.
int4 sky_weights(uint t) {
    const int u = int(t);
    const int u2 = u * u;
    const int u3 = u2 * u;
    int4 weights;
    weights.x = round_divide((-u3 + (512 * u2) - (65536 * u)), 131072);
    weights.y = round_divide(((3 * u3) - (1280 * u2) + 33554432), 131072);
    weights.z = round_divide(((-3 * u3) + (1024 * u2) + (65536 * u)), 131072);
    weights.w = 256 - weights.x - weights.y - weights.z;
    return weights;
}

// The smooth open-sky share at `at`, in 0..256: the map-anchored grid cells'
// open shares reconstructed with a local Catmull-Rom cubic over the four
// nearest cells on each side, clamped at the map and grid edges. The cubic
// keeps the falloff smooth across cell boundaries without a wide box blur.
uint sky_open_at(int2 at, int4 grid, int4 anchor, int4 map) {
    const int cell = max(grid.z, 1);
    const int map_width = max(map.x, 1);
    const int map_height = max(map.y, 1);
    const int2 map_cells = int2(axis_last_cell(map_width, cell), axis_last_cell(map_height, cell));
    const int map_x = at.x + anchor.x;
    const int map_y = at.y + anchor.y;
    const int x0 = axis_cell(map_x, map_width, cell);
    const int y0 = axis_cell(map_y, map_height, cell);
    const int4 wx = sky_weights(axis_weight(map_x, x0, map_width, cell));
    const int4 wy = sky_weights(axis_weight(map_y, y0, map_height, cell));
    int total = 0;
    for (int j = 0; j < 4; ++j) {
        const int column = x0 - 1;
        const int row = y0 + j - 1;
        const int wyj = j == 0 ? wy.x : (j == 1 ? wy.y : (j == 2 ? wy.z : wy.w));
        int across = 0;
        for (int i = 0; i < 4; ++i) {
            const int wxi = i == 0 ? wx.x : (i == 1 ? wx.y : (i == 2 ? wx.z : wx.w));
            across += wxi * int(sky_cell(column + i, row, grid, anchor, map_cells));
        }

        total += wyj * across;
    }

    return uint(clamp(round_divide(total, 65536), 0, 256));
}

uint4 rc_resolve_ps(Placed placed) : SV_Target0 {
    const int2 at = int2(int(placed.position.x), int(placed.position.y));
    const uint4 base = picture[uint2(at)];
    const uint layer = layers[uint2(at)];
    uint3 channels = min(uint3(base.x, base.y, base.z), uint3(255u, 255u, 255u));
    if (!in_world(layer)) {
        if (layer != LAYER_READABLE) {
            return uint4(channels, 255u);
        }

        // In-world names and labels receive no light, radiance or particles
        // so they stay readable, but the sky's enclosure dims them with the
        // world around them.
        const uint open = min(sky_open_at(at, sky_grid, sky_anchor, sky_map), 256u);
        const uint enclosure = 256u - open;
        const uint keep = WHOLE - ((SKY_SHADE * enclosure) / 256u);
        channels = (channels * keep) / WHOLE;
        return uint4(channels, 255u);
    }

    const float4 radiance = light_limits.y != 0u ? probe_radiance(at, probes) : float4(0.0, 0.0, 0.0, 1.0);
    const float3 added_float = max(radiance.rgb, float3(0.0, 0.0, 0.0)) * TRANSPORT_SCALE;
    uint3 added = uint3(min(added_float, float3(MOST_ADDED, MOST_ADDED, MOST_ADDED)) + float3(0.5, 0.5, 0.5));
    const bool sky_layer = layer == LAYER_BACK || layer == LAYER_LAND || layer == LAYER_OBJECT;
    const uint open = sky_layer ? min(sky_open_at(at, sky_grid, sky_anchor, sky_map), 256u) : 0u;
    if (layer == LAYER_BACK) {
        // An exposed backdrop takes up to 320/256 of the world's local
        // radiance as its sky opens, while enclosed backdrop keeps the rig's
        // weaker background share so caves stay controlled.
        const uint base = min(light_rig.w, WHOLE);
        const uint share = base + (((EXPOSED_BACK_SHARE - base) * open) / WHOLE);
        added = (added * share) / WHOLE;
    }

    uint3 ambient = light_rig.xyz;
    if (sky_layer) {
        const uint enclosure = 256u - open;
        uint keep = WHOLE;
        if (layer == LAYER_BACK) {
            // Fully open background keeps its ambient; enclosure eases the
            // weaker dim in cubically, leaving no outline around isolated
            // ridges while enclosed caves darken.
            const uint eased = ((enclosure * enclosure * enclosure) + 32768u) / 65536u;
            keep = WHOLE - ((BACK_SKY_SHADE * eased) / 256u);
        } else {
            keep = WHOLE - ((SKY_SHADE * enclosure) / 256u);
        }

        ambient = max((ambient * keep) / WHOLE, uint3(LEAST_AMBIENT, LEAST_AMBIENT, LEAST_AMBIENT));
    }

    const uint3 taken = min(ambient + added, light_limits.xxx);
    channels = min((channels * taken) / WHOLE, uint(image.z));
    if (particle_count.x != 0) {
        channels = scattered(at, layer, channels);
    }

    return uint4(channels.x, channels.y, channels.z, 255u);
}
