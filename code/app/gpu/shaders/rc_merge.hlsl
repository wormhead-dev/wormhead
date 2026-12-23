// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' merge pass: a cascade's own interval's radiance is
// put in front of the next cascade's, taken bilinearly between its four
// nearest probes and averaged over the four of its rays around the lower
// cascade's ray. Radiance goes in front to back (L + T * L_next) and
// transmittance multiplies. Each entry is (radiance red, green, blue,
// transmittance).
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the lower cascade's atlas.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer RcMerge : register(b0, space3)
{
    int4 image;  // the game image's width and height, 0, 0
    int4 lower;  // probes across, probes down, rays each probe, the atlas width
    int4 upper;  // the same, for the cascade after it
    int4 spacing; // lower probe spacing, upper probe spacing, lower total, upper total
};

[[vk::binding(0, 2)]] Texture2D<float4> raw : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<float4> upper_merged : register(t1, space2);

// Bounds the half-precision targets; two cascades' merge stays inside it.
static const float MAX_RADIANCE = 16384.0;

float4 upper_at(int2 probe, int ray)
{
    const int entry_index = ((probe.y * upper.x) + probe.x) * upper.z + ray;
    return upper_merged[uint2(entry_index % upper.w, entry_index / upper.w)];
}

float4 rc_merge_ps(Placed placed) : SV_Target0
{
    const int entry_index = (int(placed.position.y) * lower.w) + int(placed.position.x);
    if (entry_index >= spacing.z)
    {
        return float4(0.0, 0.0, 0.0, 0.0);
    }

    const float4 own = raw[uint2(entry_index % lower.w, entry_index / lower.w)];
    if (own.a == 0.0)
    {
        return float4(min(max(own.rgb, float3(0.0, 0.0, 0.0)), float3(MAX_RADIANCE, MAX_RADIANCE, MAX_RADIANCE)), 0.0);
    }

    const int ray_index = entry_index % lower.z;
    const int probe_index = entry_index / lower.z;
    const int px = probe_index % lower.x;
    const int py = probe_index / lower.x;
    const float low_space = float(spacing.x);
    const float high_space = float(spacing.y);
    const float across = ((float(px) * low_space) + ((low_space - 1.0) * 0.5) - ((high_space - 1.0) * 0.5)) / high_space;
    const float down = ((float(py) * low_space) + ((low_space - 1.0) * 0.5) - ((high_space - 1.0) * 0.5)) / high_space;
    const int x0 = int(floor(across));
    const int y0 = int(floor(down));
    const float tx = across - float(x0);
    const float ty = down - float(y0);
    const int cx0 = clamp(x0, 0, upper.x - 1);
    const int cx1 = clamp(x0 + 1, 0, upper.x - 1);
    const int cy0 = clamp(y0, 0, upper.y - 1);
    const int cy1 = clamp(y0 + 1, 0, upper.y - 1);
    const int base_ray = ray_index * 4;

    float4 c00 = float4(0.0, 0.0, 0.0, 0.0);
    float4 c10 = float4(0.0, 0.0, 0.0, 0.0);
    float4 c01 = float4(0.0, 0.0, 0.0, 0.0);
    float4 c11 = float4(0.0, 0.0, 0.0, 0.0);
    for (int sample = 0; sample < 4; ++sample)
    {
        const int upper_ray = min(base_ray + sample, upper.z - 1);
        c00 += upper_at(int2(cx0, cy0), upper_ray);
        c10 += upper_at(int2(cx1, cy0), upper_ray);
        c01 += upper_at(int2(cx0, cy1), upper_ray);
        c11 += upper_at(int2(cx1, cy1), upper_ray);
    }

    c00 *= 0.25;
    c10 *= 0.25;
    c01 *= 0.25;
    c11 *= 0.25;
    const float4 next = (c00 * ((1.0 - tx) * (1.0 - ty))) + (c10 * (tx * (1.0 - ty))) +
                        (c01 * ((1.0 - tx) * ty)) + (c11 * (tx * ty));
    const float3 radiance = min(max(own.rgb + (own.a * next.rgb), float3(0.0, 0.0, 0.0)),
                                float3(MAX_RADIANCE, MAX_RADIANCE, MAX_RADIANCE));
    const float transmittance = clamp(own.a * next.a, 0.0, 1.0);
    return float4(radiance, transmittance);
}
