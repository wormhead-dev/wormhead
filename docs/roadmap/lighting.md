# Lighting

A graphics effect from the [roadmap](../roadmap.md), built on the
[effects pipeline](effects-pipeline.md). Its fixed ambient light and its
explosion flashes and fire glows are built. The [light from the
theme](theme-light.md), the [global lighting](global-lighting.md) and the
[land shading](land-shading.md)'s soft shadows still build on it and are to
come.

## What the player sees

The world takes a dusky ambient light. Explosions light up what is around
them for a moment, and burning fires glow and flicker on the land and the
worms near them. The HUD, the worms' names and health, and the team panel are
never lit or darkened.

## How it works

- **The light on a pixel.** Each channel of a world pixel (back, land, object,
  water, and water that takes the drop shadow) is multiplied by its light, in
  256ths. 256 leaves the pixel as the original draws it. The light is the
  ambient level plus what the frame's lights give at that pixel, held to
  `most` (448 by default, limited to 256..1024). Nothing off the world is lit.
- **The ambient light** defaults to `(208, 208, 224)` and is never under
  128/256, so no worm, mine or edge of land goes black. A theme's sky will
  set it when the light from the theme is built.
- **The background** (sky and scenery) takes only part of the lights (96/256
  by default), as it is far behind the land.
- **A light** has a centre, a radius, a colour and a strength. Its share at
  distance `d` is `((r² − d²) / r²)²` in 256ths, whole numbers throughout.
- **Where lights come from.** The match view keeps them render-only:
  - **Explosions:** a flash at each one, whatever the detail level. Its
    radius grows with the blast's strength (3 pixels a point, 32 to 400
    pixels), fading evenly over 12 steps.
  - **Fires:** a glow at each fire, radius 40 pixels, strength 144 plus a
    flicker of 0..64 picked from the fire's id and the steps seen, so a
    replay lights the same way every time.
  - A frame takes up to 32 lights, the first ones.
- **Zoom.** Lights are placed on the match's picture through the frame's
  camera, so they zoom and shake with the world.

## Settings

`game::MatchLook::lighting` starts on. Settings > Match has the Lighting
switch under the Effects row; it and the row say "Needs an SDL renderer" when
the CPU renderer is chosen. The file keeps it as `match.lighting`. A missing
or bad value falls back to on.

## Rules it keeps

- View only. The lights come from what the match view already reads. They
  add no draw record and change no index.
- Off: the picture is unchanged. GPU only (rule 8).
- The CPU renderer never runs it; it draws WA.exe's picture pixel for pixel.

## Tests

- The lights' source (`light_sources_tests.cc`): explosion flashes and their
  fading, fire flicker and its determinism, the radius limits, and the
  reload.
- The CPU specification (`lighting_tests.cc`): the light's fall-off at its
  centre, edge and radius limits, the ambient floor, the light cap, and
  which layers it touches.
- Device tests (`presenter_tests.cc`): random scenes with more than 32
  lights and settings past their limits, compared byte for byte with
  `resolved()`.

## Costs

Each world pixel loops over up to 32 lights. In the resolve pass this is
cheap compared with the draw ops at the match's size. The theme's light and
global lighting add their own costs when built.
