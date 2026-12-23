# Bloom

A graphics effect from the [roadmap](../roadmap.md), built on the
[effects pipeline](effects-pipeline.md). It is built. When
[lighting](lighting.md) and [particles](particles.md) are on, it glows
over their lights and embers too.

## What the player sees

The brightest things in the world glow softly over what is around them:

- an explosion's flash;
- fires and embers;
- anything the lighting lights past full white.

The pixel art under the glow stays sharp; only the glow is soft. Names, the
team panel and the HUD neither glow nor take the glow.

## How it works

It runs last, after every other effect, in three steps over the resolved
game image (`R16G16B16A16_UINT`, so values stay whole):

1. **Bright part.** Each world pixel's luma is
   `(77 red + 150 green + 29 blue) / 256`. If it is over the threshold
   (200 out of the box), each channel contributes
   `channel * (luma - threshold) / (255 - threshold)`
   (whole numbers) to the
   cell of the grid it lies in. A cell's colour is the sum of its pixels over
   the cell's area, so the last cells of a picture may be partly covered.
   The grid has 4-pixel cells by default.
2. **Blur.** The grid is blurred with a tent filter, 3 cells each way by
   default: `radius + 1 - steps away` for each cell around it, over
   `(radius + 1)^2`, the cells past the grid's edge none. It runs first along
   the rows, then down the columns, through two small `R32G32B32A32_UINT`
   textures that ping-pong. The 32-bit channels keep the bright sums from
   overflowing.
3. **Add back.** Each world pixel adds the blurred glow sampled between the
   cells' centres (in 256ths), `min(255, channel + glow * strength / 256)`,
   224/256 by default. Pixels outside the world's layers are copied as they
   were.

Everything is in integers, so the GPU result equals the CPU specification
exactly. The settings have fixed limits: threshold 0..254, cell 1..16, radius
0..16, strength 0..512. The defaults are one fixed, subtle look under the
Bloom switch.

## Settings

`game::MatchLook::bloom` starts on. Settings > Match has an "Effects" row
(Off, Some, All) with one Lighting row (Off, Low or High), and the Particles
and Bloom switches underneath. The row shows Some when only some of them are
on, counting both Low and High lighting as on; High replaces Low when chosen.
The rows say "Needs an SDL renderer" when the CPU renderer is chosen. The file
keeps it as `match.bloom`. A missing or bad value falls back to on.

## Rules it keeps

- View only. Off: the picture is unchanged. GPU only (rule 8); the CPU
  renderer draws a match as WA.exe does, with no bloom.
- Only the world's layers (back, land, object, water, and water that takes
  the drop shadow) glow or take the glow; readable marks, front and HUD
  pixels do neither.
- `wh-renderer-gpu` holds the CPU specification (`bloom_source()`,
  `blurred()`, `grid_at()`, `bloom()` and `resolved()`) that the passes equal
  byte for byte.

## Tests

- The CPU specification (`bloom_tests.cc`):
  - grid cell counts, cell-centre lookup and the blur's tent weights at the
    grid's edges;
  - threshold, partial cells, negative and past-limit settings;
  - the add-back white cap and the layers that must not glow;
  - the bloom's place after the drop shadow, lighting and particles in `resolved()`.
- Device tests (`presenter_tests.cc`): random scenes, every setting past
  its limits, both screen formats, with and without the other effects,
  compared byte for byte with `resolved()` on every driver; and fitting the
  image and grid again when the target changes size. `world_picture_tests.cc`
  checks the world picture's bloom wiring.
- The shader linkage test covers `bloom_source_ps`, `blur_ps` and `bloom_ps`.

## Size

The effect is the CPU specification in `wh-renderer-gpu`'s `bloom.hh` and
`bloom.cc`, its three small shaders and passes in `wh-app-gpu`, and the
Settings rows and plumbing.
