# Particles

A planned graphics effect from the [roadmap](../roadmap.md), built on
the [effects pipeline](effects-pipeline.md).

## What the original already throws

The match already tells the view, and the view already draws, a lot of
small effects:

- embers from every explosion;
- rings of smoke and sparks;
- dust at a walking worm's feet, and a puff where a worm lands hard;
- smoke from fires;
- bubbles in the water.

These stay exactly as they are. This item adds two new kinds of particle
beside them, soft glowing embers and splashes, in full colour and with soft
edges.

## What the player sees

- **Soft glowing embers.** Explosions and fires throw a few embers that are
  small, soft and glowing, and cool from yellow to red as they fall. With
  lighting and bloom on, they glow on what is around them. They are smaller
  and softer than the original's own embers.
- **Splashes.** Drops jump up from the water's surface wherever something
  falls in, and are gone when they fall back.

They never hide a worm.

## How it works

- **Only drawn.** The particles are a render-only part of the match view.
  They are not part of the match. They take nothing from the simulation's
  random generator, and nothing in the match ever reads them.
- **Their own generator,** seeded from the match's seed through a fixed
  mix. A replay throws the same particles each time it is played from the
  start. The instant replay's reload resets them.
- **Inputs:**
  - the explosion events the match view already reads (position and
    strength);
  - the fires it already draws;
  - for splashes, the match view noticing an object or worm crossing the
    water's level between two steps. Not the splash sound: a sound cue can
    be dropped or changed for reasons of sound, and a picture should not
    hang on it.
- **Movement.** They move by the match's steps, with gravity and a little
  wind. Between steps they are drawn at the frame's share of a step, so
  they move smoothly at any frame rate.
- **A limit** of 256 particles, the oldest going first.
- **Drawing.** The resolve pass draws each one as a soft disc, placed in
  16ths of a pixel. An ember adds its light; drops blend over what is under
  them. They are drawn after the lighting and before the fog and the bloom,
  so embers glow under bloom. They touch only the world's layers, never the
  names, the team panel or the HUD.
- **Zoom.** They are placed on the match's picture through the frame's
  camera, so they zoom with it.

## Rules it keeps

- View only (architecture principle 4): the match plays the same with or
  without them.
- Off: the picture is unchanged. GPU only (rule 8).
- Fog of war: only particles the viewer can see are drawn.

## Costs

Each world pixel checks the particles near it. Up to 256 a frame is cheap
if they are first sorted into screen tiles, so a pixel only looks at its
tile's few. Without tiles, the worst case is 256 checks a pixel.

## Tests

- The particles' source:
  - the counts and speeds from an explosion's strength;
  - splashes from objects crossing the water's level;
  - the 256 limit;
  - the same particles from the same replay twice, and after the instant
    replay's reload;
  - that the match's checksums are the same with particles on and off.
- The CPU specification: the disc's edge in 16ths, additive and blended
  kinds, and particles partly off the picture.
- Device tests: random scenes with more particles than the limit, compared
  byte for byte.

## Size

Estimate: about 500 lines of code and 350 of tests, for embers and
splashes.

## Open questions

- Should this item come after lighting and bloom, or be built with them?
- Should the detail level (Insert) lower the limit, as the original's
  detail level drops its own effects?
