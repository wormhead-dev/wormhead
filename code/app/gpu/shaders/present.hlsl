// SPDX-License-Identifier: GPL-3.0-or-later
// The index target shown in colour (wh-app-gpu's Presenter): each pixel
// of a placed rectangle of the screen takes the palette's colour of the
// index under it, nearest. With the drop shadow on, a pixel of the
// background whose caster lies `right` and `down` pixels before it keeps
// part of its colour (layers.hh). The quad is ops.hlsl's quad_vs over the
// rectangle. Bindings as ops.hlsl's.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer Present : register(b0, space3)
{
    int4 shown;         // the rectangle's left, top, width and height on the screen
    int4 image;         // the index target's width and height, 0, 0
    int4 shadow;        // right, down, the colour kept in 256ths, 1 when the shadow is on
    uint4 palette[64];  // the 256 colours, red in the low byte, then green and blue
};

// The index target, read as a storage texture: D3D12 cannot sample R8_UINT.
[[vk::binding(0, 2)]] Texture2D<uint> indices : register(t0, space2);
// Beside each index, the layer that drew it, and whether a caster did.
[[vk::binding(1, 2)]] Texture2D<uint> layers : register(t1, space2);
[[vk::binding(2, 2)]] Texture2D<uint> casts : register(t2, space2);

static const float CHANNEL = 255.0;
static const uint LAYER_BACK = 0u;
static const uint LAYER_WATER_SHADOW = 4u;
static const uint WHOLE = 256u;

float4 present_ps(Placed placed) : SV_Target0
{
    const int x = int(placed.position.x) - shown.x;
    const int y = int(placed.position.y) - shown.y;
    const int2 at = int2((x * image.x) / shown.z, (y * image.y) / shown.w);
    const uint index = indices[uint2(at)];
    const uint colour = palette[index / 4][index % 4];
    uint3 channels = uint3(colour & 0xFFu, (colour >> 8) & 0xFFu, (colour >> 16) & 0xFFu);
    const int2 caster = at - shadow.xy;
    const uint layer = layers[uint2(at)];
    if (shadow.w != 0 && (layer == LAYER_BACK || layer == LAYER_WATER_SHADOW) && all(caster >= 0) &&
        caster.x < image.x && caster.y < image.y && casts[uint2(caster)] != 0u) {
        channels = (channels * uint(shadow.z)) / WHOLE;
    }

    return float4(float3(channels), CHANNEL) / CHANNEL;
}
