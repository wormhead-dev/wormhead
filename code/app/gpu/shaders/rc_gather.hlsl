// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' nearest cascade gathered to one radiance per probe:
// each probe's rays over the whole view are averaged into (red, green, blue,
// transmittance) for the resolve pass to interpolate between probes.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the probe grid.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer RcGather : register(b0, space3)
{
    int4 grid;   // probes across, probes down, rays each probe, the atlas width
    int4 layout; // entries in the atlas, 0, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<float4> cascade : register(t0, space2);

float4 rc_gather_ps(Placed placed) : SV_Target0
{
    const int2 probe = int2(int(placed.position.x), int(placed.position.y));
    if (probe.x >= grid.x || probe.y >= grid.y)
    {
        return float4(0.0, 0.0, 0.0, 0.0);
    }

    const int probe_index = (probe.y * grid.x) + probe.x;
    const int probes = grid.x * grid.y;
    float3 radiance = float3(0.0, 0.0, 0.0);
    float transmittance = 0.0;
    for (int ray = 0; ray < grid.z; ++ray)
    {
        // Entries are direction-major: one ray's probes are contiguous.
        const int entry_index = (ray * probes) + probe_index;
        if (entry_index >= layout.x)
        {
            break;
        }

        const float4 entry = cascade[uint2(entry_index % grid.w, entry_index / grid.w)];
        radiance += entry.rgb;
        transmittance += entry.a;
    }

    const float count = max(float(grid.z), 1.0);
    return float4(radiance / count, transmittance / count);
}
