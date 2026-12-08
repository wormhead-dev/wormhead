// SPDX-License-Identifier: GPL-3.0-or-later
// The ops (wh-renderer-gpu's ops.hh) drawn into an R8_UINT target of WA.exe's
// palette indices, as its op raster draws them on the CPU: fills, the pixels
// of a run, blits and dithers. Positions arrive as whole target pixels, a
// picture is read as bytes at the offsets the CPU reads, each index is a
// whole number from start to end, and a pixel left as it was is a discard.
// Beside each index an op writes the layer it draws (layers.hh), and a
// caster's pipeline also marks the pixel as cast, in two more targets.
//
// Bindings follow SDL_CreateGPUShader's layout: a vertex shader's storage
// buffers in (t, space0) and its uniforms in (b, space1); a fragment
// shader's storage textures, then its storage buffers, in (t, space2) and
// its uniforms in (b, space3). For SPIR-V the spaces are the descriptor
// sets.

// The quad drawn: an area of the target, or one pixel of a run.
cbuffer Quad : register(b0, space1)
{
    int4 area;    // left, top, right, bottom
    int4 target;  // width, height, the run's first pixel, the layer the op draws
};

// The frame's pixels, every run's one after another: x, y, index, 0.
[[vk::binding(0, 0)]] StructuredBuffer<int4> pixels : register(t0, space0);

// A quad's pixel: where it lies. A stage reads only what the one before
// it wrote, in the same registers on D3D12, so the presenter's quads, the
// ops' quads and the pixels of a run each have their own.
struct Placed
{
    float4 position : SV_Position;
};

// An op's quad's pixel: where it lies and the layer it draws.
struct Layered
{
    float4 position : SV_Position;
    nointerpolation uint layer : TEXCOORD1;
};

// A run's pixel: where it lies and its index.
struct Fragment
{
    float4 position : SV_Position;
    nointerpolation uint index : TEXCOORD0;
    nointerpolation uint layer : TEXCOORD1;
};

// What an op writes into a pixel: its index, the layer it draws, and that
// it was cast, which only a caster's pipeline keeps.
struct Written
{
    uint index : SV_Target0;
    uint layer : SV_Target1;
    uint cast : SV_Target2;
};

Written written(uint index, uint layer)
{
    Written made;
    made.index = index;
    made.layer = layer;
    made.cast = 1u;
    return made;
}

// The two triangles' corners: bit 0 picks the right edge, bit 1 the bottom.
static const uint CORNERS[6] = {0, 1, 2, 2, 1, 3};

// A target pixel's corner in clip space.
float4 corner(int x, int y)
{
    return float4((2.0 * x / target.x) - 1.0, 1.0 - (2.0 * y / target.y), 0.0, 1.0);
}

// The quad over an area.
Placed quad_vs(uint vertex : SV_VertexID)
{
    const uint at = CORNERS[vertex];
    Placed made;
    made.position = corner((at & 1u) != 0 ? area.z : area.x, (at & 2u) != 0 ? area.w : area.y);
    return made;
}

// An op's quad over its area.
Layered op_quad_vs(uint vertex : SV_VertexID)
{
    const uint at = CORNERS[vertex];
    Layered made;
    made.position = corner((at & 1u) != 0 ? area.z : area.x, (at & 2u) != 0 ? area.w : area.y);
    made.layer = uint(target.w);
    return made;
}

// One instance per pixel of the run.
Fragment pixel_vs(uint vertex : SV_VertexID, uint instance : SV_InstanceID)
{
    const int4 pixel = pixels[target.z + int(instance)];
    const uint at = CORNERS[vertex];
    Fragment made;
    made.position = corner(pixel.x + int(at & 1u), pixel.y + int((at >> 1) & 1u));
    made.index = uint(pixel.z);
    made.layer = uint(target.w);
    return made;
}

// A fill's index.
cbuffer Fill : register(b0, space3)
{
    uint4 fill;  // index, 0, 0, 0
};

Written fill_ps(Layered placed)
{
    return written(fill.x, placed.layer);
}

Written pixel_ps(Fragment fragment)
{
    return written(fragment.index, fragment.layer);
}

// A blit, or a dither (ops.hh's Blit and Dither), over the quad of its area.
// The rules are BlitRule's, in its order, then the dither.
static const int RULE_COPY = 0;
static const int RULE_KEYED = 1;
static const int RULE_GROUPED = 2;
static const int RULE_OVER_OPAQUE = 3;
static const int RULE_OVER_BACKGROUND = 4;
static const int RULE_CLEAR = 5;
static const int RULE_DITHER = 6;

cbuffer Blit : register(b0, space3)
{
    int4 place;    // the area's left, top, columns and rows
    int4 reading;  // origin x, origin y, the axes (bits 0 and 1: x's from_rows and backward, 2 and 3: y's), rule
    int4 picture;  // stride, width, height, bytes
    int4 limits;   // pixels written, columns blended in groups, whether a table blends, the dither's parity
};

// What the target held under the blit, a copy made before it, read as a
// storage texture: D3D12 cannot sample R8_UINT. SDL binds a read-only
// storage texture as a sampled image on Vulkan, which is what DXC makes a
// Texture2D.
[[vk::binding(0, 2)]] Texture2D<uint> under : register(t0, space2);

// The picture's bytes and the blend table's (the index drawn over d from s
// at d * 256 + s), each padded with 0s to whole words.
[[vk::binding(1, 2)]] ByteAddressBuffer bytes : register(t1, space2);
[[vk::binding(2, 2)]] ByteAddressBuffer table : register(t2, space2);

uint picture_byte(uint offset)
{
    return (bytes.Load(offset & ~3u) >> ((offset & 3u) * 8u)) & 0xFFu;
}

uint table_byte(uint offset)
{
    return (table.Load(offset & ~3u) >> ((offset & 3u) * 8u)) & 0xFFu;
}

// The area's column i or row j, counted from its end when backward.
int step(uint axis, int i, int j)
{
    const bool from_rows = (axis & 1u) != 0;
    const int count = from_rows ? place.w : place.z;
    const int index = from_rows ? j : i;
    return (axis & 2u) != 0 ? count - 1 - index : index;
}

// The picture's byte the area's (i, j) shows, at y * stride + x: 32-bit
// arithmetic wraps as the CPU's does, and the recorder has kept the offset
// inside the bytes.
uint read(int i, int j)
{
    const uint axes = uint(reading.z);
    const uint x = uint(reading.x) + uint(step(axes, i, j));
    const uint y = uint(reading.y) + uint(step(axes >> 2, i, j));
    return picture_byte((y * uint(picture.x)) + x);
}

// The index drawn over the target's pixel at (x, y).
uint blended(int x, int y, uint pixel)
{
    return limits.z != 0 ? table_byte((under[uint2(x, y)] * 256u) + pixel) : pixel;
}

uint dithered(int x, int y, int i, int j)
{
    const int source_x = int(uint(reading.x) + uint(i));
    const int source_y = int(uint(reading.y) + uint(j));
    if (((uint(x) ^ uint(y) ^ uint(limits.w)) & 1u) == 0 || source_x < 0 || source_x >= picture.y || source_y < 0 ||
        source_y >= picture.z) {
        discard;
    }

    // Inside the width and height but past the bytes reads 0.
    const uint offset = (uint(source_y) * uint(picture.x)) + uint(source_x);
    const uint pixel = offset < uint(picture.w) ? picture_byte(offset) : 0u;
    if (pixel == 0) {
        discard;
    }

    return pixel;
}

uint blit_index(Layered placed)
{
    const int x = int(placed.position.x);
    const int y = int(placed.position.y);
    const int i = x - place.x;
    const int j = y - place.y;
    const int rule = reading.w;
    if (rule == RULE_DITHER) {
        return dithered(x, y, i, j);
    }

    // The pixels the blit wrote before it read past its picture.
    if ((uint(j) * uint(place.z)) + uint(i) >= uint(limits.x)) {
        discard;
    }

    const uint pixel = read(i, j);
    if (rule == RULE_COPY) {
        return pixel;
    }

    if (i < limits.y) {
        // A group blends whole, its 0s too, unless all four are 0.
        const int first = i - (i % 4);
        if ((read(first, j) | read(first + 1, j) | read(first + 2, j) | read(first + 3, j)) == 0) {
            discard;
        }

        return blended(x, y, pixel);
    }

    // Every other rule leaves the pixel under a 0 as it is. The columns after
    // a grouped blit's last whole group are keyed.
    if (pixel == 0) {
        discard;
    }

    if (rule == RULE_KEYED || rule == RULE_GROUPED) {
        return blended(x, y, pixel);
    }

    if (rule == RULE_OVER_OPAQUE) {
        if (under[uint2(x, y)] == 0) {
            discard;
        }

        return pixel;
    }

    if (rule == RULE_OVER_BACKGROUND) {
        if (under[uint2(x, y)] != 0) {
            discard;
        }

        return pixel;
    }

    return 0u;  // RULE_CLEAR
}

Written blit_ps(Layered placed)
{
    return written(blit_index(placed), placed.layer);
}
