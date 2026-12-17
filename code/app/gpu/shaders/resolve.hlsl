// SPDX-License-Identifier: GPL-3.0-or-later
// The GPU world picture in full colours: resolve_ps turns the index target
// into the palette's colours (the frame's after the fade), applies the drop
// shadow the layers and casters marked, lights the world with the ambient
// light and the frame's explosion and fire lights, and draws the frame's
// particles over it or adds their light. The result is the integer game image
// the bloom or present pass reads.
//
// lighting.hh's light_at() and particles.hh's particle_cover() are here in
// whole numbers, matching resolved() byte for byte.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures, then its storage buffers, in (t, space2) and its uniforms in (b,
// space3). The quad is ops.hlsl's quad_vs over the area.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer Resolve : register(b0, space3)
{
    int4 image;                // the game image's width and height, channel cap, 0
    int4 shadow;               // right, down, the colour kept in 256ths, 1 when the shadow is on
    uint4 palette[64];         // the 256 colours, red in the low byte, then green and blue
    uint4 light_rig;           // the ambient red, green and blue (128..256), the background's share (0..256)
    uint4 light_limits;        // the most a channel takes (256..1024), the lights, whether it is on, the records' byte offset
    int4 particle_count;       // the particles (at most 256), their strength in 256ths (0..256), the records' byte offset, 0
    uint4 fade;                // the screen flash and fade to black, both 16.16 (0..65536), 0, 0
};

// The index target, the layer that last drew each pixel and whether a caster
// did: read as storage textures, as D3D12 cannot sample R8_UINT.
[[vk::binding(0, 2)]] Texture2D<uint> indices : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<uint> layers : register(t1, space2);
[[vk::binding(2, 2)]] Texture2D<uint> casts : register(t2, space2);
// The particles as a grid of 16-by-16 pixel tiles: each tile's uint4 header
// holds its first entry and entry count in a flat word list, then the list of
// particle indices, then the 16-byte records (particles.hh's Particle): the
// centre's x and y in 16ths (held to +-PARTICLE_CENTRE_BOUND), the radius
// (1..8) in the low byte with the blend (0 MIX, 1 ADD) in the next and the
// strength (0..256) from bit 16, and the colour, red in the low byte, then
// green and blue.
[[vk::binding(3, 2)]] ByteAddressBuffer particle_words : register(t3, space2);
// The lights as a grid of 64-by-64 pixel tiles: each tile's uint4 header
// holds its first entry and entry count in a flat word list, then the list of
// light indices, then the light records (lighting.hh's Light), four words
// each: the centre's x and y (held to +-LIGHT_CENTRE_BOUND), the radius
// (0..1024) in the low 16 bits and the strength (0..256) in the high 16 bits,
// and the colour, red in the low byte, then green and blue.
[[vk::binding(4, 2)]] ByteAddressBuffer light_words : register(t4, space2);

static const uint WHOLE = 256u;
static const uint LAYER_BACK = 0u;
static const uint LAYER_OBJECT = 2u;
static const uint LAYER_WATER_SHADOW = 4u;
static const uint TILE = 16u;
static const uint LIGHT_TILE = 64u;

bool in_world(uint layer)
{
    return layer <= LAYER_WATER_SHADOW;
}

// lighting.hh's light_reach().
uint light_reach(uint4 place, int2 at)
{
    const int radius = int(place.z & 0xFFFFu);
    const int2 apart = at - int2(asint(place.x), asint(place.y));
    if (radius == 0 || abs(apart.x) >= radius || abs(apart.y) >= radius) {
        return 0u;
    }

    const uint reach = uint(radius * radius);
    const uint distance = uint((apart.x * apart.x) + (apart.y * apart.y));
    if (distance >= reach) {
        return 0u;
    }

    const uint fall = ((reach - distance) * WHOLE) / reach;
    return (fall * fall) / WHOLE;
}

// lighting.hh's light_given(). The sums can need more than 32 bits with many
// lights, so each channel keeps a low word with carries into a high word.
uint3 light_given(int2 at)
{
    if (light_limits.y == 0u) {
        return uint3(0u, 0u, 0u);
    }

    const uint tiles_x = (uint(image.x) + LIGHT_TILE - 1u) / LIGHT_TILE;
    const uint tiles_y = (uint(image.y) + LIGHT_TILE - 1u) / LIGHT_TILE;
    const uint tile = ((uint(at.y) / LIGHT_TILE) * tiles_x) + (uint(at.x) / LIGHT_TILE);
    const uint4 tile_range = light_words.Load4(16u * tile);
    const uint entries_offset_words = tiles_x * tiles_y * 4u;
    uint3 low = uint3(0u, 0u, 0u);
    uint3 high = uint3(0u, 0u, 0u);
    for (uint slot = 0u; slot < tile_range.y; ++slot) {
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

// lighting.hh's light_at() over `channels`, in the world.
uint3 lit(int2 at, uint layer, uint3 channels)
{
    uint3 added = light_given(at);
    if (layer == LAYER_BACK) {
        added = (added * light_rig.w) / WHOLE;
    }
    const uint3 taken = min(light_rig.xyz + added, light_limits.xxx);
    return min((channels * taken) / WHOLE, uint(image.z));
}

// particles.hh's particle_cover(): `reach` the radius in 16ths.
uint particle_cover(int2 centre, int reach, int2 at)
{
    const int2 apart = (at * 16) + 8 - centre;
    if (any(apart <= -reach) || any(apart >= reach)) {
        return 0u;
    }

    const int inside = (reach * reach) - (apart.x * apart.x) - (apart.y * apart.y);
    return uint(clamp((inside * 16) / reach, 0, 256));
}

// A particle's colour after the palette's fade (palette.cc's fade_toward():
// white by the screen flash, then black by the fade to black).
int3 faded_colour(int3 colour)
{
    colour += ((int3(255, 255, 255) - colour) * int(fade.x)) >> 16;
    colour += ((int3(0, 0, 0) - colour) * int(fade.y)) >> 16;
    return colour;
}

// effects.hh's particles over `channels`, in the world, in order: only the
// particles whose tiles cover `at`, and never a blending particle over the
// object layer (so a drop or dust never hides a worm).
uint3 scattered(int2 at, uint layer, uint3 channels)
{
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
            // A 16-bit channel times a 16.16 amount fits unsigned but not
            // signed 32 bits. Apply the direction after dividing.
            const int3 up = int3((uint3(max(difference, 0)) * uint(amount)) / 65536u);
            const int3 down = int3((uint3(max(-difference, 0)) * uint(amount)) / 65536u);
            channels = uint3(under + up - down);
        } else {
            channels = uint3(min(under + ((colour * amount) / 65536), image.z));
        }
    }

    return channels;
}

uint4 resolve_ps(Placed placed) : SV_Target0
{
    const int2 at = int2(int(placed.position.x), int(placed.position.y));
    const uint index = indices[uint2(at)];
    const uint colour = palette[index / 4][index % 4];
    uint3 channels = uint3(colour & 0xFFu, (colour >> 8) & 0xFFu, (colour >> 16) & 0xFFu);
    const uint layer = layers[uint2(at)];
    const int2 caster = at - shadow.xy;
    if (shadow.w != 0 && (layer == LAYER_BACK || layer == LAYER_WATER_SHADOW) && all(caster >= 0) &&
        caster.x < image.x && caster.y < image.y && casts[uint2(caster)] != 0u) {
        channels = (channels * uint(shadow.z)) / WHOLE;
    }

    if (light_limits.z != 0u && in_world(layer)) {
        channels = lit(at, layer, channels);
    }

    if (particle_count.x != 0 && in_world(layer)) {
        channels = scattered(at, layer, channels);
    }

    return uint4(channels.x, channels.y, channels.z, 255u);
}
