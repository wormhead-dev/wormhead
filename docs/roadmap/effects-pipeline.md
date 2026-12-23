# Effects pipeline

The first of the graphics items on the [roadmap](../roadmap.md): the
others are built on it. It is built, with [lighting](lighting.md),
[particles](particles.md), [bloom](bloom.md) and [global
lighting](global-lighting.md); the other effects are still to build.

## What the player sees

With every effect off, nothing new: the match looks just as Worms Armageddon
does. With lighting at Low and particles on, the world takes a dusky ambient
light, explosions flash and fires glow, and glowing embers and splashes are
drawn softly. With bloom on, the brightest parts glow over what is around
them. With lighting at High, the radiance cascades replace Low: the sky
lights open ground while caves, overhangs and pits fall into shade.
The pipeline adds a place in the GPU path where each graphics effect
can work on full colours, knowing what each pixel shows.

## How it works

The GPU renderer (`wh-app-gpu`'s `GPURenderer`) draws a frame's ops into an
`R8_UINT` target of palette indices. Beside it, it keeps two more `R8_UINT`
planes:

- the layer that last drew each pixel (`wh/renderer/gpu/layers.hh`'s
  `Layer`: back, land, object, water, water that still takes the shadow,
  readable marks that still cast the shadow, front, HUD);
- whether the land, a thing in the world or a readable mark drew it this
  frame.

The layer marks are made right for the effects. Front waves are water for
effects and do not take the drop shadow; the waves and band behind the land
are water for effects and still take it; readable draws keep their own layer,
still cast the shadow, skip ordinary lighting, radiance and particles, and are
dimmed with the world by global illumination's sky enclosure. A readable draw
in front of the water or in the HUD keeps that layer and casts nothing. The
rope and laser sight line stay in the object layer.

The presenter then shows three kinds of picture:

- the GPU renderer's world picture goes through `resolve_ps`, which turns the
  index target into the integer full-colour game image `R16G16B16A16_UINT`
  through the frame's palette (fades included), applies the drop shadow, and
  with global illumination off the lighting (ambient plus the frame's
  explosion and fire lights) and the frame's particles, in that fixed order.
  With global illumination on, `resolve_ps` keeps the palette's colours after
  the drop shadow and the radiance cascades' separate `rc_resolve_ps` pass
  applies the sky's shade, the cascade light and the particles into a second
  `R16G16B16A16_UINT` image before bloom. Bloom works on the resulting image
  last, before `present_image_ps` places and scales it on the screen or zoom
  canvas, nearest;
- the CPU renderer's picture keeps the palette presenter, as it is WA.exe's
  picture pixel for pixel (rule 8);
- the HUD's own clear picture, shown over the world while zoomed, keeps the
  palette presenter too. At 1x the HUD is part of the one picture, and the
  world's layers mark what is in it.

Lighting and particles work inside the resolve passes, pixel by pixel:
lighting multiplies each world pixel's channels by the ambient light and the
lights near it, and particles draw soft discs over the world or add their
light to it, in order. The match view supplies the frame's lights and
particles in one plain struct (`EffectInputs`) with no SDL in it. Later
effects that need the frame's camera, shakes, water level, sky colour or sight
will take their inputs the same way.

Bloom works on a coarse grid of 32-bit channels (`R32G32B32A32_UINT`):
the bright source is summed into cells, blurred along the rows and columns
through two small textures, then added back to the game image.

Global illumination works on the GPU after the base resolve and before
bloom: its map-anchored sky grid is an `R16G16B16A16_UINT` texture of
4-pixel cells, its radiance cascades trace the lights into half-precision
floating-point targets (`R16G16B16A16_FLOAT`), and a separate resolve pass
writes the integer game image in place of the ordinary lighting
([global lighting](global-lighting.md)).

## The plan

1. **The layer marks are made right for the effects.** Built: the two nearest
   rows of waves count as water for effects and still take the drop shadow;
   the waves and band behind the land count as water and still take it;
   readable draws (the crosshair, turn arrow, crate and mine labels, damage
   figures, the explosion's word) that would otherwise be objects become
   READABLE: they still cast the drop shadow, skip lighting, radiance and
   particles, and are dimmed with the world by global illumination's sky
   enclosure. Readable draws in front of the water or in the HUD keep their
   front or HUD layer. The rope and laser sight's line stay in the object
   layer.
2. **A resolve pass, for the GPU's world picture only.** Built: the index
   target becomes a full-colour game image with the drop shadow, lighting
   and particles, with bloom on the resolved image. With global illumination
   on, a separate resolve writes the lit game image after the base resolve.
   Water, land shading and fog of war join it later.
3. **The palette presenter stays** for the CPU renderer's picture (rule 8)
   and for the HUD's own picture. Built.
4. **Each pixel's layer decides what an effect may touch.** The world (back,
   land, object, water) takes lighting and bloom; fog will do the same. The
   front layer (rain), the HUD and front-layer names and labels never do.
   In-world readable marks take no lighting, radiance, particles or bloom,
   only global illumination's sky enclosure dim.
5. **The effects take a frame's inputs from the match view.** Built for
   lights, particles and the palette's fade: the match view's light sources
   (explosion flashes and fire glows) and render particles (embers, dust and
   splashes), placed on the world picture through the frame's camera and
   handed to the GPU in `wh-renderer-gpu`'s `EffectInputs`, which has no SDL
   in it. The match view
   builds them only by reading the match (architecture principle 4). Anything
   random draws from its own generator, seeded from the match's seed, never
   from the simulation's. The instant replay's reload and a recording played
   again reset these render-only parts too. Later effects will take the
   water's level, the sky's colour, the viewer's sight under fog of war and
   the display's tick the same way.
6. **A CPU specification.** Built: `wh-renderer-gpu` computes the resolved
   picture from the planes, palette, chosen effects and their inputs
   (`resolved()`, `light_at()` for lighting, `particle_cover()` for
   particles, and `bloom_source()`, `blurred()`, `grid_at()`, `bloom()` for
   bloom). The shaders equal it byte for byte.
7. **Settings.** Built: `game::MatchLook` has the Lighting level beside
   `drop_shadow` and the other effects. `LightingLevel::LOW` (the default)
   draws ordinary lighting, `HIGH` replaces it with global illumination, and
   `OFF` draws neither; `particles` and `bloom` start on. Settings > Match has
   one Lighting row for Off, Low and High, cycling Off to Low to High to Off,
   beside an "Effects" row (Off, Some, All) and the Particles and Bloom
   switches; the row counts both Low and High as lighting on and shows Some
   when the switches are mixed. High replaces Low, so enabling the effect
   draws global illumination alone. Existing `match.lighting` and
   `match.global_illumination` switches load into these levels, with global
   illumination winning a contradictory pair and files saving the normalized
   pair back. Each row says "Needs an SDL renderer" when the CPU renderer is
   chosen, as the drop shadow's row does. Fog of war will be different: chosen
   with the game, not here ([fog-of-war.md](fog-of-war.md)).

## Byte for byte

For the effects with a CPU specification (`resolved()`: the drop shadow,
ordinary lighting, particles and bloom), the plan holds the GPU to it exactly,
with no tolerance. So:

- there are no reference pictures to keep or update;
- the cloud tests the CPU-specified effects on lavapipe, and Windows on
  Direct3D 12 and Vulkan, with the same expected bytes; global illumination
  has its own device tests on those drivers;
- **every effect with a CPU specification is written twice,** in C++ and in
  HLSL;
- **those effects use integer arithmetic only** (256ths, 16ths of a pixel).
  Integer targets can't use the GPU's own blending or filtering, so effects do
  not draw as additive quads. Global illumination is the exception: its
  radiance cascades trace and store light in half-precision floating-point
  targets (`R16G16B16A16_FLOAT`) with float shader math, while its sky grid
  is `R16G16B16A16_UINT`, and a separate resolve writes the integer game
  picture ([global lighting](global-lighting.md));
- **the game picture's format** is `RGBA16_UINT` (`R16G16B16A16_UINT`), enough
  for overbright lighting and particles to reach the bloom. With bloom off,
  lighting and particles keep their 8-bit caps. Bloom's grid is `RGBA32_UINT`;
  the final add-back clamps to 8 bits for the screen.

## Rules it keeps

- Rule 8: the CPU renderer and its pictures stay as they are. The resolve
  pass is GPU-only.
- With every effect off, the game picture equals today's presenter output
  pixel for pixel. A device test holds that.
- The index target does not change, so the GPU-against-CPU index checks stay
  as they are. The drop shadow reads the corrected layer values as it read
  the old ones, so with the shadow on and every effect off, the picture is
  WA.exe's. Device and CPU tests hold that too.

## Tests

- The layer marks: each kind of draw lands in its layer (the waves, the
  labels, the crosshair, the arrow, the word over an explosion, the rope),
  and the drop shadow falls and is cast where it is today.
- The CPU specification: unit tests per effect and its limits, at 100%
  coverage (`wh-renderer-gpu` is an engine library). Lighting's cover the
  fall-off, ambient floor, light cap and layers; particles' cover the disc,
  both blends, strength and limits. Bloom's cover threshold, masks, blur,
  interpolation and add-back.
- Device tests (`tests/app/gpu`): the presenter's full-colour path, lighting,
  particles and bloom match `resolved()` byte for byte across formats,
  placements, random scenes, settings and limits, including resize. Global
  illumination's device tests cover its cascades, sky shadows, fallback and
  resize the same way. The cloud runs them on lavapipe; Windows runs them on
  Direct3D 12 and Vulkan.
- The shader linkage test covers the new pipelines, so Direct3D 12 sees the
  same registers between each vertex and pixel shader.

## Costs and risks

- The base pass alone is one full-screen pass and one `RGBA16_UINT` texture
  the size of the world's picture: small next to the ops. The effects built
  on it have their own cost notes on their pages; the effects still to build
  have their own worst cases there too.

## Open questions

- **The HUD always on its own picture.** The match already draws the HUD on
  a second picture while zoomed. Should it do that whenever the resolve
  pass runs, as part of this item? The world's picture then never has HUD
  pixels in it: no effect has to step round the HUD, and bloom and fog read
  world colours under the panels.
- **A sharp filter in place of the zoom canvas.** Once the world's picture is
  in full colour, the present pass could scale it with a sharp filter
  itself, and the zoom canvas (about four screens of memory) could go.
- Should the game picture stay at the match's size and be zoomed after the
  effects, as today's zoom does, or should some effects (bloom's blur) run
  at screen size? At the match's size they cost less and keep the pixel
  art's grid. The proposal, with the HUD on its own picture, is the
  match's size.
- **The laser sight's line.** It is drawn in the world, so the proposal
  keeps it in the object layer: lit, tinted and fogged like the worm that
  aims it. Marked as a readable draw instead, it would skip ordinary lighting
  and particles and only be dimmed by the sky's enclosure, under the water
  too.
