// SPDX-License-Identifier: GPL-3.0-or-later
// The radiance cascades' sky visibility grid: on 8-pixel cells over the
// picture, five rays leave each cell's centre towards the sky (straight up
// and up to 45 degrees either side), stepping 4 pixels up to 256. A ray that
// leaves the land it started in and meets a caster again sees no sky. The
// cell writes how many of its five rays reach open sky, 0..5.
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

uint4 rc_sky_ps(Placed placed) : SV_Target0
{
    const int2 cell_index = int2(int(placed.position.x), int(placed.position.y));
    if (cell_index.x >= grid.x || cell_index.y >= grid.y)
    {
        return uint4(0u, 0u, 0u, 255u);
    }

    const int side = max(grid.z, 1);
    const float2 centre = float2((float(cell_index.x * side) + ((float(side) - 1.0) * 0.5)),
                                 (float(cell_index.y * side) + ((float(side) - 1.0) * 0.5)));
    const int2 dims = int2(image.x, image.y);
    const bool started_in_land = touches_caster(centre, image, dims);
    uint open_rays = 0u;
    for (int ray = 0; ray < SKY_RAYS; ++ray)
    {
        const float angle = (float(ray) - 2.0) * (PI / 8.0);
        const float2 direction = float2(sin(angle), -cos(angle));
        bool in_start_land = started_in_land;
        bool sees_sky = true;
        bool left_picture = false;
        for (int step = 1; step <= SKY_STEPS; ++step)
        {
            const float2 at = centre + (direction * float(step * SKY_STEP));
            if (!in_picture(at, image))
            {
                left_picture = true;
                break;
            }

            const bool cast = touches_caster(at, image, dims);
            if (in_start_land)
            {
                if (!cast)
                {
                    in_start_land = false;
                }
            }
            else if (cast)
            {
                sees_sky = false;
                break;
            }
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
