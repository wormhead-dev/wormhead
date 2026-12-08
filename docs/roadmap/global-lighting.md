# Global lighting

A planned graphics effect from the [roadmap](../roadmap.md), built on
the [lighting](lighting.md). With the [land shading](land-shading.md) on, the
bounce also uses its distance field, for the lights' shadows.

## What the player sees

Two kinds of light:

- **The sky's light.** Caves, overhangs and pits with a roof get less of the
  sky's light than open ground, so a worm in a tunnel sits in shade.
- **Bounced light.** The lights' light, coloured by what it falls on,
  spills onto what is around it. A blast near brown earth lights its
  surroundings a warm brown, and a fire on grass casts a little green.

## How it works

- **The sky's light.** On a grid of 8-pixel cells over the land, count the
  share of five rays (straight up, and up to 45 degrees to each side) that
  reach open sky from the cell's centre. Each ray steps 4 pixels at a time,
  up to 256 pixels. A ray that leaves the land the cell is in and meets
  land again sees no sky. The grid is blurred 2 cells each way.
- **Dimming by the sky's light.** Land and object pixels lose ambient light
  by how little sky their cell sees: up to 48/256, never below the ambient
  floor. The background is far behind the land and the water is open, so
  both keep the full ambient light.
- **Kept up to date as the land changes.** Rays look up, so a crater
  changes only the cells below it and to its sides within the rays' reach.
  The grid is updated once per frame over the union of the restored
  rectangles. An update always equals a rebuild.
- **The bounce.** Before the resolve pass, an 8-pixel grid takes the mean
  colour of its land, objects and water, times the light the lights give
  its centre. With land shading on, that light is read through the land's
  distance field, so a cell in a light's shadow bounces nothing. The grid
  is blurred 4 cells each way. The resolve pass then adds it to each world
  pixel's light.

## Rules it keeps

- View only. Off: the picture is unchanged. GPU only (rule 8).
- Brightness: with every lighting effect on, a match is about 90% as
  bright as the original.

## Tests

- The sky grid:
  - open ground, a cave, an overhang and a pit;
  - the rays' reach;
  - an update after random craters equal to a rebuild.
- The bounce grid: the colour taken from the land under a light, and the
  blur's edges.
- Device tests: random scenes with the land and its sky changing between
  frames, with shading, water and bloom on, compared byte for byte.
- On real maps: the mean brightness of day, dusk and night maps against the
  original's, with every effect on.

## Size

Estimate: about 600 lines of code and 450 of tests.

## Open questions

- Should global lighting turn on plain lighting by itself, or should
  Settings show it only when lighting is on? The proposal: it needs
  lighting, so its row is shown under lighting's.
