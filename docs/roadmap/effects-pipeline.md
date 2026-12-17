# Effects pipeline

The first of the graphics items on the [roadmap](../roadmap.md): the
others are built on it. It is built, with [bloom](bloom.md) as its first
effect; the other effects are still to build.

## What the player sees

With every effect off, nothing new: the match looks just as Worms Armageddon
does. With bloom on, the brightest parts of the world glow softly over what
is around them. The pipeline adds a place in the GPU path where each
graphics effect can work on full colours, knowing what each pixel shows.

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
are water for effects and still take it; readable draws are front for effects
and still cast it. The rope and laser sight line stay in the object layer.

The presenter then shows three kinds of picture:

- the GPU renderer's world picture goes through `resolve_ps`, which turns the
  index target into the integer full-colour game image `R16G16B16A16_UINT`
  through the frame's palette (fades included) and applies the drop shadow.
  The effects run on that image in a fixed order; bloom comes last and is
  built. The finished image is placed and scaled on the screen or zoom canvas
  by `present_image_ps`, nearest;
- the CPU renderer's picture keeps the palette presenter, as it is WA.exe's
  picture pixel for pixel (rule 8);
- the HUD's own clear picture, shown over the world while zoomed, keeps the
  palette presenter too. At 1x the HUD is part of the one picture, and the
  world's layers mark what is in it.

Bloom works on a coarse grid of 32-bit channels (`R32G32B32A32_UINT`): its
bright source is summed into cells, blurred by a separable tent blur through
two small textures, then added back to the game image. The rest of the
effects will keep that shape: each works on the game image and the layer
planes, with its inputs and constants in `wh-renderer-gpu` and its passes in
`wh-app-gpu`. Later effects that need a frame's camera, shakes, lights,
particles, water level, sky colour or sight will take one plain struct from
the match view, as described below.

## The plan

1. **The layer marks are made right for the effects.** Built: the two nearest
   rows of waves count as water for effects and still take the drop shadow;
   the waves and band behind the land count as water and still take it;
   readable draws (the crosshair, turn arrow, crate and mine labels, damage
   figures, the explosion's word) count as front and still cast the drop
   shadow. The rope and laser sight's line stay in the object layer.
2. **A resolve pass, for the GPU's world picture only.** Built: the index
   target becomes a full-colour game image with the drop shadow, and effects
   run after it in a fixed order. Bloom is built and runs last; water, land
   shading, lighting, particles and fog of war join it later.
3. **The palette presenter stays** for the CPU renderer's picture (rule 8)
   and for the HUD's own picture. Built.
4. **Each pixel's layer decides what an effect may touch.** The world (back,
   land, object, water) takes lighting, fog and bloom. The front layer
   (names, health, labels, rain) and the HUD never do.
5. **The effects take a frame's inputs from the match view.** Still planned
   for the later effects: the frame's camera (shake included), lights,
   particles, the water's level, the sky's colour, the viewer's sight under
   fog of war and the display's tick (50 a second). They come in one plain
   struct that `wh-renderer-gpu` declares, with no SDL in it. The match view
   builds them only by reading the match (architecture principle 4). Anything
   random draws from its own generator, seeded from the match's seed, never
   from the simulation's. The instant replay's reload and a recording played
   again reset these render-only parts too.
6. **A CPU specification.** Built: `wh-renderer-gpu` computes the resolved
   picture from the planes, palette and chosen effects (`resolved()`, and
   `bloom_source()`, `blurred()`, `grid_at()`, `bloom()` for bloom). The
   shaders equal it byte for byte.
7. **Settings.** Built: `game::MatchLook` has one switch per effect beside
   `drop_shadow` (`bloom`, on out of the box). Settings > Match has an
   "Effects" row (Off, Some, All; with one effect it shows Off or All, and
   Some when effects are mixed) and the single switches under it. Each row
   says "Needs an SDL renderer" when the CPU renderer is chosen, as the drop
   shadow's row does. Fog of war will be different: chosen with the game, not
   here ([fog-of-war.md](fog-of-war.md)).

## Byte for byte

The plan holds the GPU to the CPU specification exactly, with no tolerance.
So:

- there are no reference pictures to keep or update;
- the cloud tests every effect on lavapipe, and Windows on Direct3D 12 and
  Vulkan, with the same expected bytes;
- **every effect is written twice,** in C++ and in HLSL;
- **integer arithmetic only** (256ths, 16ths of a pixel). Integer targets
  can't use the GPU's own blending or filtering, so effects do not draw as
  additive quads;
- **the game picture's format** is `RGBA16_UINT` (`R16G16B16A16_UINT`), enough
  for lighting and bloom without clipping between them. Bloom's grid is
  `RGBA32_UINT` so its sums cannot overflow. The last step clamps to 8 bits
  for the screen.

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
  coverage (`wh-renderer-gpu` is an engine library). Bloom's tests cover
  cells, interpolation, blur edges, threshold, add-back cap and layers.
- Device tests (`tests/app/gpu`): the presenter's full-colour path and bloom
  match `resolved()` byte for byte across formats, placements, random scenes,
  settings and limits, including resize. The cloud runs them on lavapipe;
  Windows runs them on Direct3D 12 and Vulkan.
- The shader linkage test covers the new pipelines, so Direct3D 12 sees the
  same registers between each vertex and pixel shader.

## Costs and risks

- The base pass alone is one full-screen pass and one `RGBA16_UINT` texture
  the size of the world's picture: small next to the ops. Bloom adds four
  small passes plus a second game image and two grids a sixteenth of the
  picture's area each. The effects still to build have their own worst cases
  on their pages.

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
  aims it. Marked as a readable draw instead, it would always show at full
  strength, under the water too.
