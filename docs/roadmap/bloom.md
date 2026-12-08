# Bloom

A planned graphics effect from the [roadmap](../roadmap.md), built on
the [effects pipeline](effects-pipeline.md). When [lighting](lighting.md)
and [particles](particles.md) are on, it glows over their lights and embers
too.

## What the player sees

The brightest things in the world glow softly over what is around them:

- an explosion's flash;
- fires and embers;
- anything the lighting lights past full white.

The pixel art under the glow stays sharp; only the glow is soft. Names, the
team panel and the HUD neither glow nor take the glow.

## How it works

It runs last, after every other effect, in three steps:

1. **Bright part.** For each world pixel, the part brighter than a
   threshold (luma over 200 proposed) is summed into a grid of 4-pixel
   cells.
2. **Blur.** The grid is blurred with a tent filter, 3 cells each way,
   first along the rows, then down the columns. The two passes ping-pong
   between two small textures.
3. **Add back.** Each world pixel adds the grid's glow, sampled between the
   cells' centres, and is capped at full white.

Everything is in integers, so the GPU result equals the CPU specification
exactly. The grid is a sixteenth of the picture's pixels, so the cost is
small at any screen size.

## Rules it keeps

- View only. Off: the picture is unchanged. GPU only (rule 8).
- Only the world's layers glow or take glow.

## Tests

- The CPU specification:
  - the threshold;
  - the blur's weights at the grid's edges;
  - pixels between cell centres;
  - the white cap;
  - layers that must not glow.
- Device tests: random scenes, every setting past its limits, with the
  other effects on, compared byte for byte.

## Size

Estimate: about 500 lines of code and 250 of tests, plus two small shaders
(the bright part and the blur).

## Open questions

- Is one strength enough, or does it need a slider? The proposal is one
  switch with a fixed look, kept subtle.
