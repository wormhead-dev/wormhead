# Lighting

A planned graphics effect from the [roadmap](../roadmap.md), built on
the [effects pipeline](effects-pipeline.md) together with the
[light from the theme](theme-light.md), which gives it its ambient level.
The [global lighting](global-lighting.md) and the
[land shading](land-shading.md)'s soft shadows build on it.

## What the player sees

The world takes the light of its own sky: on a clear day almost exactly as
the original draws it, at night a little dimmer and bluer, at dusk warmer.
Explosions light up what is around them for a moment, and burning fires
glow and flicker on the land and the worms near them. The HUD, the worms'
names and health, and the team panel are never lit or darkened.

## How it works

- **The light on a pixel.** Each channel of a world pixel (layer back, land,
  object or water) is multiplied by its light, in 256ths. 256 leaves the
  pixel as the original draws it. The light is the ambient level plus what
  the frame's lights give at that pixel, capped (448/256 proposed).
- **The ambient light** comes from the theme's sky
  ([theme-light.md](theme-light.md)). It is never under 128/256, so no
  worm, mine or edge of land goes black.
- **The background** (sky and scenery) takes only part of the point lights
  (96/256 proposed), as it is far behind the land.
- **A light** has a centre, a radius, a colour and a strength. Its share at
  distance `d` is `((r² − d²) / r²)²` in 256ths. That is bright in the
  middle and soft at the edge, with no square root.
- **Where lights come from.** The match view gets a render-only part that
  reads the match:
  - **Explosions:** a flash at each one, whatever the detail level. Its
    radius grows with the blast's strength (3 pixels a point, 32 to 400
    pixels), fading over about 12 steps.
  - **Fires:** a glow with a flicker made from the fire and the steps seen,
    so a replay lights the same way each time. Flames close together are
    merged into one light, so a napalm strike's many flames make a few
    strong lights, not more than the cap.
  - **Later:** muzzle flashes, the Holy Hand Grenade, and blinking mine
    lights at night.
- **The cap.** A frame takes up to 32 lights, the strongest ones, not the
  first ones. Then which lights show doesn't jump about as flames die.
- **Zoom.** Lights are placed on the match's picture through the frame's
  camera, so they zoom and shake with the world.

## Rules it keeps

- View only. The lights come from what the match view already reads. They
  add no draw record and change no index.
- Off: the picture is unchanged. GPU only (rule 8).
- Fog of war: a light outside the viewer's sight is not drawn
  ([fog-of-war.md](fog-of-war.md)).

## Costs

- **Worst case:** each world pixel loops over up to 32 lights. At 1080p that
  is about 66 million light terms a frame; at 4K, four times that. With the
  land shading's soft shadows, each light term also reads the land's field
  about a dozen times (see [land-shading.md](land-shading.md)).
- **Target:** to be set before building, as a frame time on a named class of
  GPU at 1080p and at 4K. For example: under 2 ms on a mid-range card from
  five years ago at 1080p, with 32 lights on screen.
- **First step:** a measured prototype of the worst case, before the rest
  of the item. If it misses the target, the options are fewer lights, lights
  drawn on a coarser grid, or this effect leaving the byte-for-byte rule
  ([effects-pipeline.md](effects-pipeline.md)).

## Tests

- The lights' source: lights from explosion and fire events, their fading,
  merged flames, the cap keeping the strongest, and the same lights from the
  same replay twice.
- The CPU specification: the light's fall-off at its centre, edge and
  radius limits, the cap, the ambient floor, and which layers it touches.
- Device tests: random scenes with up to 32 random lights, compared byte for
  byte.

## Size

Estimate: about 900 lines of code and 500 of tests, half of it in the match
view. The theme's light adds about 150 and 60.

## Open questions

- Should frames stay about 90% as bright as the original's with lighting,
  shading and the sky's light all on?
- Is lighting one switch, or a level (off, light, full)?
