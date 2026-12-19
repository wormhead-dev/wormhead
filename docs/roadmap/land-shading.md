# Land shading

A planned graphics effect from the [roadmap](../roadmap.md), built on
the [effects pipeline](effects-pipeline.md). Its soft shadows also need the
[lighting](lighting.md).

## What the player sees

Three effects on the land:

- **A bevel.** A few pixels around the edge of the land are lit where they
  face the sun (up and to the left by default) and darker where they face
  away, like a rounded edge.
- **Ambient occlusion.** The sky right beside the land is a little darker.
- **Soft shadows** (with lighting on). Land between a light and a pixel holds
  the light back, with a soft edge. An explosion behind a hill lights the
  near side, not the far side.

## How it works

- **A distance field of the land.** For each pixel of the land's art, it
  holds the distance to the land's edge in 16ths of a pixel, up to a reach
  (16 pixels proposed). The value is positive inside the land and negative
  outside. It is exact: the integer square root of the squared distance to
  the nearest pixel of the other kind.
- **Kept up to date as the land changes.** The display already restores the
  land a rectangle at a time when craters are cut. The field is updated
  over each restored rectangle grown by the reach. Nothing outside it can
  change, so an update always equals a rebuild. The field lives on the CPU
  beside the land and is uploaded with it.
- **The bevel.** A land pixel less than `bevel` pixels (5 proposed) inside
  the edge is tilted by the field's slope toward or away from the sun. Its
  light goes up or down by at most `bevel_strength` (80/256 proposed),
  most at the edge.
- **The occlusion.** A background pixel within `occlusion` pixels (10
  proposed) of the land darkens, by up to 96/256 at the edge.
- **The soft shadows.** For each light, the field is sampled at points
  along the line from the pixel to the light. The closest the line passes
  to the land, against the distance walked, gives a soft penumbra. The
  light is cut by that share. A sample sees land only within the field's
  reach, so samples are never more than twice the reach apart (32 pixels).
  The count grows with the distance: 13 samples for the largest light, 400
  pixels away. With fewer, a girder between two samples would let the
  light through.
- **Placement.** The field is placed where the landscape is drawn, and
  clipped where the land is cut at the water's level.

## Costs

- **Worst case:** with soft shadows, each world pixel reads the field up to
  13 times for each light whose tile reaches it, in a frame of up to 4096
  lights: many reads a pixel at 1080p and four times that at 4K, so this
  must be bounded by tile culling or a coarser pass. That is the most
  expensive effect on the roadmap.
- **Target and first step:** as for [lighting](lighting.md), a frame time
  on a named class of GPU, and a measured prototype of the worst case
  before the rest. If it misses, the shadows can be worked out on a coarser
  grid and spread, or only for the strongest few lights.
- **Memory:** the field costs 2 bytes a pixel of the land. A standard map
  of 1920 by 696 costs about 2.7 MB. The largest map the app accepts has
  268 million pixels, which would be 512 MB of field. And a map may be
  32,504 pixels wide, past the largest texture most GPUs take; the land
  itself is held in cells for that reason.

## Rules it keeps

- View only. The field is built from the land's art, which the renderer
  already holds. It never reads or writes the simulation's land mask.
- Off: the picture is unchanged. GPU only (rule 8).

## Tests

- The field: exact distances on small shapes, the reach's limit, and an
  update after random edits equal to a full rebuild (many random runs).
- The CPU specification: the bevel toward and away from the sun, the
  occlusion's fall-off, and shadows with lights behind, in front of and
  inside the land.
- Device tests: random scenes with the land changing between frames,
  compared byte for byte.

## Size

Estimate: about 800 lines of code and 500 of tests.

## Open questions

- Should the sun's direction come from the theme (the sky's gradient) or
  stay fixed? Fixed is simpler.
- Big custom maps: is the field tiled in cells like the land, kept only
  for the cells near the camera, or is shading switched off above a map
  size? Tiling is the most work; switching off is the simplest.
