// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' ray pass, fused with the merge of the cascade above:
// one probe per cell of a cascade's grid, each shooting `rays` directions over
// its own interval [start, end). A ray gathers the emission field along its
// way, losing its transmittance at the first caster it meets, and steps no
// farther than the occlusion distance field says is clear. Lower cascades
// immediately put their interval in front of the merged cascade above, sampled
// bilinearly between its four nearest probes and averaged over its four rays
// around this ray, so cascades run top down in two ping-pong atlases. Each
// entry is (radiance red, green, blue, transmittance).
//
// Entries are packed direction-major: entry = (ray * probes) + probe, where
// probe = (probe.y * probes_x) + probe.x, at
// (entry % atlas_width, entry / atlas_width). Consecutive atlas entries are
// therefore neighbouring probes in one direction, which the merge reads
// coalesced.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the atlas.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer RcRays : register(b0, space3)
{
    int4 image;   // the game image's width and height, 0, 0
    int4 cascade; // probe spacing, interval start, interval end, 0 (in pixels)
    int4 grid;    // probes across, probes down, rays each probe, the atlas width
    int4 layout;  // entries in the atlas, whether there is an upper cascade, 0, 0
    int4 clip;    // active-light AABB to clip the outermost cascade: left, top, right, bottom
    int4 upper;   // the upper cascade's probes across, probes down, rays, atlas width
    int4 spacing; // this cascade's probe spacing, the upper cascade's probe spacing, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<float4> emission : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<float4> nearest : register(t1, space2);
[[vk::binding(2, 2)]] Texture2D<float4> upper_merged : register(t2, space2);
[[vk::binding(3, 2)]] Texture2D<uint> mask4 : register(t3, space2);
[[vk::binding(4, 2)]] Texture2D<uint> mask16 : register(t4, space2);
[[vk::binding(5, 2)]] Texture2D<uint> mask64 : register(t5, space2);

static const float PI = 3.14159265358979323846;
static const int ITERATIONS = 12;
static const int SAMPLES = 6;
static const float LEAST_STEP = 0.25;
// Stays well inside half precision even when the merge adds two cascades.
static const float MAX_RADIANCE = 16384.0;

// Positions below are relative to the integer probe base cell, where every
// coordinate stays small on a wide picture and ownership matches exact
// floating-point geometry.
bool in_picture(float2 at, int2 base, int4 image)
{
    const float2 low = float2(-0.5 - float(base.x), -0.5 - float(base.y));
    const float2 high = float2(float(image.x) - 0.5 - float(base.x), float(image.y) - 0.5 - float(base.y));
    return at.x >= low.x && at.y >= low.y && at.x < high.x && at.y < high.y;
}

int2 pixel_at(float2 at, int2 base, int2 dims)
{
    return clamp(base + int2(floor(at + float2(0.5, 0.5))), int2(0, 0), dims - 1);
}

// Whether the segment from `from` to `to` passes through the picture's
// pixel rectangle. Unlike checking only a few sampled points, the slab test
// finds a segment that cuts across a corner of the picture.
bool segment_in_picture(float2 from, float2 to, int2 base, int4 image)
{
    const float2 low = float2(-0.5 - float(base.x), -0.5 - float(base.y));
    const float2 high = float2(float(image.x) - 0.5 - float(base.x), float(image.y) - 0.5 - float(base.y));
    const float2 span = to - from;
    float t_min = 0.0;
    float t_max = 1.0;
    if (abs(span.x) <= 1.0e-6)
    {
        if (from.x < low.x || from.x >= high.x)
        {
            return false;
        }
    }
    else
    {
        const float a = (low.x - from.x) / span.x;
        const float b = (high.x - from.x) / span.x;
        t_min = max(t_min, min(a, b));
        t_max = min(t_max, max(a, b));
        if (t_min > t_max)
        {
            return false;
        }
    }

    if (abs(span.y) <= 1.0e-6)
    {
        if (from.y < low.y || from.y >= high.y)
        {
            return false;
        }
    }
    else
    {
        const float a = (low.y - from.y) / span.y;
        const float b = (high.y - from.y) / span.y;
        t_min = max(t_min, min(a, b));
        t_max = min(t_max, max(a, b));
        if (t_min > t_max)
        {
            return false;
        }
    }

    return t_min <= t_max && t_max >= 0.0 && t_min <= 1.0;
}

// Whether the segment from `from` to `to` can meet the axis-aligned `low` to
// `high` box (inclusive), with a one-pixel margin so boundary rounding never
// clips a ray that touches it.
bool segment_hits_box(float2 from, float2 to, float2 low, float2 high)
{
    low -= float2(1.0, 1.0);
    high += float2(1.0, 1.0);
    const float2 span = to - from;
    float t_min = 0.0;
    float t_max = 1.0;
    if (abs(span.x) <= 1.0e-6)
    {
        if (from.x < low.x || from.x > high.x)
        {
            return false;
        }
    }
    else
    {
        const float a = (low.x - from.x) / span.x;
        const float b = (high.x - from.x) / span.x;
        t_min = max(t_min, min(a, b));
        t_max = min(t_max, max(a, b));
        if (t_min > t_max)
        {
            return false;
        }
    }

    if (abs(span.y) <= 1.0e-6)
    {
        if (from.y < low.y || from.y > high.y)
        {
            return false;
        }
    }
    else
    {
        const float a = (low.y - from.y) / span.y;
        const float b = (high.y - from.y) / span.y;
        t_min = max(t_min, min(a, b));
        t_max = min(t_max, max(a, b));
        if (t_min > t_max)
        {
            return false;
        }
    }

    return t_min <= 1.0 && t_max >= 0.0;
}

// A probe lies on the corner between four pixels. Its own caster exemption
// covers all four equally, so a wall reflected about a probe stays mirrored.
// `offset` is the pixel's cell relative to the probe base.
bool near_origin(int2 offset, float2 local_origin)
{
    const float2 apart = abs(float2(float(offset.x), float(offset.y)) - local_origin);
    return apart.x <= 0.5 && apart.y <= 0.5;
}

float nearest_distance(int2 pixel)
{
    const float4 offset = nearest[uint2(pixel)];
    return offset.w > 0.5 ? length(offset.xy) : 1.0e30;
}

// The nearest caster distance at a probe-adjacent corner pixel, ignoring
// pixels outside the picture. A boundary probe still takes the step bound
// from its valid adjacent pixels.
float corner_distance(int2 low, int2 high, int2 dims)
{
    float distance = 1.0e30;
    if (low.x >= 0 && low.y >= 0 && low.x < dims.x && low.y < dims.y)
    {
        distance = min(distance, nearest_distance(low));
    }

    if (high.x >= 0 && low.y >= 0 && high.x < dims.x && low.y < dims.y)
    {
        distance = min(distance, nearest_distance(int2(high.x, low.y)));
    }

    if (low.x >= 0 && high.y >= 0 && low.x < dims.x && high.y < dims.y)
    {
        distance = min(distance, nearest_distance(int2(low.x, high.y)));
    }

    if (high.x >= 0 && high.y >= 0 && high.x < dims.x && high.y < dims.y)
    {
        distance = min(distance, nearest_distance(high));
    }

    return distance;
}

int floor_div_int(int value, int divisor)
{
    return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
}

// Whether `pixel` holds a caster, tested by its bit in the 4x4 occupancy mask.
bool cast_at(int2 pixel, int2 dims)
{
    if (pixel.x < 0 || pixel.y < 0 || pixel.x >= dims.x || pixel.y >= dims.y)
    {
        return false;
    }

    const uint mask = mask4[uint2(pixel.x / 4, pixel.y / 4)];
    const uint bit = uint((pixel.y & 3) * 4 + (pixel.x & 3));
    return ((mask >> bit) & 1u) != 0u;
}

// The largest empty occupancy tile that wholly contains `pixel`, or 0 when
// the 4x4 leaf already has a caster or the pixel is outside the picture.
int empty_tile_side(int2 pixel, int2 dims)
{
    if (pixel.x < 0 || pixel.y < 0)
    {
        return 0;
    }

    const int2 tile64 = int2(pixel.x / 64, pixel.y / 64);
    if (tile64.x < (dims.x + 63) / 64 && tile64.y < (dims.y + 63) / 64 &&
        mask64[uint2(tile64)] == 0u)
    {
        return 64;
    }

    const int2 tile16 = int2(pixel.x / 16, pixel.y / 16);
    if (tile16.x < (dims.x + 15) / 16 && tile16.y < (dims.y + 15) / 16 &&
        mask16[uint2(tile16)] == 0u)
    {
        return 16;
    }

    const int2 tile4 = int2(pixel.x / 4, pixel.y / 4);
    if (tile4.x < (dims.x + 3) / 4 && tile4.y < (dims.y + 3) / 4 && mask4[uint2(tile4)] == 0u)
    {
        return 4;
    }

    return 0;
}

int2 tile_coord(int2 pixel, int side)
{
    return int2(floor_div_int(pixel.x, side), floor_div_int(pixel.y, side));
}

// Whether `pixel` holds a caster the ray may not pass through. The probe's
// own four-pixel corner keeps its exemption; pixels outside the picture hold
// no caster.
bool blocking(int2 pixel, int2 base, float2 local_origin, bool origin_caster, int2 dims)
{
    if (!cast_at(pixel, dims))
    {
        return false;
    }

    return !(origin_caster && near_origin(pixel - base, local_origin));
}

void advance_cross(inout int2 cell, inout float x_next, inout float y_next, int2 step, float x_rate,
                   float y_rate)
{
    if (abs(x_next - y_next) <= 1.0e-6)
    {
        cell.x += step.x;
        cell.y += step.y;
        x_next += x_rate;
        y_next += y_rate;
    }
    else if (x_next < y_next)
    {
        cell.x += step.x;
        x_next += x_rate;
    }
    else
    {
        cell.y += step.y;
        y_next += y_rate;
    }
}

// Whether the segment from `from` to `to` enters any blocking pixel cell
// after leaving its starting cell. A ray that only touches a caster at its
// endpoints could otherwise jump over the caster's corner. `cell` is kept
// relative to the probe base so crossings are computed on small coordinates.
// Empty 64x64, 16x16 and 4x4 occupancy tiles are jumped across without
// testing their pixels; mixed tiles test the leaf mask's bits.
bool crosses_caster(float2 from, float2 to, int2 base, float2 local_origin, bool origin_caster, int2 dims)
{
    const float2 span = to - from;
    int2 cell = int2(floor(from + float2(0.5, 0.5)));
    const int2 last = int2(floor(to + float2(0.5, 0.5)));
    if (cell.x == last.x && cell.y == last.y)
    {
        return false;
    }

    const int2 step = int2(span.x >= 0.0 ? 1 : -1, span.y >= 0.0 ? 1 : -1);
    const float x_rate = abs(span.x) > 1.0e-6 ? 1.0 / abs(span.x) : 1.0e30;
    const float y_rate = abs(span.y) > 1.0e-6 ? 1.0 / abs(span.y) : 1.0e30;
    const float x_edge = float(cell.x) + (step.x > 0 ? 0.5 : -0.5);
    const float y_edge = float(cell.y) + (step.y > 0 ? 0.5 : -0.5);
    float x_next = abs(span.x) > 1.0e-6 ? (x_edge - from.x) / span.x : 1.0e30;
    float y_next = abs(span.y) > 1.0e-6 ? (y_edge - from.y) / span.y : 1.0e30;
    x_next = max(x_next, 0.0);
    y_next = max(y_next, 0.0);
    int entered = 0;
    while (entered < 1024)
    {
        advance_cross(cell, x_next, y_next, step, x_rate, y_rate);
        ++entered;
        while (true)
        {
            const int2 absolute = base + cell;
            const int side = empty_tile_side(absolute, dims);
            if (side == 0)
            {
                break;
            }

            if (cell.x == last.x && cell.y == last.y)
            {
                return false;
            }

            const int2 tile = tile_coord(absolute, side);
            while (true)
            {
                if (entered >= 1024)
                {
                    return false;
                }

                advance_cross(cell, x_next, y_next, step, x_rate, y_rate);
                ++entered;
                const int2 next_tile = tile_coord(base + cell, side);
                if (next_tile.x != tile.x || next_tile.y != tile.y)
                {
                    break;
                }

                if (cell.x == last.x && cell.y == last.y)
                {
                    return false;
                }
            }
        }

        if (blocking(base + cell, base, local_origin, origin_caster, dims))
        {
            return true;
        }

        if (cell.x == last.x && cell.y == last.y)
        {
            return false;
        }
    }

    return false;
}

// The storage target rounds each cascade's result in half precision. The
// fused merge rounds its own interval the same way before combining it with
// the upper cascade, keeping the output bit for bit what separate passes wrote.
float half_round(float value)
{
    return f16tof32(f32tof16(value));
}

float3 half_round3(float3 value)
{
    return float3(half_round(value.x), half_round(value.y), half_round(value.z));
}

// One entry of the upper cascade's merged atlas in direction-major order.
float4 upper_at(int2 probe, int ray)
{
    const int probes = upper.x * upper.y;
    const int entry_index = (ray * probes) + ((probe.y * upper.x) + probe.x);
    return upper_merged[uint2(entry_index % upper.w, entry_index / upper.w)];
}

// This cascade's own interval in front of the upper cascade's intervals.
float4 merge_upper(float3 radiance, float transmittance, int2 probe, int ray_index)
{
    const float low_space = float(spacing.x);
    const float high_space = float(spacing.y);
    const float across =
        ((float(probe.x) * low_space) + ((low_space - 1.0) * 0.5) - ((high_space - 1.0) * 0.5)) / high_space;
    const float down =
        ((float(probe.y) * low_space) + ((low_space - 1.0) * 0.5) - ((high_space - 1.0) * 0.5)) / high_space;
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
    const float3 combined = min(max(radiance + (transmittance * next.rgb), float3(0.0, 0.0, 0.0)),
                                float3(MAX_RADIANCE, MAX_RADIANCE, MAX_RADIANCE));
    const float through = clamp(transmittance * next.a, 0.0, 1.0);
    return float4(combined, through);
}

float4 rc_rays_ps(Placed placed) : SV_Target0
{
    const int entry_index = (int(placed.position.y) * grid.w) + int(placed.position.x);
    if (entry_index >= layout.x)
    {
        return float4(0.0, 0.0, 0.0, 0.0);
    }

    const int probes = grid.x * grid.y;
    const int ray_index = entry_index / probes;
    const int probe_index = entry_index % probes;
    const int px = probe_index % grid.x;
    const int py = probe_index / grid.x;
    const float spacing = float(cascade.x);
    const float2 origin = float2((float(px) * spacing) + ((spacing - 1.0) * 0.5),
                                 (float(py) * spacing) + ((spacing - 1.0) * 0.5));
    // Each ray is its angular bin's centre, so a lower cascade's ray lines
    // up with the middle of its four upper rays.
    const float angle = (2.0 * PI * (float(ray_index) + 0.5)) / float(grid.z);
    const float2 direction = float2(cos(angle), sin(angle));
    const float start = float(cascade.y);
    const float end = float(cascade.z);
    const float most_step = max(1.0, (end - start) / float(SAMPLES));
    const int2 dims = int2(image.x, image.y);
    const int2 base = int2(floor(origin + float2(0.5, 0.5)));
    const float2 local_origin = origin - float2(base);
    const int2 raw_low = base + int2(floor(local_origin));
    const int2 raw_high = base + int2(floor(local_origin + float2(1.0, 1.0)));
    const int2 low_pixel = clamp(raw_low, int2(0, 0), dims - 1);
    const int2 high_pixel = clamp(raw_high, int2(0, 0), dims - 1);
    // At a picture edge a clamped corner would read an edge pixel twice and
    // wrongly give a wall beside a probe the probe's own exemption; all four
    // corner pixels must be in the picture to grant it.
    const bool corners_in_bounds = raw_low.x >= 0 && raw_low.y >= 0 && raw_high.x < dims.x && raw_high.y < dims.y;
    const bool origin_caster = corners_in_bounds && cast_at(int2(low_pixel.x, low_pixel.y), dims) &&
                               cast_at(int2(high_pixel.x, low_pixel.y), dims) &&
                               cast_at(int2(low_pixel.x, high_pixel.y), dims) &&
                               cast_at(int2(high_pixel.x, high_pixel.y), dims);

    // A ray whose whole interval misses the picture cannot gather emission or
    // meet a caster there. The outermost cascade has nothing merged behind it,
    // so it may also skip intervals missing every active light's AABB.
    const float2 start_at = local_origin + (direction * start);
    const float2 end_at = local_origin + (direction * end);
    const bool misses_picture =
        !segment_hits_box(start_at, end_at, float2(-0.5 - float(base.x), -0.5 - float(base.y)),
                          float2(float(dims.x) - 0.5 - float(base.x), float(dims.y) - 0.5 - float(base.y)));
    const bool outside_lights =
        clip.z > clip.x && clip.w > clip.y &&
        !segment_hits_box(start_at, end_at, float2(float(clip.x) - float(base.x), float(clip.y) - float(base.y)),
                          float2(float(clip.z) - float(base.x), float(clip.w) - float(base.y)));

    float t = start;
    bool reached_end = misses_picture || outside_lights;
    float3 radiance = float3(0.0, 0.0, 0.0);
    float transmittance = 1.0;
    for (int step = 0; step < ITERATIONS && !reached_end; ++step)
    {
        if (t >= end)
        {
            reached_end = true;
            break;
        }

        const float2 at = local_origin + (direction * t);
        const bool inside = in_picture(at, base, image);
        const int2 pixel = pixel_at(at, base, dims);
        const bool near = origin_caster && near_origin(pixel - base, local_origin);
        // The nearest cascade starts on the probe's pixel corner, which
        // belongs to no one pixel; the corner stops no ray before it moves.
        const bool at_corner = t <= 0.0;
        if (inside && cast_at(pixel, dims) && !near && !at_corner)
        {
            transmittance = 0.0;
            break;
        }

        const float remaining = end - t;
        float delta = min(remaining, most_step);
        if (near)
        {
            // A probe on a caster leaves the four pixels around it before any
            // other caster can stop it.
            delta = min(delta, 1.0);
        }
        else if (inside || at_corner)
        {
            float distance = nearest_distance(pixel);
            if (at_corner)
            {
                // All valid pixels around the corner bound the first step,
                // so neither side of a wall reflected about the probe is
                // nearer; a probe on the picture boundary still gets its
                // bound from the adjacent pixels that exist.
                distance = corner_distance(raw_low, raw_high, dims);
            }

            if (distance < 1.0e29)
            {
                delta = min(delta, max(distance - 1.5, 0.5));
            }
        }

        delta = max(delta, LEAST_STEP);
        const bool finishing = delta >= remaining;
        if (finishing)
        {
            delta = remaining;
        }

        const float2 next_at = local_origin + (direction * (t + delta));
        const float2 middle = local_origin + (direction * (t + (delta * 0.5)));
        // The jump-flooded distance is an approximation, so every step is
        // checked against the caster pixels it spans rather than trusting a
        // clearance bound from it.
        if (segment_in_picture(at, next_at, base, image) &&
            crosses_caster(at, next_at, base, local_origin, origin_caster, dims))
        {
            transmittance = 0.0;
            break;
        }

        if (finishing)
        {
            reached_end = true;
        }

        if (in_picture(middle, base, image))
        {
            const int2 sample_at = pixel_at(middle, base, dims);
            radiance += transmittance * emission[uint2(sample_at)].rgb * delta;
        }

        t += delta;
        if (reached_end)
        {
            break;
        }
    }

    // An interval the steps could not finish is treated as blocked: nothing
    // beyond what was checked may pass through unchecked geometry.
    if (!reached_end)
    {
        transmittance = 0.0;
    }

    radiance = min(max(radiance, float3(0.0, 0.0, 0.0)), float3(MAX_RADIANCE, MAX_RADIANCE, MAX_RADIANCE));
    if (layout.y == 0)
    {
        return float4(radiance, transmittance);
    }

    // The storage target rounds this cascade's own interval before the merge
    // read it; keep that rounding so fused output matches separate passes.
    const float4 own = float4(half_round3(radiance), half_round(transmittance));
    if (own.a == 0.0)
    {
        return own;
    }

    return merge_upper(own.rgb, own.a, int2(px, py), ray_index);
}
