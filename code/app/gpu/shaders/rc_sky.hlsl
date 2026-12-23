// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' sky visibility grid: map-aligned cells of `grid.z`
// pixels, each cell's centre (clipped to the map's edge) casting sixteen
// upward rays (slopes -16..16 across per 16 up, mirrored in exact pairs).
// A ray is traced by an integer DDA in local half-pixel-scaled coordinates
// relative to its starting cell, checking every pixel cell it crosses. The
// terrain's 4x4 and 16x16 tiles are classified EMPTY, MIXED or SOLID; the
// DDA jumps across homogeneous tiles without touching their pixels, and tests
// the individual cells of mixed tiles. A ray that leaves the terrain it started
// in and meets terrain again sees no sky; leaving the map above its top sees
// open sky. The cell writes the number of its rays that reach open sky, 0..16,
// in an R8 target.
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
    int4 grid;    // cells across, cells down, cell side, 0
    int4 map;     // terrain map width, height, 0, 0
    int4 anchor;  // first map cell's column, row, 0, 0
    int4 tiles;   // 4x4 tiles across, down, 16x16 tiles across, down
    int4 flags;   // whether the tile hierarchies are usable, 0, 0, 0
};

[[vk::binding(0, 2)]] Texture2D<uint> terrain : register(t0, space2);
[[vk::binding(1, 2)]] Texture2D<uint> fine_tiles : register(t1, space2);
[[vk::binding(2, 2)]] Texture2D<uint> coarse_tiles : register(t2, space2);

static const int SKY_RAYS = 16;
static const uint EMPTY_TILE = 0u;
static const uint MIXED_TILE = 1u;
static const uint SOLID_TILE = 2u;
static const float EDGE = 1.0e-4;
// Local coordinates are in 1/32 pixel units, so every cell boundary lies on
// an integer multiple of 16 and the 256-pixel ray spans 8192 units.
static const int SCALE = 32;
static const int BOUNDARY = 16;
static const int RAY_SCALED = 256 * SCALE;

int floor_div(int value, int divisor)
{
    return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
}

bool terrain_pixel(int2 pixel, int2 dims)
{
    if (pixel.x < 0 || pixel.y < 0 || pixel.x >= dims.x || pixel.y >= dims.y)
    {
        return false;
    }

    return terrain[uint2(pixel)] != 0u;
}

// Whether the cell the ray centred at `center_cell + center_local` enters in
// `direction` is terrain. A centre on a pixel boundary enters the column and
// row its direction heads into; deriving that from the direction's sign keeps
// wide maps exact, where adding a tiny epsilon rounds away.
bool entered_terrain(int2 center_cell, float2 center_local, float2 direction, int2 dims)
{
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

// One pixel cell's classification: 0 clear, 1 blocks after the ray has left
// its starting terrain, 2 outside the map.
int check_sky_cell(int2 cell, int2 dims, inout bool in_start_land)
{
    if (cell.x < 0 || cell.y < 0 || cell.x >= dims.x || cell.y >= dims.y)
    {
        return 2;
    }

    const bool cast = terrain[uint2(cell)] != 0u;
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

// The homogeneous tile containing `cell`, if any: returns 0 for an empty tile
// and 2 for a solid one, naming the tile in `key` and its side in `side`.
// Returns 1 (mixed) when the cell must be tested pixel by pixel.
uint tile_state(int2 cell, out int2 key, out int side)
{
    key = int2(0, 0);
    side = 0;
    if (flags.x == 0)
    {
        return MIXED_TILE;
    }

    const int2 coarse_key = int2(cell.x >> 4, cell.y >> 4);
    if (coarse_key.x >= 0 && coarse_key.y >= 0 && coarse_key.x < tiles.z && coarse_key.y < tiles.w)
    {
        const uint state = coarse_tiles[uint2(coarse_key)];
        if (state != MIXED_TILE)
        {
            key = coarse_key;
            side = 16;
            return state;
        }
    }

    const int2 fine_key = int2(cell.x >> 2, cell.y >> 2);
    if (fine_key.x >= 0 && fine_key.y >= 0 && fine_key.x < tiles.x && fine_key.y < tiles.y)
    {
        const uint state = fine_tiles[uint2(fine_key)];
        if (state != MIXED_TILE)
        {
            key = fine_key;
            side = 4;
            return state;
        }
    }

    return MIXED_TILE;
}

// Advances the integer DDA to the next cell along the ray, or returns false
// when the ray has reached its 256-pixel end without crossing another boundary.
// `delta_x` and `delta_y` are the remaining distances in 1/32 pixel units from
// the ray's starting point to the next vertical and horizontal cell boundary;
// the next crossing is whichever gives the smaller vertical-ray parameter.
bool advance_dda(inout int2 offset, inout int delta_x, inout int delta_y, int dirx, int slope_abs)
{
    const int next_x = 16 * delta_x;       // proportional to vertical parameter by slope_abs
    const int next_y = slope_abs * delta_y;
    const int end = slope_abs * RAY_SCALED;
    if (min(next_x, next_y) >= end)
    {
        return false;
    }

    if (next_x == next_y)
    {
        offset.x += dirx;
        offset.y -= 1;
        delta_x += SCALE;
        delta_y += SCALE;
    }
    else if (next_x < next_y)
    {
        offset.x += dirx;
        delta_x += SCALE;
    }
    else
    {
        offset.y -= 1;
        delta_y += SCALE;
    }

    return true;
}

uint rc_sky_ps(Placed placed) : SV_Target0
{
    const int2 cell_index = int2(int(placed.position.x), int(placed.position.y));
    if (cell_index.x >= grid.x || cell_index.y >= grid.y)
    {
        return uint(SKY_RAYS);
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
        return uint(SKY_RAYS);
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
        const bool started_in_land = entered_terrain(start_cell, local_centre, direction, dims);
        bool in_start_land = started_in_land;
        bool sees_sky = true;
        bool left_map = false;

        const int dirx = slope > 0 ? 1 : -1;
        const int slope_abs = abs(slope);
        int2 offset = int2(floor(local_centre + float2(0.5, 0.5)));
        float2 rel = local_centre - float2(offset);
        if (dirx < 0 && abs(rel.x + 0.5) <= EDGE)
        {
            --offset.x;
            rel.x += 1.0;
        }

        if (abs(rel.y + 0.5) <= EDGE)
        {
            --offset.y;
            rel.y += 1.0;
        }

        const int x0 = int(rel.x * float(SCALE));
        const int y0 = int(rel.y * float(SCALE));
        int delta_x = dirx > 0 ? (BOUNDARY - x0) : (x0 + BOUNDARY);
        int delta_y = y0 + BOUNDARY;
        if (delta_x <= 0)
        {
            delta_x += SCALE;
        }

        if (delta_y <= 0)
        {
            delta_y += SCALE;
        }

        while (true)
        {
            const int2 cell = start_cell + offset;
            if (cell.x < 0 || cell.y < 0 || cell.x >= dims.x || cell.y >= dims.y)
            {
                left_map = true;
                break;
            }

            int2 tile_key = int2(0, 0);
            int tile_side = 0;
            const uint state = tile_state(cell, tile_key, tile_side);
            if (tile_side > 0 && state != MIXED_TILE)
            {
                if (state == EMPTY_TILE)
                {
                    in_start_land = false;
                }
                else if (!in_start_land)
                {
                    sees_sky = false;
                    break;
                }

                // Jump directly to the first cell outside the homogeneous
                // tile, advancing exactly the same x/y crossing events as
                // repeated advance_dda calls (including simultaneous ties).
                const int shift = tile_side == 16 ? 4 : 2;
                const int tile_min_x = tile_key.x << shift;
                const int tile_min_y = tile_key.y << shift;
                const int steps_x = dirx > 0 ? ((tile_key.x + 1) * tile_side) - cell.x : cell.x - tile_min_x + 1;
                const int steps_y = cell.y - tile_min_y + 1;
                const int exit_x = 16 * (delta_x + ((steps_x - 1) * SCALE));
                const int exit_y = slope_abs * (delta_y + ((steps_y - 1) * SCALE));
                const int end_time = slope_abs * RAY_SCALED;
                const int exit_time = min(exit_x, exit_y);
                const bool reached_end = end_time <= exit_time;
                const int limit = reached_end ? end_time - 1 : exit_time;
                const int base_x = 16 * delta_x;
                const int base_y = slope_abs * delta_y;
                int x_count = 0;
                if (base_x <= limit)
                {
                    x_count = min(steps_x, ((limit - base_x) / (16 * SCALE)) + 1);
                }

                int y_count = 0;
                if (base_y <= limit)
                {
                    y_count = min(steps_y, ((limit - base_y) / (slope_abs * SCALE)) + 1);
                }

                offset.x += dirx * x_count;
                offset.y -= y_count;
                delta_x += x_count * SCALE;
                delta_y += y_count * SCALE;
                if (reached_end)
                {
                    break;
                }

                continue;
            }

            const int cell_blocks = check_sky_cell(cell, dims, in_start_land);
            if (cell_blocks == 1)
            {
                sees_sky = false;
                break;
            }

            if (cell_blocks == 2)
            {
                left_map = true;
                break;
            }

            if (!advance_dda(offset, delta_x, delta_y, dirx, slope_abs))
            {
                break;
            }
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

    return open_rays;
}
