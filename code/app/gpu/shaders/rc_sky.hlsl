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

bool terrain_pixel(int2 pixel, int2 dims)
{
    if (pixel.x < 0 || pixel.y < 0 || pixel.x >= dims.x || pixel.y >= dims.y)
    {
        return false;
    }

    return terrain[uint2(pixel)] != 0u;
}

// Whether `local` (measured from the integer cell `origin`) lies in the map.
bool in_map_from(int2 origin, float2 local, int2 dims)
{
    return local.x >= -0.5 - float(origin.x) && local.y >= -0.5 - float(origin.y) &&
           local.x < float(dims.x) - 0.5 - float(origin.x) && local.y < float(dims.y) - 0.5 - float(origin.y);
}

// Whether the cell the ray centred at `center_cell + center_local` enters in
// `direction` is terrain. A centre on a pixel boundary enters the column and
// row its direction heads into; deriving that from the direction's sign keeps
// wide maps exact, where adding a tiny epsilon rounds away.
bool entered_terrain(int2 center_cell, float2 center_local, float2 direction, int2 dims)
{
    const float EDGE = 1.0e-4;
    const bool on_x = abs(center_local.x + 0.5) <= EDGE;
    const bool on_y = abs(center_local.y + 0.5) <= EDGE;
    int2 pixel = center_cell;
    if (on_x && direction.x < 0.0)
    {
        --pixel.x;
    }

    if (on_y && direction.y < 0.0)
    {
        --pixel.y;
    }

    return terrain_pixel(pixel, dims);
}

// Checks one traversed cell: 0 when it is clear, 1 when it blocks after the
// ray has left its starting terrain, and 2 when it lies outside the map.
int check_sky_cell(int2 origin, int2 offset, int2 dims, bool on_vertical_boundary, inout bool in_start_land)
{
    const int2 cell = origin + offset;
    if (cell.x < 0 || cell.y < 0 || cell.x >= dims.x || cell.y >= dims.y)
    {
        return 2;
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

        return 0;
    }

    return cast ? 1 : 0;
}

// Whether the segment from `local_from` (relative to `origin`) with offset
// `span` enters a blocking terrain pixel after leaving the starting terrain.
// Traversal stays in local coordinates relative to the ray's starting cell,
// where every coordinate is a half pixel, so corner crossings are exact and
// independent of the map position.
bool segment_blocks(int2 origin, float2 local_from, float2 span, int2 dims, inout bool in_start_land)
{
    const int2 step = int2(span.x >= 0.0 ? 1 : -1, span.y >= 0.0 ? 1 : -1);
    int2 start_offset = int2(floor(local_from + float2(0.5, 0.5)));
    float2 rel_from = local_from - float2(start_offset);

    // A segment starting on a pixel boundary owns the cell its direction
    // enters, not always the right or lower one.
    const float EDGE = 1.0e-4;
    if (step.x < 0 && abs(rel_from.x + 0.5) <= EDGE)
    {
        --start_offset.x;
        rel_from.x += 1.0;
    }

    if (step.y < 0 && abs(rel_from.y + 0.5) <= EDGE)
    {
        --start_offset.y;
        rel_from.y += 1.0;
    }

    const float2 rel_to = rel_from + span;
    int2 offset = start_offset;
    const int2 last_offset = start_offset + int2(floor(rel_to + float2(0.5, 0.5)));

    // A vertical ray on a pixel boundary touches both columns; checking one
    // would let a roof one pixel to either side light the ground differently.
    const bool on_vertical_boundary = abs(span.x) <= 1.0e-6 && abs(rel_from.x + 0.5) <= EDGE;

    // The endpoint of the segment before this one belongs to this segment's
    // direction-owned starting cell; check it before advancing across it.
    const int start_state = check_sky_cell(origin, offset, dims, on_vertical_boundary, in_start_land);
    if (start_state != 0)
    {
        return start_state == 1;
    }

    if (offset.x == last_offset.x && offset.y == last_offset.y)
    {
        return false;
    }

    const float x_rate = abs(span.x) > 1.0e-6 ? 1.0 / abs(span.x) : 1.0e30;
    const float y_rate = abs(span.y) > 1.0e-6 ? 1.0 / abs(span.y) : 1.0e30;
    const float x_edge = step.x > 0 ? 0.5 : -0.5;
    const float y_edge = step.y > 0 ? 0.5 : -0.5;
    float x_next = abs(span.x) > 1.0e-6 ? (x_edge - rel_from.x) / span.x : 1.0e30;
    float y_next = abs(span.y) > 1.0e-6 ? (y_edge - rel_from.y) / span.y : 1.0e30;
    x_next = max(x_next, 0.0);
    y_next = max(y_next, 0.0);
    for (int guard = 0; guard < 256; ++guard)
    {
        const float next = min(x_next, y_next);
        if (next >= 1.0 - 1.0e-5)
        {
            // The segment stops before crossing its far boundary: cells it
            // only enters at the endpoint belong to the next segment's
            // direction-owned start, or to no segment at the ray's end.
            return false;
        }

        if (abs(x_next - y_next) <= 1.0e-6)
        {
            offset.x += step.x;
            offset.y += step.y;
            x_next += x_rate;
            y_next += y_rate;
        }
        else if (x_next < y_next)
        {
            offset.x += step.x;
            x_next += x_rate;
        }
        else
        {
            offset.y += step.y;
            y_next += y_rate;
        }

        const int state = check_sky_cell(origin, offset, dims, on_vertical_boundary, in_start_land);
        if (state != 0)
        {
            return state == 1;
        }

        if (offset.x == last_offset.x && offset.y == last_offset.y)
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

    const int center2_x = (left * 2) + ((right - left) - 1);
    const int center2_y = (top * 2) + ((bottom - top) - 1);
    const int2 start_cell = int2((center2_x + 1) / 2, (center2_y + 1) / 2);
    const float2 local_centre = float2(float(center2_x - (2 * start_cell.x)) * 0.5,
                                       float(center2_y - (2 * start_cell.y)) * 0.5);
    uint open_rays = 0u;
    for (int ray = 0; ray < SKY_RAYS; ++ray)
    {
        const int slope = (ray < 8) ? -(16 - (2 * ray)) : (2 * (ray - 8) + 2);
        const float2 direction = float2(float(slope) * 0.0625, -1.0);
        const float2 step_span = direction * float(SKY_STEP);
        const bool started_in_land = entered_terrain(start_cell, local_centre, direction, dims);
        bool in_start_land = started_in_land;
        bool sees_sky = true;
        bool left_map = false;
        float2 local_from = local_centre;
        for (int step = 1; step <= SKY_STEPS; ++step)
        {
            const float2 local_to = local_from + step_span;
            if (segment_blocks(start_cell, local_from, step_span, dims, in_start_land))
            {
                sees_sky = false;
                break;
            }

            if (!in_map_from(start_cell, local_to, dims))
            {
                left_map = true;
                break;
            }

            local_from = local_to;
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
