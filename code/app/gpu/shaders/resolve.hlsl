// The GPU world picture in full colours. resolve_ps turns the index target
// into the palette's colours (the frame's after the fade) and applies the
// drop shadow the layers and casters marked; the result is the integer game
// image the effects work on. present_image_ps places and scales that game
// image on a screen or the zoom canvas, nearest.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the area.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer Resolve : register(b0, space3)
{
    int4 image;         // the game image's width and height, 0, 0
    int4 shadow;        // right, down, the colour kept in 256ths, 1 when the shadow is on
    uint4 palette[64];  // the 256 colours, red in the low byte, then green and blue
};

// The index target, the layer that last drew each pixel and whether a caster
// did: read as storage textures, as D3D12 cannot sample R8_UINT.
[[vk::binding(0, 2)]] Texture2D<uint> indices : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<uint> layers : register(t1, space2);
[[vk::binding(2, 2)]] Texture2D<uint> casts : register(t2, space2);

static const uint WHOLE = 256u;
static const uint LAYER_BACK = 0u;
static const uint LAYER_WATER_SHADOW = 4u;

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

    return uint4(channels.x, channels.y, channels.z, 255u);
}

cbuffer PresentImage : register(b0, space3)
{
    int4 shown;  // the placed rectangle's left, top, width and height on the screen
    int4 frames; // the game image's width and height, 0, 0
};

// The full-colour game image, read as a storage texture.
[[vk::binding(0, 2)]] Texture2D<uint4> picture : register(t0, space2);

static const float CHANNEL = 255.0;

float4 present_image_ps(Placed placed) : SV_Target0
{
    const int x = int(placed.position.x) - shown.x;
    const int y = int(placed.position.y) - shown.y;
    const int2 at = int2((x * frames.x) / shown.z, (y * frames.y) / shown.w);
    const uint4 colour = picture[uint2(at)];
    const float3 channels = float3(min(colour.x, 255u), min(colour.y, 255u), min(colour.z, 255u)) / CHANNEL;
    return float4(channels, 1.0);
}
