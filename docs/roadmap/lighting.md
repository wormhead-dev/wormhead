# Lighting

A graphics effect from the [roadmap](../roadmap.md), built on the
[effects pipeline](effects-pipeline.md). Its fixed ambient light and its
explosion flashes and fire glows are built as the Low lighting level, with
[global lighting](global-lighting.md) built as High to replace Low. The
[light from the theme](theme-light.md) and the [land shading](land-shading.md)'s
soft shadows still build on it and are to come.

## What the player sees

At Low the world takes a dusky ambient light. Explosions light up what is
around them for a moment, and burning fires glow and flicker on the land and
the worms near them. At High the radiance cascades trace the same lights
through the world and shade caves, overhangs and pits. The HUD and the team
panel are never lit or darkened. In-world names and labels take no ordinary
lighting, but High's sky enclosure dims them with the world around them.

## How it works

- **The light on a pixel.** Each channel of a world pixel (back, land, object,
  water, and water that takes the drop shadow) is multiplied by its light, in
  256ths. 256 leaves the pixel as the original draws it. The light is the
  ambient level plus what the frame's lights give at that pixel, held to
  `most` (288 by default, limited to 256..1024). Nothing off the world is lit.
- **The ambient light** defaults to `(208, 208, 224)` and is never under
  128/256, so no worm, mine or edge of land goes black. A theme's sky will
  set it when the light from the theme is built.
- **The background** (sky and scenery) takes only part of the lights (96/256
  by default), as it is far behind the land.
- **A light** has a centre, a radius, a colour and a strength. Its share at
  distance `d` is worked out in whole numbers: `fall = ((r² − d²) * 256) / r²`
  truncated, then `fall² / 256` truncated, so it reaches 256 at the centre and
  falls to nothing at the radius.
- **Where lights come from.** The match view keeps them render-only:
  - **Explosions:** a flash at each one, whatever the detail level. Its
    radius grows with the blast's strength (3 pixels a point, 32 to 400
    pixels), fading evenly over 12 steps.
  - **Fires:** a glow at each fire, following the fire's drawn place at the
    frame's between-steps fraction (its speed, wind or gravity and jitter),
    radius 40 pixels, strength 80 plus a flicker of 0..48 picked from the
    fire's id and the steps seen since the start or reload, so a replay lights
    the same way every time. The default cap and fire strength keep overlapping
    fires on pale land from clipping most of the area to white.
  - A frame takes up to 4096 lights: the first that reach the view, once
    those whose light misses the view are left out.
- **Light records and tiles.** The lights travel to the shader in a storage
  buffer, 16 bytes each, with a 64-by-64 pixel tile list built on the host
  each frame: a pixel reads only the lights whose radius reaches its tile,
  so distant lights cost it nothing. The sum keeps two 32-bit words a
  channel so thousands of lights cannot overflow it.
- **Zoom.** Lights are placed on the match's picture through the frame's
  camera, so they zoom and shake with the world.
- **Fade.** The palette's fade darkens the lit world; the lights themselves
  keep their places and strengths.

## Settings

`game::MatchLook::lighting` starts at `LightingLevel::LOW`. Settings > Match
has one Lighting row, stepped Off, Low or High and cycling Off to Low to High
to Off; it says "Needs an SDL renderer" when the CPU renderer is chosen. Off
draws the world unlit, Low the ordinary lighting described above and High the
radiance cascades. The file keeps the old switches `match.lighting` and
`match.global_illumination` normalized to the level: Low saves lighting true
and global illumination false, High both true, and Off both false. Loading
turns global illumination true into High even when lighting was false, and
otherwise lighting true into Low. A missing or bad value falls back to Low.

## Rules it keeps

- View only. The lights come from what the match view already reads. They
  add no draw record and change no index.
- Off: the picture is unchanged. GPU only (rule 8).
- The CPU renderer never runs it; it draws WA.exe's picture pixel for pixel.

## Tests

- The lights' source (`light_sources_tests.cc`): explosion flashes and their
  fading, fire flicker and its determinism, a fire light following its drawn
  place between steps, the radius limits, and the reload resetting flashes
  and the step count.
- The CPU specification (`lighting_tests.cc`): the light's fall-off at its
  centre, edge and radius limits, the ambient floor, the light cap, and
  which layers it touches.
- Device tests (`presenter_tests.cc`): random scenes with many lights and
  settings past their limits, lighting across 64-pixel tile boundaries, a
  sum that would wrap a 32-bit accumulator, lighting off, and a clear
  presenter ignoring the inputs, compared byte for byte with `resolved()`.

## Costs

The host builds the light tile lists and uploads the light storage buffer
each frame. Each world pixel loops only over the lights in its tile. On the
development machine's Direct3D 12 GPU at 1920x1080 with spread fire-radius
lights, the resolve pass took about 0.18 ms with no lights, 0.27 ms with 32,
0.35 ms with 1024 and 1.0 ms with 4096; without tiles those counts were
0.62 ms, 6.4 ms and 25 ms. Worst cases with many large-radius lights still
scale with how many lights overlap a tile. The theme's light and global
lighting add their own costs when built.
