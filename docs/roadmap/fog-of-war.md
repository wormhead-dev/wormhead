# Fog of war

A planned game option from the [roadmap](../roadmap.md). Its look is
built on the [effects pipeline](effects-pipeline.md), and the game setting
on the [rules base](wormhead-rules.md)'s rules block and lobby step.

Fog of war is chosen with the game, like the scheme, not as a display
setting: every player in a game plays under it or nobody does. A fog game
needs a GPU renderer (rule 8), and the lobby says so.

## What the player sees

- Each team sees only what its worms can see: a distance around each worm,
  cut off by land in the way. Allies share their sight.
- **Seen** places show as normal.
- **Remembered** places (seen before, not now) show as they were last seen,
  greyer and darker. Craters dug there since are not shown until a worm
  looks again.
- **Never seen** places are hidden under a shroud in the theme's colours.
- Edges between them are soft, following the land's shape.
- Worms, mines, crates, shots and their lights outside the team's sight are
  not drawn at all. The blur is only at the edges; it never hides anything
  itself.

## Where the sight is worked out

Fog as described refuses no command and moves nothing differently: the same
commands give the same match with fog on or off. What changes is what each
player is shown. So there are two ways to build it.

### In the match view (recommended)

- After each step, the match view works out the sight of the viewer's team
  (and its allies) from the match's state, with integer shadowcasting over
  the land on a grid of cells (8 by 8 pixels proposed). It is the same on
  every machine, but no machine needs another team's sight.
- Nothing visual lives in the match's state (architecture principle 4).
  The match's state is also copied once a frame today, which is another
  reason to keep big grids out of it.
- Fog is then a setting of the game that the lobby agrees on, carried by
  the [rules base](wormhead-rules.md)'s lobby step. It needs no logic
  version and puts nothing in the checksum.
- The "seen before" memory isn't put back by the instant replay's reload,
  so the view keeps its own copy for it.

### In the simulation

- Every team's sight grid is part of the match's state and its checksum,
  under WORMHEAD's own logic version only (architecture principle 5,
  rule 9). A desync in it is caught like any other.
- It goes there once a rule reads it: a scouting utility, a hit revealing
  the shooter, targeting only what you see. Until then it would be a large
  piece of checksummed state (about 900 lines at 100% coverage) that
  nothing reads.

The proposal is the view's way first; the sight moves into the simulation
on the day a rule needs it.

## The view

- **The viewer.** The match view takes a viewer: the team whose turn it is,
  or the player's own team online. Objects, lights, particles and land
  changes outside that viewer's sight are left out of the draw list. A
  hidden worm is never in the picture, so no shader trick can show it.
- **The remembered land.** "Craters dug there since are not shown" needs a
  second picture of the land: the land as this viewer last saw it, updated
  cell by cell where the viewer can see. Outside the viewer's sight, the
  match draws this picture instead of the live land. This is the bulk of
  the view's work.
- **The fog itself** is drawn by the resolve pass from the viewer's grid:
  - the grid is blurred a few cells each way;
  - it is then spread smoothly between the cells' centres;
  - remembered places mix toward grey and dark;
  - never-seen places mix toward the shroud.

  The sky and scenery are only ever "remembered", so the map still reads
  as one place.
- **Other effects follow the remembered land.** With land shading or global
  lighting on, the land's field and the sky's grid are built from the land
  as the viewer remembers it, or they would show craters the fog hides.

## What can give a hidden worm away

Everything the match shows goes through the same viewer, not only the
worms:

- the message line (who drowned, who took a crate);
- damage figures over a hit worm;
- the screen shake from a hidden blast;
- the camera following a hidden shot;
- the instant replay;
- sound cues from hidden places, which are dropped or played without their
  position (the sound director needs the same viewer);
- the team panel, which shows each team's health as last seen, updated at
  the turn's end, rather than live;
- a recording opened while the match still runs, and a machine that only
  watches. These see everything unless they also take a viewer.

## Things to decide before building

- **Sight radius:** a fixed size, or a scheme option? The proposal is a
  scheme option, 400 pixels by default. A standard map is 1920 by 696
  pixels, so a much larger radius would cover the whole map, and only the
  land in the way would hide anything.
- **What reveals:** explosions reveal a small area for a moment; firing
  reveals the shooter briefly.
- **During another team's turn:** the camera stays within your sight and
  follows a shot once it enters it.
- **Hot seat:** several teams on one screen can hide nothing. Fog is not
  offered there at first.
- **Cheating:** every player's game runs the whole match, so a modified
  client can always lift the fog. Fog suits friendly and custom games;
  ranked fog would need a server that runs the match and sends each player
  only what they may see. Say this plainly in the UI.

## Tests

- The sight: small hand-made lands (around corners, through tunnels),
  allies sharing sight, and memory.
- The viewer filter: play a frame for viewer A, move B's hidden worms, and
  check that A's draw list, message line, camera and sound cues do not
  change.
- The remembered land: a crater dug out of sight doesn't show until it is
  seen.
- The fog effect: CPU specification and device tests, as for the other
  effects.
- Every recording of the original game plays with the same checksums.

## Size

Estimate, the view's way:

- the sight: about 600 lines and 300 of tests;
- the viewer filter and the remembered land: about 900 lines and 500 of
  tests;
- the fog's look: about 300 lines and 200 of tests;
- the game setting in the lobby: part of the rules base.

The simulation's way adds about 900 lines and 400 of tests, and needs
WORMHEAD's own logic version.
