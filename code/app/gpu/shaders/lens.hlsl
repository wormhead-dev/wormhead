// SPDX-License-Identifier: GPL-3.0-or-later
// A colour picture shown over the screen through a lens (wh-app-gpu's Lens).
// Each pixel of the screen reads the picture nearer the screen's middle than
// it lies itself, so the picture shows larger, and its middle larger again
// than its rim. The picture is blurred, its red and blue read a little
// smaller and larger than its green, and it is put over what the screen
// holds: nothing of it inside the opening at the middle, more and more of it
// across the opening's rim, and outside that as much as shows of it at all.
// The quad is ops.hlsl's quad_vs over the whole screen.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's sampled
// texture in (t, space2) with its sampler in (s, space2), and its uniforms in
// (b, space3). For SPIR-V the spaces are the descriptor sets.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer Lens : register(b0, space3)
{
    float4 sizes;   // the screen's width and height, then the picture's
    float4 middle;  // the screen's middle, x and y, how far its corners lie from it, 0
    float4 shape;   // zoom, bulge, the blur's radius in the picture's pixels, the colours' split
    float4 hole;    // the opening's edge, its rim's width, how much of the picture shows, 0
};

// The picture with its smaller copies, read between pixels and between copies.
Texture2D<float4> picture : register(t0, space2);
SamplerState between : register(s0, space2);

// The blur reads the picture at sixteen places on a spiral over a disc: place
// n lies the square root of (n + 0.5) / 16 from the disc's middle, a golden
// angle (2.4 radians) round from the place before it. Beside each, what it
// counts for: a gaussian's height that far out on a disc two of its radii
// wide, the sixteen adding up to 1.
static const int PLACES = 16;
static const float3 SPIRAL[16] = {
    float3(0.17678, 0.00000, 0.13589),
    float3(-0.22577, 0.20683, 0.11993),
    float3(0.03456, -0.39377, 0.10583),
    float3(0.28457, 0.37117, 0.09340),
    float3(-0.52222, -0.09237, 0.08242),
    float3(0.49470, -0.31468, 0.07274),
    float3(-0.16547, 0.61553, 0.06419),
    float3(-0.31556, -0.60759, 0.05665),
    float3(0.68464, 0.25003, 0.04999),
    float3(-0.71226, 0.29401, 0.04412),
    float3(0.34335, -0.73373, 0.03893),
    float3(0.25373, 0.80893, 0.03436),
    float3(-0.76475, -0.44319, 0.03032),
    float3(0.89713, -0.19723, 0.02676),
    float3(-0.54751, 0.77877, 0.02361),
    float3(-0.12649, -0.97609, 0.02086)
};
static const float DISC_RADII = 2.0;
// The rim's least width, so an opening with no rim still has an edge.
static const float THINNEST_RIM = 0.0001;

// The picture's blurred colour where the screen's pixel `outward` of the
// middle, `away` of the way to a corner, reads it at `zoom`.
float3 seen(float2 outward, float away, float zoom)
{
    // The middle reads from nearer the middle; a corner reads as the zoom alone puts it.
    const float nearer = ((1.0 - shape.y) + (shape.y * away * away)) / zoom;
    const float2 at = (middle.xy + (outward * nearer)) / sizes.xy;
    // Each place reads the copy whose pixels are about the blur's radius wide.
    const float copy = log2(max(shape.z, 1.0));
    const float2 disc = (DISC_RADII * shape.z) / sizes.zw;
    float3 colour = float3(0.0, 0.0, 0.0);
    for (int place = 0; place < PLACES; ++place) {
        const float3 spot = SPIRAL[place];
        colour += spot.z * picture.SampleLevel(between, at + (spot.xy * disc), copy).rgb;
    }

    return colour;
}

float4 lens_ps(Placed placed) : SV_Target0
{
    const float2 outward = placed.position.xy - middle.xy;
    const float away = saturate(length(outward) / middle.z);
    const float red = seen(outward, away, shape.x * (1.0 - shape.w)).r;
    const float green = seen(outward, away, shape.x).g;
    const float blue = seen(outward, away, shape.x * (1.0 + shape.w)).b;
    // From nothing at the rim's inner edge to all at the opening's edge, eased at both.
    const float across = saturate((away - (hole.x - hole.y)) / max(hole.y, THINNEST_RIM));
    const float through = across * across * (3.0 - (2.0 * across));
    return float4(red, green, blue, through * hole.z);
}
