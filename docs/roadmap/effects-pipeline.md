# Effects pipeline

The first of the graphics items on the [roadmap](../roadmap.md): the
others are built on it.

## What the player sees

Nothing new. Once this is in, the match looks just as it does today. It adds
a place in the GPU path where each graphics effect can work on full
colours, knowing what each pixel shows.

## Today

The GPU renderer (`wh-app-gpu`'s `GPURenderer`) draws a frame's ops into an
`R8_UINT` target of palette indices. Beside it, it keeps two more `R8_UINT`
planes:

- the layer that last drew each pixel (`wh/renderer/gpu/layers.hh`'s
  `Layer`: back, land, object, water, front, HUD);
- whether the land or an object drew it this frame.

The presenter (`present.hlsl`) looks each index up in the palette, applies
the drop shadow, and places the picture on the screen. It does that for
three pictures:

- the GPU renderer's world picture;
- the CPU renderer's picture;
- the HUD's own picture, which the match draws apart from the world's while
  zoomed and shows over it through a clear index. At 1x the HUD is part of
  the one picture.

Zoom draws the world's picture into a `ZoomCanvas` and scales it from there.

So the colours are only known inside the last pass, and that pass also does
the placing. Every new effect would make `present.hlsl` bigger, and none of
them could read its neighbours' colours (bloom and blur need that).

## The plan

1. **The layer marks are made right for the effects.** Today a draw's layer
   comes from its depth alone, which is good enough for the drop shadow but
   wrong for lighting, water and fog in three places:
   - the two nearest rows of waves are marked front, with the names and the
     rain, so they would never be lit, tinted or fogged while the row behind
     them is;
   - the waves and the band of water behind the land are marked back;
   - the object layer also holds things that are there to be read, not part
     of the world: the crosshair, the arrow over the turn's worm, crate and
     mine labels, damage figures, the word over an explosion. They would be
     dimmed and tinted with the worms.

   The match view marks these readable draws where it makes them. Where a
   draw's depth key is its own alone, `layer_of` can learn the key
   instead. The kind of record does not tell them apart: the crosshair and
   the word over an explosion are sprites like a worm, and the Ninja Rope
   is a line, a kind of record filed with the labels' pictures, not with
   the worm. The rope stays in the object layer, with the worm on it. So
   does the laser sight's line, as the proposal (see the open questions).

   **The drop shadow stays as it is.** Today's shadow reads the layer
   twice: it falls only on back pixels, and only land and object draws
   cast it. The waves and the water behind the land take it today, and
   the labels, figures and crosshair cast it. So the layer plane gets two
   more values that keep both facts: water that still takes the shadow,
   and readable marks that still cast it. The shadow's two tests
   (`present.hlsl`'s and `casts_shadow`) read the new values as they read
   the old ones, and its picture does not change. For the effects, the
   first new value counts as water and the second as front.
2. **A resolve pass, for the GPU's world picture only.** A new pass turns the
   index target into a full-colour game picture of the same size, through the
   frame's palette (fades included). The effects run inside this pass or as
   passes after it, in a fixed order: water, land shading, lighting,
   particles, fog of war, bloom. The drop shadow moves here too.
3. **The palette presenter stays** for the CPU renderer's picture (rule 8)
   and for the HUD's own picture. A new present pass places and scales the
   world's game picture.
4. **Each pixel's layer decides what an effect may touch.** The world (back,
   land, object, water) takes lighting and fog. The front layer (names,
   health, labels, rain) and the HUD never do.
5. **The effects take a frame's inputs from the match view**:
   - the frame's camera, shake included, since lights, the land's field,
     the sky's grid and the fog's grid are all in the map's pixels;
   - lights;
   - particles;
   - the water's level;
   - the sky's colour;
   - the viewer's sight under fog of war;
   - the display's tick (50 a second, whatever the monitor's rate).

   They come in one plain struct that `wh-renderer-gpu` declares, with no
   SDL in it. The match view builds them only by reading the match
   (architecture principle 4). Anything random draws from its own generator,
   seeded from the match's seed, never from the simulation's. The instant
   replay's reload and a recording played again reset these render-only
   parts too, as the match view's own parts are reset today.
6. **A CPU specification.** `wh-renderer-gpu` gets a plain C++ function that
   computes the game picture from the planes, the palette, the inputs and
   the chosen effects. The shaders must equal it, byte for byte (below).
7. **Settings.** `game::MatchLook` gets one switch per effect, beside
   `drop_shadow`, in a section of their own on Settings > Match. One
   "Effects" row (Off, Some, All) sits above them, with the single switches
   under it. Each row says "Needs an SDL renderer" when the CPU renderer is
   chosen, as the drop shadow's row does. Fog of war is different: it is
   chosen with the game, not here ([fog-of-war.md](fog-of-war.md)).

## Byte for byte

The plan holds the GPU to the CPU specification exactly, with no tolerance.
So:

- there are no reference pictures to keep or update;
- the cloud tests every effect on lavapipe, and Windows on Direct3D 12 and
  Vulkan, with the same expected bytes;
- **every effect is written twice,** in C++ and in HLSL;
- **integer arithmetic only** (256ths, 16ths of a pixel). Integer targets
  can't use the GPU's own blending or filtering, so lights and particles
  are not drawn as additive quads. Each pixel loops over the frame's lights
  and particles instead;
- **the game picture's format** is `RGBA16_UINT`. Lighting goes up to
  448/256 and bloom adds over that, so 8 bits a channel would clip between
  effects. The last step clamps to 8 bits for the screen.

The other way is a small tolerance and the GPU's blending: the effects cost
less to run, and the tests need reference pictures and a measure of "close
enough". The proposal is byte for byte, measured early (below); if a
measured cost is too high, that effect alone moves to the other way.

## Rules it keeps

- Rule 8: the CPU renderer and its pictures stay as they are. The resolve
  pass is GPU-only.
- With every effect off, the game picture equals today's presenter output
  pixel for pixel. A device test holds that.
- The index target does not change, so the GPU-against-CPU index checks
  stay as they are. Fixing the layer marks changes only the layer plane,
  and the drop shadow reads its new values as it reads today's: with the
  shadow on and every effect off, the picture is today's. A device test
  holds that too.

## Tests

- The layer marks: each kind of draw lands in its layer (the waves, the
  labels, the crosshair, the arrow, the word over an explosion, the rope),
  and the drop shadow falls and is cast where it is today.
- The CPU specification: unit tests per effect and its limits, at 100%
  coverage (`wh-renderer-gpu` is an engine library).
- Device tests (`tests/app/gpu`): random scenes with random planes, inputs
  and settings, each resolved on the GPU and compared with the CPU
  specification byte for byte. The cloud runs them on lavapipe; Windows runs
  them on Direct3D 12 and Vulkan.
- The shader linkage test covers the new pipelines, so Direct3D 12 sees the
  same registers between each vertex and pixel shader.

## Costs and risks

- The base pass alone is one full-screen pass and one `RGBA16_UINT` texture
  the size of the world's picture: small next to the ops. The effects on it
  are not small; each effect's page gives its own worst case.
- Every shader change needs `shader_code.cc` regenerated with the project's
  shadercross, and a Direct3D 12 run before merging.
- Estimate: about 900 lines of code and 500 of tests, before any effect.
  That includes fixing the layer marks, keeping two present paths and the
  settings section.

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
