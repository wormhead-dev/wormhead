# Particles

A graphics effect from the [roadmap](../roadmap.md), built on the
[effects pipeline](effects-pipeline.md). It is built.

## What the original already throws

The match already tells the view, and the view already draws, a lot of
small effects:

- embers from every explosion;
- rings of smoke and sparks;
- dust at a walking worm's feet, and a puff where a worm lands hard;
- smoke from fires;
- bubbles in the water.

These stay exactly as they are. This item adds soft glowing embers and dust,
and splashes, in full colour and with soft edges.

## What the player sees

- **Soft glowing embers.** Explosions throw up to 20 embers, and fires send
  one up now and then. They are small, soft, and cool from yellow to red as
  they fall. With lighting on, they glow on what is around them.
- **Dust.** Explosions throw a few soft puffs of dust over the crater.
- **Splashes.** Drops jump up from the water's surface where something
  splashes into it, and are gone when they fall back.

Dust and drops never blend over the object layer, so they never hide a worm;
embers only add their light there.

## How it works

- **Only drawn.** The particles are a render-only part of the match view.
  They are not part of the match, and nothing in the match reads them.
- **Their own generator,** seeded from the match's seed through a fixed mix.
  A replay throws the same particles each time it is played from the start.
  The instant replay's reload clears the particles and starts the generator
  and the light flicker's step count over from the match seed.
- **Inputs:** the match's explosion events (position, strength and crater
  radius), the fires the view draws, and placed SPLASH sound cues for drops
  from objects still in the water (a splash cue from something leaving the
  water throws none). A drop's life is at least its fall back to the surface.
- **Movement:** they move by the match's steps with gravity and damping, and
  between steps are drawn at the frame's share of a step.
- **A limit** of 256 particles at once, the oldest going first.
- **Drawing.** Each particle is a soft disc placed in 16ths of a pixel, worked
  out in `wh-renderer-gpu`'s `Particle`/`Particles` and drawn in the resolve
  pass: an ember adds its light; dust and drops blend over what is under
  them, never over the object layer. Their colours follow the palette's
  screen flash and fade to black. They are drawn after the lighting, so
  embers add over the lit world; bloom, when built, joins after them. They
  touch only the world's layers, never the names, the team panel or the HUD.
- **Zoom.** They are placed on the match's picture through the frame's
  camera's whole-pixel place, as the rest of the world is, so they zoom and
  shake with it.
- **Tiles.** The resolve pass groups the particles into 16-by-16 pixel tiles
  on the host each frame: a tile header points at its list of particle
  indexes, so a pixel reads only the particles whose tile covers it. The
  work is bounded by each particle's few overlapping tiles rather than the
  picture's pixels times all particles.

## Settings

`game::MatchLook::particles` starts on. Settings > Match has the Particles
switch under the Effects row; it and the row say "Needs an SDL renderer" when
the CPU renderer is chosen. The file keeps it as `match.particles`. A missing
or bad value falls back to on.

## Rules it keeps

- View only (architecture principle 4): the match plays the same with or
  without them.
- Off: the picture is unchanged. GPU only (rule 8).
- The CPU renderer never runs them.

## Tests

- The particles' source (`render_particles_tests.cc`): the counts and speeds
  from an explosion's strength, dust over the crater, fire embers, splashes
  from entry cues and not exit cues, high-speed drops surviving to fall back,
  movement and aging, the 256 limit, the same particles from the same seed,
  and the reload starting the generator over.
- The CPU specification (`particles_tests.cc`): the disc's edge in 16ths,
  additive and blended kinds, strength limits, layers (including no blend
  over the object layer), partial coverage, center/radius limits, fade and
  flash, and particles partly off the picture.
- Device tests (`presenter_tests.cc`): random scenes with more than 256
  particles and both blends, fade and flash, particles off, tile building and
  a clear presenter ignoring the inputs, compared byte for byte with
  `resolved()`.

## Costs

The resolve pass builds a 16-by-16 pixel tile list from at most 256 particles
and uploads it in the particle storage buffer each frame; a particle touches
at most nine tiles, so the per-pixel particle loop reads only its tile's
short list instead of every particle. The full CPU specification stays simple
and loops each particle over its disc's pixels for the byte-for-byte tests.
