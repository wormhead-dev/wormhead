# Roadmap

What comes after the compatible game. The list is not in order and has no dates.
Each item links to its research page in [roadmap/](roadmap/): what the
player sees, how it would work, where it goes, how it is tested, and what is
still to decide. The [effects pipeline](roadmap/effects-pipeline.md),
[lighting](roadmap/lighting.md), [particles](roadmap/particles.md),
[bloom](roadmap/bloom.md) and [global lighting](roadmap/global-lighting.md)
are built, and their pages say what is; the other names on the pages are
proposals.

Every item here is WORMHEAD's own, beyond what the original game does, so the
rules for such features hold for all of them ([rules.md](rules.md)):

- A match of the original game plays as it always did (rule 9). Anything that
  changes how a match plays is a WORMHEAD rule. WORMHEAD turns it on only for
  its own matches, and never for a WA.exe match or a WA.exe recording.
- The CPU renderer gets none of the graphics below (rule 8). They are drawn
  by the GPU renderers (Vulkan and Direct3D 12). A few are options of the
  match view that the app turns on only when a GPU renderer draws the
  match.
- Talk to the maintainer before you start on one (rule 19).

## Graphics

The effects have a section of their own on Settings > Match: one "Effects"
row (Off, Some, All), with the Lighting row (Off, Low or High), Particles and
Bloom under it, beside the drop shadow's switch. Low is the ordinary lighting
and High the radiance cascades; the Effects row counts both Low and High as
lighting on. Fog of war is the exception: it is chosen with the game, so every
player in a match plays under it or nobody does.

- **[Effects pipeline](roadmap/effects-pipeline.md).** Built. The base for
  the effects below: the GPU turns the game's palette picture into a
  full-colour picture, knowing which layer drew each pixel: the sky and
  scenery, the land, the objects, the water, what is in front of the water
  (names and rain), or the HUD. Each effect works on that picture. With
  every effect off, the picture is the original's.
- **[Water](roadmap/water.md).** The waves' edges shimmer a pixel either way,
  row by row, and a worm, mine or barrel that has sunk wobbles with them
  and takes the water's tint.
- **[Lighting](roadmap/lighting.md).** Built (the fixed ambient light and the
  lights of explosions and fires). At Low the world takes a dusky ambient
  light. At High the radiance cascades trace the lights through the world;
  the HUD and the team panel are never lit, while in-world names and labels
  darken with the world in enclosures.
- **[Land shading](roadmap/land-shading.md).** The land's rim is lit where it
  faces the sun, and the sky right beside the land is darker. With lighting
  on, the land casts soft shadows from each light.
- **[Particles](roadmap/particles.md).** Built. Beside the original's own
  embers and smoke, explosions and fires throw a few soft glowing embers and
  dust, and drops splash up where something falls in the water. They are only
  drawn, never part of the match, and a replay shows the same ones each time.
- **[Bloom](roadmap/bloom.md).** Built. The brightest parts of the world glow over
  what is around them: flashes, fires and embers. The pixel art under the
  glow stays sharp.
- **[Global lighting](roadmap/global-lighting.md).** Built as High lighting.
  Caves, overhangs and pits get less of the sky's light on the land, the
  things in it and the backdrop behind them, while open sky stays bright. The
  bounced light on its page remains proposed.
- **[Light from the theme](roadmap/theme-light.md).** Planned: how the
  lighting finds its ambient light from the map's own sky, dimmer and bluer
  at night, warmer at dusk. It works on any map, custom ones too, and has no
  switch of its own.
- **[Fog of war](roadmap/fog-of-war.md).** Chosen with the game: each team
  sees only what its worms can see, and allies share their sight. Places a
  team has seen before show greyer and darker, and places it has never
  seen are hidden. Objects outside its sight are not drawn at all. The
  proposal works the sight out in the match view, so the match itself
  plays the same with fog on or off. Every player's game still runs the
  whole match, so the fog suits friendly games, not ranked ones.
- **[Team colours](roadmap/team-colours.md).** Each worm's Ninja Rope, laser
  sight and name-tag outline are drawn in its team's colour.
- **[Worm order](roadmap/worm-order.md).** Each worm's name shows how many
  turns are left before it plays.

## Interface

- **[WORMHEAD's own match HUD](roadmap/match-hud.md).** A match HUD drawn by
  the same interface as the menus, showing the teams, messages, wind, the
  weapon panel and chat. The original HUD stays as a choice in Settings.

## Play

- **[WORMHEAD rules base](roadmap/wormhead-rules.md).** The base for the
  WORMHEAD rules below: WORMHEAD's own logic version, a rules block that
  travels with the scheme, the lobby and the recording, and how a player of
  the original game is turned away from such a game. Fog of war needs its
  rules block and lobby step too, and its logic version only if the sight
  ever moves into the simulation.
- **[Community rules](roadmap/community-rules.md).** A WORMHEAD rule that
  enforces the rules many community schemes are played by: crate before
  attack, attack from the rope, and kill the leader or don't attack the last
  team. They are chosen on the scheme's own tab.
- **[Languages](roadmap/languages.md).** The menus and the match in Polish and
  the original game's other languages, chosen in Settings.
- **[Battle royale](roadmap/battle-royale.md).** A WORMHEAD rule where every
  team plays at the same time instead of taking turns. Each round, every
  player records a few seconds of moves without seeing the others. Then the
  game plays all of them out together. With longer rounds, the same rule
  gives a race mode.

## What needs what

The list has no order, but some items wait on others:

- The [effects pipeline](roadmap/effects-pipeline.md) comes before water,
  lighting, land shading, particles, bloom, global lighting and the fog's
  look.
- [Global lighting](roadmap/global-lighting.md) and the
  [light from the theme](roadmap/theme-light.md) build on lighting, and the
  land shading's soft shadows do too. Bloom does not need them.
- The [WORMHEAD rules base](roadmap/wormhead-rules.md) comes before
  community rules, battle royale and fog of war. Fog of war needs only its
  rules block and lobby step, unless the sight moves into the simulation.
- Team colours, worm order, the match HUD and languages need none of the
  others.
