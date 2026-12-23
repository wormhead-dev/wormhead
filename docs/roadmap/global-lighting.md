# Global lighting

Built as the High level of `MatchLook::lighting` ("Lighting" on Settings >
Match: Off, Low or High), on top of the [lighting](lighting.md) pipeline. Low
is the default; High replaces Low's ordinary lighting whenever it is chosen.
The bounced light described below is still proposed.

## What the player sees

Two kinds of light:

- **The sky's light.** Caves, overhangs and pits with a roof get less of the
  sky's light than open ground, so a worm in a tunnel sits in shade.
- **Bounced light (proposed).** The lights' light, coloured by what it falls
  on, spills onto what is around it. A blast near brown earth lights its
  surroundings a warm brown, and a fire on grass casts a little green.

## How it works

- **The sky's light.** On a grid of 4-pixel cells anchored to the map's
  pixels, count how many of sixteen upward rays (slopes from -45 to 45
  degrees, mirrored exactly) reach open sky from the cell's centre, clipped
  to the map's edge. Each ray is traced by an integer DDA up to 256 pixels,
  checking every terrain pixel it crosses; a 3-state terrain hierarchy
  (4x4 and 16x16 EMPTY/MIXED/SOLID tiles) jumps across homogeneous empty or
  solid tiles without touching their pixels. A ray that leaves the terrain
  it started in and meets terrain again sees no sky; rays leaving the map's
  top see open sky. The cell writes its open-ray count (0..16) as an R8
  texture. The terrain mask is the match's own land art, including terrain
  outside the view, so panning slides the view over fixed cells and
  off-screen roofs still cast. Moving objects and readable marks do not cast
  sky shadows. The sky grid is cached across frames for the whole map (or
  only the viewport for maps too large for one grid) keyed by the terrain
  revision, map anchor and grid, committed with the command buffer; terrain
  edits upload only their changed rectangle. Adjacent cells are reconstructed
  with a local Catmull-Rom cubic over the four nearest cells each way, clamped
  at the edges; its smooth falloff removes grid-aligned steps without a wide
  box blur or temporal smoothing.
- **Dimming by the sky's light.** Land and object pixels lose ambient light
  by how little sky their cell sees: up to 96/256, never below the ambient
  floor, so caves, overhangs and pits read clearly darker. In-world readable
  marks lose the same up-to-96/256 enclosure dim without ordinary lighting,
  radiance or particles, so names and labels stay readable and darken with
  the world around them. Background pixels under the same enclosure lose up
  to 88/256 with the dim eased in cubically from fully open sky, so open
  backdrop stays at full ambient and an isolated narrow ridge leaves no dark
  outline. Water, the front layer and HUD keep the full ambient. Cave shade
  multiplies only the ambient light, not the light of explosions and
  fires.
- **Local light on the backdrop.** The backdrop, the sky and the background
  seen through destroyed land, takes a share of the frame's local light that
  opens with its sky exposure: from the lighting rig's background base share
  (at least 192/256) where enclosed to 320/256 where fully exposed. A crater
  explosion therefore lights the backdrop visible through the broken land,
  while enclosed cave backdrop keeps the base share and far sky takes only a
  faint spill from distant lights.
- **Kept up to date as the land changes.** The terrain mask is the solid
  collision land the display's landscape shows, so a crater, cut or landed
  girder reaches it one frame later together with the visible land. Only the
  changed rectangle and the overlapping hierarchy tiles are uploaded, only
  the sky cells whose rays can reach the changed pixels are recomputed, and a
  submitted command buffer commits all of it; a cancelled buffer leaves them
  to be sent again, and descriptor-only revisions with identical bytes do no
  upload or sky work, so an update always equals a rebuild.
- **The bounce.** Before the resolve pass, an 8-pixel grid takes the mean
  colour of its land, objects and water, times the light the lights give
  its centre. With land shading on, that light is read through the land's
  distance field, so a cell in a light's shadow bounces nothing. The grid
  is blurred 4 cells each way. The resolve pass then adds it to each world
  pixel's light.

## Radiance cascade optimizations

High lighting's radiance cascades keep their exact output while doing less
work:

- A frame with no active lights skips emission, occlusion distance, rays,
  merging and gathering, while keeping sky shading, particles and fade.
- A ray whose whole interval misses the picture, and an outermost-cascade ray
  whose interval misses every active light's reach, contributes nothing and
  is skipped; the redundant per-step caster sample is gone, a zero-transmittance
  merge short-circuits, and resolution skips probe sampling with no radiance.
- Rays and their upper-cascade merge stay separate matching row-major passes:
  each cascade's rays render into one scratch atlas and merge into a pair of
  ping-pong atlases, so three atlases replace the previous nine while keeping
  the old measured shader shapes and bit-exact output.
- An exact 3-level caster occupancy pyramid (4x4 pixel masks, 16x16 and 64x64
  masks of non-empty children) is built from the frame's caster mask and
  stored in R16_UINT, falling back to R32_UINT or R16G16B16A16_UINT when the
  device cannot render R16. A ray segment whose pixel-cell bounding box lies
  wholly in empty 64x64/16x16/4x4 tiles is skipped without walking its cells;
  other segments bit-test the 4x4 leaf mask per cell, preserving exact rays.
- The occlusion distance field stores only the fp16 offset pair in
  R16G16_FLOAT (falling back to the RGBA format when unsupported), using
  `65504` as its invalid sentinel, seeds from the caster mask in the first
  flood pass and leaves caster pixels after their own seed.
- Visible sky cells are updated by jumping directly to the exit of a
  homogeneous 4x4/16x16 tile (matching the per-cell DDA crossing order) and
  drawing only the dirty cell rectangle rather than the full grid; terrain
  edits may carry a producer dirty-rect hint and fall back to scanning when
  the revision does not follow by one.
- Terrain and both hierarchy uploads are packed into one 512-byte-aligned
  transfer buffer with 256-byte row pitches and one map/copy pass, avoiding
  D3D12 temporary upload resources.
- Rays reuse the 4x4 leaf mask across cells, fetch the four probe corners
  through one spacing-four mask test, skip emission reads outside the active
  light bounds for every cascade, and the merge addresses its 1024-wide
  atlases and power-of-two ray counts with shifts and corner stepping.
- Hierarchical exact hit and emission integration (Phase B) is deliberately
  not enabled: the emission field is a non-uniform light field that occupancy
  tiles cannot bound, and replacing the distance-field stepper's fixed
  12-step, 6-sample plan would change accumulation order and half-precision
  rounding, breaking bit-exact parity. It needs a separate validated
  integrator before it can replace the current ray loop.
- Merging palette lookup and the drop shadow into the cascade resolve pass is
  left as future work, since it would duplicate the palette/shadow byte-exact
  rules; adaptive probe spacing is also left as future work because coarser
  probes change bilinear reconstruction and need a quality gate first.

## Rules it keeps

- View only. Off: the picture is unchanged. GPU only (rule 8).
- Brightness: with every lighting effect on, a match is about 90% as
  bright as the original.

## Tests

- The sky grid:
  - open ground, a cave, an overhang and a pit;
  - roofed background versus open sky and water, and no outline beside an
    isolated ridge;
  - panning a pixel at a time over a cave and open ridge keeping each map
    pixel's shade fixed;
  - an off-screen roof, a crater opening the roof, moving objects not casting,
    and an update equal to a rebuild;
  - readable marks dimming in enclosures without lighting or particles, with
    front, water and HUD controls unchanged;
  - mirror symmetry of roofs and corner-tied rays;
  - smooth monotonic falloff across diagonal roof and ridge edges finer than
    the old 8-pixel cells, with no grid-aligned plateaus.
- The backdrop's local light: a destroyed-land crater backdrop near an
  explosion light is clearly brighter than unlit, far sky and roofed cave
  backdrop stay controlled, and Low lighting still matches the ordinary
  resolved picture byte for byte.
- The occupancy pyramid's exact 4x4/16x16/64x64 masks and bit-exact output
  with R16, R32 and RGBA fallback formats; distance-field R16G16 and RGBA
  fallback parity; no-light skipping; deterministic bit-for-bit cascade
  atlases for one, four and thirty-two lights; sky cache reuse across
  one-pixel pans, crater edits, cancelled submissions and huge-map viewport
  fallback; packed upload pitch/copy-pass counters; and producer dirty-hint
  use with fallback scanning.
- The bounce grid: the colour taken from the land under a light, and the
  blur's edges.
- Device tests: random scenes with the land and its sky changing between
  frames, with shading, water and bloom on, compared byte for byte.
- On real maps: the mean brightness of day, dusk and night maps against the
  original's, with every effect on.

## Size

Estimate: about 600 lines of code and 450 of tests.

## Setting

Global illumination is High on the Lighting row under Settings > Match;
Lighting starts at Low. The row cycles Off, Low and High, with High replacing
Low's ordinary lighting, and a GPU that cannot set up the cascades falls back
to ordinary lighting with a notice. The Lighting row says "Needs an SDL
renderer" when the CPU renderer is chosen. Saved files keep
`match.lighting` and `match.global_illumination` normalized to the level:
High wins a contradictory old combination, and Low is the default.
