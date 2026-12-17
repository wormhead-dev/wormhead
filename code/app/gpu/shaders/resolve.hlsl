// SPDX-License-Identifier: GPL-3.0-or-later
// The GPU world picture in full colours: resolve_ps turns the index target
// into the palette's colours (the frame's after the fade), applies the drop
// shadow the layers and casters marked, lights the world with the ambient
// light and the frame's explosion and fire lights, and draws the frame's
// particles over it or adds their light. The result is the integer game image
// the present pass reads.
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
    int4 image;                // the game image's width and height, 0, 0
    int4 shadow;               // right, down, the colour kept in 256ths, 1 when the shadow is on
    uint4 palette[64];         // the 256 colours, red in the low byte, then green and blue
    uint4 light_rig;           // the ambient red, green and blue (128..256), the background's share (0..256)
    uint4 light_limits;        // the most a channel takes (256..1024), the lights (at most 32), whether it is on, 0
    int4 light_places[32];     // x, y (clamped to +-65536), radius (0..1024), strength (0..256)
    uint4 light_colours[32];   // red, green, blue, 0
    int4 particle_count;       // the particles (at most 256), their strength in 256ths (0..256), 0, 0
};

// The index target, the layer that last drew each pixel and whether a caster
// did: read as storage textures, as D3D12 cannot sample R8_UINT.
[[vk::binding(0, 2)]] Texture2D<uint> indices : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<uint> layers : register(t1, space2);
[[vk::binding(2, 2)]] Texture2D<uint> casts : register(t2, space2);
// The particles (particles.hh's Particle), four words each: the centre's x and
// y in 16ths (held to +-particle_centre_bound), the radius (1..8) in the low
// byte with the blend (0 MIX, 1 ADD) in the next and the strength (0..256)
// from bit 16, and the colour, red in the low byte, then green and blue.
[[vk::binding(3, 2)]] ByteAddressBuffer particle_words : register(t3, space2);

static const uint WHOLE = 256u;
static const uint LAYER_BACK = 0u;
static const uint LAYER_WATER_SHADOW = 4u;

bool in_world(uint layer)
{
    return layer <= LAYER_WATER_SHADOW;
}

// lighting.hh's light_reach().
uint light_reach(int4 place, int2 at)
{
    const int2 apart = at - place.xy;
    if (place.z == 0 || abs(apart.x) >= place.z || abs(apart.y) >= place.z) {
        return 0u;
    }

    const uint reach = uint(place.z * place.z);
    const uint distance = uint((apart.x * apart.x) + (apart.y * apart.y));
    if (distance >= reach) {
        return 0u;
    }

    const uint fall = ((reach - distance) * WHOLE) / reach;
    return (fall * fall) / WHOLE;
}

// lighting.hh's light_given().
uint3 light_given(int2 at)
{
    uint3 given = uint3(0u, 0u, 0u);
    for (uint index = 0u; index < light_limits.y; ++index) {
        const uint reach = light_reach(light_places[index], at) * uint(light_places[index].w);
        given += light_colours[index].xyz * reach;
    }
    return given / 65536u;
}

// lighting.hh's light_at() over `channels`, in the world.
uint3 lit(int2 at, uint layer, uint3 channels)
{
    uint3 added = light_given(at);
    if (layer == LAYER_BACK) {
        added = (added * light_rig.w) / WHOLE;
    }
    const uint3 taken = min(light_rig.xyz + added, light_limits.xxx);
    return min((channels * taken) / WHOLE, uint3(255u, 255u, 255u));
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

// effects.hh's particles over `channels`, in the world, in order.
uint3 scattered(int2 at, uint3 channels)
{
    for (int index = 0; index < particle_count.x; ++index) {
        const uint4 words = particle_words.Load4(16u * uint(index));
        const uint cover = particle_cover(int2(asint(words.x), asint(words.y)), int(words.z & 0xFFu) * 16, at);
        if (cover == 0u) {
            continue;
        }

        const int amount = (int(words.z >> 16) * int(cover) * particle_count.y) / 256;
        const int3 colour = int3(int(words.w & 0xFFu), int((words.w >> 8) & 0xFFu), int((words.w >> 16) & 0xFFu));
        const int3 under = int3(channels);
        if (((words.z >> 8) & 0xFFu) == 0u) {
            channels = uint3(under + (((colour - under) * amount) / 65536));
        } else {
            channels = uint3(min(under + ((colour * amount) / 65536), int3(255, 255, 255)));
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
        channels = scattered(at, channels);
    }

    return uint4(channels.x, channels.y, channels.z, 255u);
}
