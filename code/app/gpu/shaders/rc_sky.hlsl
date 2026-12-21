// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' sky visibility grid: 8-pixel cells aligned to the
// map's pixels, each cell's centre (clipped to the map's edge) casting
// sixteen upward rays (slopes -16..16 across per 16 up, mirrored in exact
// pairs) that step 4 pixels up to 256 while checking every pixel cell the
// steps cross. A ray that leaves the terrain it started in and meets terrain
// again sees no sky; leaving the map above its top sees open sky. The cell
// writes the share of its rays that reach open sky, in 256ths.
//
// Bindings follow SDL_CreateGPUShader's layout: a fragment shader's storage
// textures in (t, space2) and its uniforms in (b, space3). The quad is
// ops.hlsl's quad_vs over the sky grid.

struct Placed
{
    float4 position : SV_Position;
};

cbuffer RcSky : register(b0, space3)
{
    int4 grid;   // cells across, cells down, cell side, 0
    int4 map;    // terrain map width, height, 0, 0
    int4 anchor; // first map cell's column, row, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<uint> terrain : register(t0, space2);

static const int SKY_RAYS = 16;
static const int SKY_STEP = 4;
static const int SKY_STEPS = 64;

bool in_map(float2 at, int2 dims)
{
    return at.x >= -0.5 && at.y >= -0.5 && at.x < float(dims.x) - 0.5 && at.y < float(dims.y) - 0.5;
}

int2 pixel_at(float2 at, int2 dims)
{
    return clamp(int2(floor(at + float2(0.5, 0.5))), int2(0, 0), dims - 1);
}

bool terrain_pixel(int2 pixel, int2 dims)
{
    if (pixel.x < 0 || pixel.y < 0 || pixel.x >= dims.x || pixel.y >= dims.y)
    {
        return false;
    }

    return terrain[uint2(pixel)] != 0u;
}

// Whether the point touches terrain, treating a point on a pixel boundary as
// touching all four pixels around it so reflected scenes stay symmetric.
bool touches_terrain(float2 at, int2 dims)
{
    if (!in_map(at, dims))
    {
        return false;
    }

    const int2 chosen = pixel_at(at, dims);
    const float2 fraction = at - floor(at);
    const float EDGE = 1.0e-4;
    const bool on_x = abs(fraction.x - 0.5) <= EDGE;
    const bool on_y = abs(fraction.y - 0.5) <= EDGE;
    if (on_x && on_y)
    {
        return terrain_pixel(chosen, dims) || terrain_pixel(int2(chosen.x - 1, chosen.y), dims) ||
               terrain_pixel(int2(chosen.x, chosen.y - 1), dims) ||
               terrain_pixel(int2(chosen.x - 1, chosen.y - 1), dims);
    }

    if (on_x)
    {
        return terrain_pixel(chosen, dims) || terrain_pixel(int2(chosen.x - 1, chosen.y), dims);
    }

    if (on_y)
    {
        return terrain_pixel(chosen, dims) || terrain_pixel(int2(chosen.x, chosen.y - 1), dims);
    }

    return terrain_pixel(chosen, dims);
}

// Whether the segment from `from` with local offset `span` enters a blocking
// terrain pixel after leaving the starting terrain. Traversal stays in
// coordinates local to the starting cell, so corner crossings do not depend
// on the screen position, and every pixel cell crossed is visited.
bool segment_blocks(float2 from, float2 span, int2 dims, inout bool in_start_land)
{
    const int2 start = int2(floor(from + float2(0.5, 0.5)));
    const float2 local_from = from - float2(start);
    const float2 local_to = local_from + span;
    int2 cell = start;
    const int2 last = start + int2(floor(local_to + float2(0.5, 0.5)));
    if (cell.x == last.x && cell.y == last.y)
    {
        return false;
    }

    // A vertical ray on a pixel boundary touches both columns; checking one
    // would let a roof one pixel to either side light the ground differently.
    const float EDGE = 1.0e-4;
    const bool on_vertical_boundary = abs(span.x) <= 1.0e-6 && abs(local_from.x + 0.5) <= EDGE;

    const int2 step = int2(span.x >= 0.0 ? 1 : -1, span.y >= 0.0 ? 1 : -1);
    const float x_rate = abs(span.x) > 1.0e-6 ? 1.0 / abs(span.x) : 1.0e30;
    const float y_rate = abs(span.y) > 1.0e-6 ? 1.0 / abs(span.y) : 1.0e30;
    const float x_edge = step.x > 0 ? 0.5 : -0.5;
    const float y_edge = step.y > 0 ? 0.5 : -0.5;
    float x_next = abs(span.x) > 1.0e-6 ? (x_edge - local_from.x) / span.x : 1.0e30;
    float y_next = abs(span.y) > 1.0e-6 ? (y_edge - local_from.y) / span.y : 1.0e30;
    x_next = max(x_next, 0.0);
    y_next = max(y_next, 0.0);
    for (int guard = 0; guard < 256; ++guard)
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

        if (cell.x < 0 || cell.y < 0 || cell.x >= dims.x || cell.y >= dims.y)
        {
            return false;
        }

        bool cast = terrain[uint2(cell)] != 0u;
        if (on_vertical_boundary && cell.x > 0)
        {
            cast = cast || terrain[uint2(cell.x - 1, cell.y)] != 0u;
        }

        if (in_start_land)
        {
            if (!cast)
            {
                in_start_land = false;
            }
        }
        else if (cast)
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

uint4 rc_sky_ps(Placed placed) : SV_Target0
{
    const int2 cell_index = int2(int(placed.position.x), int(placed.position.y));
    if (cell_index.x >= grid.x || cell_index.y >= grid.y)
    {
        return uint4(0u, 0u, 0u, 255u);
    }

    const int side = max(grid.z, 1);
    const int2 dims = int2(map.x, map.y);
    const int column = anchor.x + cell_index.x;
    const int row = anchor.y + cell_index.y;
    const int left = max(column * side, 0);
    const int top = max(row * side, 0);
    const int right = min((column + 1) * side, dims.x);
    const int bottom = min((row + 1) * side, dims.y);
    if (right <= left || bottom <= top)
    {
        return uint4(256u, 0u, 0u, 255u);
    }

    const float2 centre = float2(float(left) + ((float(right - left) - 1.0) * 0.5),
                                 float(top) + ((float(bottom - top) - 1.0) * 0.5));
    uint open_rays = 0u;
    for (int ray = 0; ray < SKY_RAYS; ++ray)
    {
        const int slope = (ray < 8) ? -(16 - (2 * ray)) : (2 * (ray - 8) + 2);
        const float2 direction = float2(float(slope) * 0.0625, -1.0);
        const float2 step_span = direction * float(SKY_STEP);
        const float2 entry = centre + (direction * 1.0e-3);
        const bool started_in_land = touches_terrain(entry, dims);
        bool in_start_land = started_in_land;
        bool sees_sky = true;
        bool left_map = false;
        float2 from = centre;
        for (int step = 1; step <= SKY_STEPS; ++step)
        {
            const float2 at = from + step_span;
            if (segment_blocks(from, step_span, dims, in_start_land))
            {
                sees_sky = false;
                break;
            }

            if (!in_map(at, dims))
            {
                left_map = true;
                break;
            }

            from = at;
        }

        if (started_in_land && in_start_land && !left_map)
        {
            sees_sky = false;
        }

        if (sees_sky)
        {
            ++open_rays;
        }
    }

    return uint4(open_rays * (256 / SKY_RAYS), 0u, 0u, 255u);
}
