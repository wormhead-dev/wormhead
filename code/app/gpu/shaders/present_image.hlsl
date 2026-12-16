// SPDX-License-Identifier: GPL-3.0-or-later
// The full-colour game image placed and scaled on a screen or the zoom canvas,
// nearest, with the quad ops.hlsl's quad_vs draws over the area.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3).

struct Placed
{
    float4 position : SV_Position;
};

cbuffer PresentImage : register(b0, space3)
{
    int4 shown;  // the placed rectangle's left, top, width and height on the screen
    int4 image;  // the game image's width and height, 0, 0
};

// The full-colour game image, read as a storage texture.
[[vk::binding(0, 2)]] Texture2D<uint4> picture : register(t0, space2);

static const float CHANNEL = 255.0;

float4 present_image_ps(Placed placed) : SV_Target0
{
    const int x = int(placed.position.x) - shown.x;
    const int y = int(placed.position.y) - shown.y;
    const int2 at = int2((x * image.x) / shown.z, (y * image.y) / shown.w);
    const uint4 colour = picture[uint2(at)];
    const float3 channels = float3(min(colour.x, 255u), min(colour.y, 255u), min(colour.z, 255u)) / CHANNEL;
    return float4(channels, 1.0);
}
