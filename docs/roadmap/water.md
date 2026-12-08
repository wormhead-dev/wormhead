# Water

A planned graphics effect from the [roadmap](../roadmap.md), built on
the [effects pipeline](effects-pipeline.md).

## What the original draws

The land is drawn only down to the water line. Below the surface, the water
is a few rows of waves and then one flat fill, drawn over everything under
it. So under the water there is no land to see. What can be there is a
worm, a mine or a barrel that has sunk but is still drawn below the waves'
front strip.

## What the player sees

- **The waves' edges shimmer.** Each row of the waves moves a pixel either
  way, and the movement travels down the water as the frames go by.
- **A sunk worm, mine or barrel wobbles** the same way and takes the water's
  tint.
- The flat fill below the waves shows no change: a sway of flat colour is
  invisible.

## How it works

- **Which pixels are under the water.** A pixel is under water when its row
  is at or below the water's level, which the effect inputs already carry,
  and its layer is water or object. No extra plane is needed. This needs the
  pipeline's fixed layer marks, so that the nearest rows of waves count as
  water.
- **The sway.** In the resolve pass, an under-water pixel shows the
  under-water pixel `shift(row, tick)` pixels to its side. `shift` is a
  triangle wave from `-amplitude` to `+amplitude`. Its phase is
  `row * 256 / wavelength + tick * 256 / period` in wrapping 32-bit
  unsigned arithmetic, so it is exact on every GPU.
- **The tint.** Object pixels under the water move `strength` 256ths of the
  way toward the water's colour. That colour is taken from the water's
  palette bank, so each theme's water tints with its own colour.
- **Proposed defaults:**
  - amplitude 1 pixel;
  - a wave of 24 rows;
  - 100 ticks for a wave to pass;
  - a tint of 96/256.

  The tick is the display's, 50 a second, not the monitor's frame (a
  144 Hz screen would otherwise sway three times as fast). A paused replay
  still sways, and a replay sways the same way each time it is played from
  the start.

## Rules it keeps

- View only. Nothing reads the simulation beyond what the frame already
  draws.
- Off: the picture is unchanged.
- GPU only (rule 8).

## Tests

- CPU specification:
  - the wave at its limits and past the 32-bit wrap;
  - pixels at the picture's edges (a shift never reads outside the
    picture);
  - the row test against the water's level;
  - rain and the HUD over the water staying still.
- Device tests: random scenes with random waves, tints and ticks, compared
  byte for byte.
- On a real match, check the frames where a worm drowns. The waves' edges
  and the sinking worm change, and the land above the water does not.

## Size

Estimate: about 350 lines of code and 150 of tests, plus the regenerated
shaders.

## Open questions

- Should more water effects join the shimmer and the tint, or replace
  them? For example the water darkening with depth, or light from above
  falling into it in soft bands.
- Should the sway follow the match's wind? The proposal is no: the
  water's own art doesn't, and the sway would then change with each turn.
- Should the detail level (Insert) turn the sway off at its lowest
  settings, as the original drops water rows there?
