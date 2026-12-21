// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' sky visibility grid: on 8-pixel cells over the
// picture, five rays leave each cell's covered centre towards the sky
// (straight up and up to 45 degrees either side), stepping 4 pixels up to
// 256 while checking every pixel cell the steps cross. A ray that leaves the
// land it started in and meets a caster again sees no sky. The cell writes
// how many of its five rays reach open sky, 0..5.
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
    int4 image; // the game image's width and height, 0, 0
    int4 grid;  // cells across, cells down, cell side, 0
};

[[vk::binding(0, 2)]] Texture2D<uint> casts : register(t0, space2);

static const float PI = 3.14159265358979323846;
static const int SKY_RAYS = 5;
static const int SKY_STEP = 4;
static const int SKY_STEPS = 64;

bool in_picture(float2 at, int4 image)
{
    return at.x >= -0.5 && at.y >= -0.5 && at.x < float(image.x) - 0.5 && at.y < float(image.y) - 0.5;
}

int2 pixel_at(float2 at, int2 dims)
{
    return clamp(int2(floor(at + float2(0.5, 0.5))), int2(0, 0), dims - 1);
}

bool caster_pixel(int2 pixel, int2 dims)
{
    if (pixel.x < 0 || pixel.y < 0 || pixel.x >= dims.x || pixel.y >= dims.y)
    {
        return false;
    }

    return casts[uint2(pixel)] != 0u;
}

// Whether the point touches a caster, treating a point on a pixel boundary as
// touching all four pixels around it so reflected scenes stay symmetric.
bool touches_caster(float2 at, int4 image, int2 dims)
{
    if (!in_picture(at, image))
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
        return caster_pixel(chosen, dims) || caster_pixel(int2(chosen.x - 1, chosen.y), dims) ||
               caster_pixel(int2(chosen.x, chosen.y - 1), dims) ||
               caster_pixel(int2(chosen.x - 1, chosen.y - 1), dims);
    }

    if (on_x)
    {
        return caster_pixel(chosen, dims) || caster_pixel(int2(chosen.x - 1, chosen.y), dims);
    }

    if (on_y)
    {
        return caster_pixel(chosen, dims) || caster_pixel(int2(chosen.x, chosen.y - 1), dims);
    }

    return caster_pixel(chosen, dims);
}

// Whether the segment from `from` with local offset `span` enters a blocking
// caster after leaving the starting terrain. Traversal stays in coordinates
// local to the starting cell, so corner crossings do not depend on the screen
// position, and every pixel cell crossed is visited.
bool segment_blocks(float2 from, float2 span, int4 image, int2 dims, inout bool in_start_land)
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

        bool cast = casts[uint2(cell)] != 0u;
        if (on_vertical_boundary && cell.x > 0)
        {
            cast = cast || casts[uint2(cell.x - 1, cell.y)] != 0u;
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
    const int first_x = cell_index.x * side;
    const int first_y = cell_index.y * side;
    const int covered_x = min(side, image.x - first_x);
    const int covered_y = min(side, image.y - first_y);
    if (covered_x <= 0 || covered_y <= 0)
    {
        return uint4(0u, 0u, 0u, 255u);
    }

    const float2 centre = float2(float(first_x) + ((float(covered_x) - 1.0) * 0.5),
                                 float(first_y) + ((float(covered_y) - 1.0) * 0.5));
    const int2 dims = int2(image.x, image.y);
    uint open_rays = 0u;
    for (int ray = 0; ray < SKY_RAYS; ++ray)
    {
        const float side = float(ray) - 2.0;
        const float angle = abs(side) * (PI / 8.0);
        float sine = sin(angle);
        float cosine = cos(angle);
        if (ray == 0 || ray == 4)
        {
            sine = 0.7071067811865475;
            cosine = sine;
        }

        const float sign_x = side < 0.0 ? -1.0 : (side > 0.0 ? 1.0 : 0.0);
        const float2 direction = float2(sign_x * sine, -cosine);
        const float2 step_span = direction * float(SKY_STEP);
        const float2 entry = centre + (direction * 1.0e-3);
        const bool started_in_land = touches_caster(entry, image, dims);
        bool in_start_land = started_in_land;
        bool sees_sky = true;
        bool left_picture = false;
        float2 from = centre;
        for (int step = 1; step <= SKY_STEPS; ++step)
        {
            const float2 at = from + step_span;
            if (segment_blocks(from, step_span, image, dims, in_start_land))
            {
                sees_sky = false;
                break;
            }

            if (!in_picture(at, image))
            {
                left_picture = true;
                break;
            }

            from = at;
        }

        if (started_in_land && in_start_land && !left_picture)
        {
            sees_sky = false;
        }

        if (sees_sky)
        {
            ++open_rays;
        }
    }

    return uint4(open_rays, 0u, 0u, 255u);
}
