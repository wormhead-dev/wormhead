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
  pixels, count the share of sixteen upward rays (slopes from -45 to 45
  degrees, mirrored exactly) that reach open sky from the cell's centre,
  clipped to the map's edge. Each ray steps 4 pixels up to 256 pixels,
  checking every terrain pixel it crosses. A ray that leaves the terrain it
  started in and meets terrain again sees no sky; rays leaving the map's top
  see open sky. The terrain mask is the match's own land art, including
  terrain outside the view, so panning slides the view over fixed cells and
  off-screen roofs still cast. Moving objects and readable marks do not cast
  sky shadows. Adjacent cells are reconstructed with a local Catmull-Rom
  cubic over the four nearest cells each way, clamped at the edges; its
  smooth falloff removes grid-aligned steps without a wide box blur or
  temporal smoothing.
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
  girder reaches it one frame later together with the visible land. Its
  revision sends the mask again and the sky grid is worked out from the map,
  so an update always equals a rebuild.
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
