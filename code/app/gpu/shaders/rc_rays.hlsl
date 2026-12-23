// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' ray pass: one probe per cell of a cascade's grid,
// each shooting `rays` directions over its own interval [start, end). A ray
// gathers the emission field along its way, losing its transmittance at the
// first caster it meets, and steps no farther than the occlusion distance
// field says is clear. Each entry is (radiance red, green, blue, transmittance).
//
// The cascade's entries are packed in a row-major atlas: entry = (probe * rays)
// + ray, at (entry % atlas_width, entry / atlas_width).
//
// Casters are tested through an exact occupancy pyramid built from the frame's
// caster mask: a segment whose whole cell bounding box lies in empty 64x64,
// 16x16 or 4x4 tiles is skipped as a whole, and otherwise each crossed cell is
// tested by its bit in the 4x4 leaf mask.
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
    int4 layout;  // entries in the atlas, whether this is the outermost cascade, 0, 0
    int4 clip;    // active-light AABB to clip the outermost cascade: left, top, right, bottom
};

[[vk::binding(0, 2)]] Texture2D<float4> emission : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<float2> nearest : register(t1, space2);
[[vk::binding(2, 2)]] Texture2D<uint> mask4 : register(t2, space2);
[[vk::binding(3, 2)]] Texture2D<uint> mask16 : register(t3, space2);
[[vk::binding(4, 2)]] Texture2D<uint> mask64 : register(t4, space2);

static const float PI = 3.14159265358979323846;
static const int ITERATIONS = 12;
static const int SAMPLES = 6;
static const float LEAST_STEP = 0.25;
// Distance-field entries with x at or above this are the invalid sentinel.
static const float VALID_LIMIT = 32768.0;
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
    const float2 offset = nearest[uint2(pixel)];
    return offset.x < VALID_LIMIT ? length(offset) : 1.0e30;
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

// Whether every occupancy tile touched by the inclusive cell box [low, high]
// is empty, using the coarsest pyramid level that covers the box cheaply.
bool box_empty(int2 low, int2 high, int2 dims)
{
    low = max(low, int2(0, 0));
    high = min(high, dims - 1);
    if (low.x > high.x || low.y > high.y)
    {
        return true;
    }

    // A short segment inside one 4x4 leaf only needs that leaf mask.
    const int2 leaf_low = low >> 2;
    const int2 leaf_high = high >> 2;
    if (leaf_low.x == leaf_high.x && leaf_low.y == leaf_high.y)
    {
        return mask4[uint2(leaf_low)] == 0u;
    }

    const int2 c0 = low / 64;
    const int2 c1 = high / 64;
    int count = (c1.x - c0.x + 1) * (c1.y - c0.y + 1);
    if (count > 64)
    {
        return false;
    }

    bool any = false;
    for (int y = c0.y; y <= c1.y && !any; ++y)
    {
        for (int x = c0.x; x <= c1.x; ++x)
        {
            if (mask64[uint2(x, y)] != 0u)
            {
                any = true;
                break;
            }
        }
    }

    if (!any)
    {
        return true;
    }

    const int2 f0 = low / 16;
    const int2 f1 = high / 16;
    count = (f1.x - f0.x + 1) * (f1.y - f0.y + 1);
    if (count > 64)
    {
        return false;
    }

    any = false;
    for (int y = f0.y; y <= f1.y && !any; ++y)
    {
        for (int x = f0.x; x <= f1.x; ++x)
        {
            if (mask16[uint2(x, y)] != 0u)
            {
                any = true;
                break;
            }
        }
    }

    if (!any)
    {
        return true;
    }

    const int2 q0 = low / 4;
    const int2 q1 = high / 4;
    count = (q1.x - q0.x + 1) * (q1.y - q0.y + 1);
    if (count > 64)
    {
        return false;
    }

    for (int y = q0.y; y <= q1.y; ++y)
    {
        for (int x = q0.x; x <= q1.x; ++x)
        {
            if (mask4[uint2(x, y)] != 0u)
            {
                return false;
            }
        }
    }

    return true;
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
// A segment whose cell bounding box lies in empty occupancy tiles returns
// before walking its pixels; otherwise each crossed cell tests its leaf bit.
bool crosses_caster(float2 from, float2 to, int2 base, float2 local_origin, bool origin_caster, int2 dims)
{
    const float2 span = to - from;
    int2 cell = int2(floor(from + float2(0.5, 0.5)));
    const int2 last = int2(floor(to + float2(0.5, 0.5)));
    if (cell.x == last.x && cell.y == last.y)
    {
        return false;
    }

    if (box_empty(base + min(cell, last), base + max(cell, last), dims))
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
    int2 cached_tile = int2(-1, -1);
    uint cached_leaf = 0u;
    while (entered < 1024)
    {
        advance_cross(cell, x_next, y_next, step, x_rate, y_rate);
        ++entered;
        const int2 absolute = base + cell;
        if (absolute.x >= 0 && absolute.y >= 0 && absolute.x < dims.x && absolute.y < dims.y)
        {
            const int2 tile = absolute >> 2;
            if (tile.x != cached_tile.x || tile.y != cached_tile.y)
            {
                cached_tile = tile;
                cached_leaf = mask4[uint2(tile)];
            }

            const uint bit = uint(((absolute.y & 3) * 4) + (absolute.x & 3));
            if (((cached_leaf >> bit) & 1u) != 0u && !(origin_caster && near_origin(cell, local_origin)))
            {
                return true;
            }
        }

        if (cell.x == last.x && cell.y == last.y)
        {
            return false;
        }
    }

    return false;
}

float4 rc_rays_ps(Placed placed) : SV_Target0
{
    const int entry_index = (int(placed.position.y) * grid.w) + int(placed.position.x);
    if (entry_index >= layout.x)
    {
        return float4(0.0, 0.0, 0.0, 0.0);
    }

    const int ray_index = entry_index % grid.z;
    const int probe_index = entry_index / grid.z;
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

    // A ray whose whole interval misses the picture cannot gather emission or
    // meet a caster there. The outermost cascade has nothing merged behind it,
    // so it may also skip intervals missing every active light's AABB; lower
    // cascades still walk them to keep transmittance exact.
    const float2 start_at = local_origin + (direction * start);
    const float2 end_at = local_origin + (direction * end);
    const bool misses_picture =
        !segment_hits_box(start_at, end_at, float2(-0.5 - float(base.x), -0.5 - float(base.y)),
                          float2(float(dims.x) - 0.5 - float(base.x), float(dims.y) - 0.5 - float(base.y)));
    // A light box covering the whole picture cannot skip any picture sample;
    // treat it as no clip so the per-sample test disappears on common frames.
    const bool has_clip = clip.z > clip.x && clip.w > clip.y && !(clip.x <= 0 && clip.y <= 0 &&
                                                                 clip.z >= image.x - 1 && clip.w >= image.y - 1);
    const bool outside_lights =
        has_clip && !segment_hits_box(start_at, end_at,
                                      float2(float(clip.x) - float(base.x), float(clip.y) - float(base.y)),
                                      float2(float(clip.z) - float(base.x), float(clip.w) - float(base.y)));

    bool origin_caster = false;
    if (cascade.y == 0 && !misses_picture && !(outside_lights && layout.y != 0) && corners_in_bounds)
    {
        if (cascade.x == 4)
        {
            // Spacing four places the four corner pixels in one 4x4 leaf at
            // bits 5, 6, 9 and 10 (mask 0x0660).
            origin_caster = (mask4[uint2(low_pixel.x >> 2, low_pixel.y >> 2)] & 0x0660u) == 0x0660u;
        }
        else
        {
            origin_caster = cast_at(int2(low_pixel.x, low_pixel.y), dims) &&
                            cast_at(int2(high_pixel.x, low_pixel.y), dims) &&
                            cast_at(int2(low_pixel.x, high_pixel.y), dims) &&
                            cast_at(int2(high_pixel.x, high_pixel.y), dims);
        }
    }

    float t = start;
    bool reached_end = misses_picture || (outside_lights && layout.y != 0);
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
            bool emits = true;
            if (has_clip)
            {
                emits = !outside_lights && sample_at.x >= clip.x && sample_at.x <= clip.z &&
                        sample_at.y >= clip.y && sample_at.y <= clip.w;
            }

            if (emits)
            {
                radiance += transmittance * emission[uint2(sample_at)].rgb * delta;
            }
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
    return float4(radiance, transmittance);
}
