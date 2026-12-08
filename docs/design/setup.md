# The match setup

How WORMHEAD sets a match up: from what the front end chose (or what a
`.WAgame` file's header holds) to the match's state before its first engine
step. That state must equal WA.exe's, and its checksum must equal the one
WA.exe sends as command 9 before the first step.

This document says what WA.exe does, where the setup's pieces live in the
libraries, and how each piece is checked. The headers it names hold the
detail of each function.

The settings block is the 0xDC00 bytes of match settings the setup fills
(`SettingsBlock`, section 4.4). Its fields are named here as the code names
them.

## 1. In short

- The setup is cut at six points, S0 to S5 (section 2), where WA.exe's state
  can be compared with ours. Each piece of the setup takes WA.exe's state at
  one point and must give WA.exe's state at the next, so no piece waits for
  another to be right.
- The setup has two halves. The **pre-match** turns the request into the
  settings block (up to S1). The **construction** turns the block, the land
  and the game data into the match's state (S1 to S4).
- The start checksum comes last. It sees only the hashed record of the state
  stream and the collision mask, so the checkpoints check everything else
  first.
- The simulation library holds every WA.exe rule of the setup. The glue
  around it (`wh-match-setup`) copies fields and reads files.

## 2. What WA.exe does for /play, and the points between

### 2.1 The order, with the points

1. The registry options, the paths and the music picks are read, all past
   the part of the block that the replay's setup clears.
2. The replay's setup. The command line's request picks its mode: 1 for
   /play, 2 for /getmap, 3 for /getscheme, 4 for /repair. Steps a to f run in
   every mode; mode 3 stops after them, and every mode but 3 builds the map.

   a. Its own stores:
      - `plays_recording` = 1, "this match plays a recording";
      - `container_format` and `header_format`, and `build`, first -1;
      - the map descriptor's kind, seed and number (`map_descriptor_kind`,
        `map_seed`, `map_name`);
      - the player slots and team selectors cleared, and the block cleared
        up to `local_player`.

   b. The header into the request: the logic version, the active scheme
      (over an optional built-in), the rolling seed, two bytes of the
      front end's state, the player slots, the team selectors and the time
      records.

   c. The teams and the scheme (`team_selection.hh`).

   d. The scheme expanded into the block, ending with the logic version's
      compatibility overrides.

   e. The alliances: drawn when the header counts 0 or 0xFFFF earlier games;
      the recorded order for any count but 0; then the worm-select tail.

   f. The alliances' weapon rows, which end by adding 1 to the count of
      earlier games. Then the seed roll: `match_seed` takes the rolling
      seed, and the rolling seed becomes `srand(it); (rand() << 16) + rand()`.

   g. The map:
      - the terrain object (which calls `srand(time)`);
      - the theme read from `data\playback.thm`;
      - the land built, which writes `data\land.dat`;
      - `indestructible_border` from the map's header;
      - descriptor kind -3's byte;
      - the teams' flags fixed up before the launch.

   **S0**: the replay's setup returns.
3. The front end's team list is written (not the block), and the match
   starts to be built.

   **S1**: the construction starts.
4. The engine notes whether the match plays a recording and records a game
   (`plays_recording`, `records_game`). When it plays a recording it also
   opens the file, keeps the container format and sets `local_player` to 12:
   a played recording has no local player. The match's subsystems follow.
   Their simulation part:
   - the match data's fields, pools and compatibility flags;
   - the landscape from land.dat, with the rows under the water cleared;
   - the collision shapes, the sprites' timings and the spawn keys.

   **S2**: the match data's last setup starts.
5. That setup, up to the manager's construction:
   - the handle registry, the turn state and the alliance masks;
   - the map's border;
   - the frame block, the match generators and the crate bags; this edits the
     crate chances (`crate_weapon_percent` to `crate_utility_percent`, and
     `crate_other_percent`) in the settings block itself;
   - the weapon table, the roster, the reset of the match state (which seeds
     the two generators from `match_seed`), the participant rules, the live
     block and the team panel.

   **S3**: the manager's construction starts.
6. The manager builds the tree in this order:
   - the world's thresholds;
   - the landscape entity;
   - listener group 19;
   - the mines and oil drums;
   - the teams with their worms;
   - listener groups 18 and 17;
   - the decor, unless the map has a border;
   - the listener pair and the sound slot.

   Then come the scheduler's cursors and the placement wait. The start state
   is written to the stream, and its fingerprint kept.

   **S4**: the setup returns.
7. The first engine frame: the hashed record is written again and hashed
   with the collision mask, and the result kept as command 9. Only then does
   the first step run.

   **S5**: before the first engine step, with command 9 kept.

A live match goes through the front end's own launch instead of the replay's
setup, in another order: the roster, the alliance draw, the expansion, the
weapon rows, the flags. So the order of the pre-match is the caller's, and
each pre-match function is one of the game's steps working in place.

Between S4 and the first step the stream, the transient values and the
landscape do not change. Some of the match data's plain fields do, among
them the effects' generator; the simulation reads none of them.

### 2.2 What each point holds

| Point | Compared | What it checks |
|---|---|---|
| S0 (a played replay only) | the block, the active scheme, the rolling seed, `data\land.dat` (its SHA-256 and the land facts read from it) | the pre-match and the land builder, per replay |
| S1 | the block, and land.dat as WA.exe read it | the construction's input |
| S2 | the setup's plain fields, the landscape (mask, clip, indestructible), the spawn keys, the sprites' timings and the shapes | `init_match_world` |
| S3 | the block; the match data's regions of the hashed record; the world blocks; the plain fields; the live block; the weapon table; the transient values; the spawn keys | `finalize_match_data` |
| S4 | both records of the stream as WA.exe writes them, the transient values, the plain fields, the block, the start fingerprint | `construct_objects`, and with it the whole construction |
| S5 | command 9 | `match_checksum`; the fingerprint equals command 9 |

## 3. Where each piece lives

```
                       .WAgame bytes                 the game's folder
                            |                              |
     wh-protocol: the file, its header and its               |
                  map descriptor                             |
                            |                              |
   wh-match-setup: request_from_header, map_request,         |
                   land_source                               |
                            |  MatchRequest, LandSource     |
   wh-match-setup: load_game_data, build_land,               |
                   set_up_match (the order)  <-- wh-filesystem: GameFolder
        |                       |
        v                       v
   wh-sim setup:            wh-assets: scheme_from_replay, build_land_file,
   prepare_settings,          read_land, match_glyph_timings
   land_limits,               (plain inputs: no wh-sim, no wh-protocol)
   finish_settings,
   init_match_world,
   finalize_match_data,
   construct_objects
        |
   wh-sim checksum: match_checksum == command 9
```

- **wh-protocol** owns the replay file: its container, its header and its
  map descriptor's bytes.
- **wh-assets** owns what WA.exe reads from or writes to disk: the active
  scheme from a replay's scheme block, `land.dat` from a map and the theme
  archives (the generator and the reader), and the sprites' timings. It takes
  plain numbers (`assets::LandLimits`), never wh-sim's types.
- **wh-sim** owns everything WA.exe computes from the settings: the pre-match
  functions, the generator's gates (`land_limits`), the construction, the
  collision shapes and the checksum. It defines its own input types
  (`MatchRequest`, `LandFacts`, `GameData`, `HostSwitches`) and includes
  neither wh-assets nor wh-protocol.
- **wh-match-setup** is what any front end needs to start a match, and it
  turns a `.WAgame` into a request.
- **The glue rule.** The glue holds no WA.exe rule. Every function there is a
  field copy or file plumbing. Anything with a WA.exe branch is in a library
  that is checked against WA.exe. That is why the generator's gates are in
  wh-sim and the scheme's assembly is in wh-assets.

[architecture.md](../architecture.md) has what each library may link.

## 4. The pieces

A function's header says what the game does that it follows. The headers
are under each library's `include/wh/<library>/`.

### 4.1 wh-math: the game's rand

`rand_generator.hh`: `RandGenerator`, the game's `rand`. The state is
`214013 * state + 2531011`, and a draw is bits 16 to 30. Every draw the setup
takes follows its own `srand`, so one generator per use is enough.

### 4.2 wh-protocol: the replay's header and map

`wagame.hh` and `wagame_header.hh` read the container and the header chunk.
The map descriptor is the container's map block: a whole `.thm` file when
its first 32-bit word is above 0 (WA.exe writes it to `data\playback.thm`);
otherwise a map named by a kind: -1 a seed for the random generator, -2 a
map by name, -3 and -4 a map by number.

### 4.3 wh-assets: the scheme, the land and the sprites

- `scheme.hh`, `scheme_from_replay`: the active scheme as the replay's setup
  assembles it. The built-in comes first when the index is not negative,
  then the header's bytes over it. A version 1 block without a built-in
  zeroes the super weapons. The extended options are the defaults except
  where a version 3 block sets them.
- `land_builder.hh`, `build_land_file`: the land's builder and the generator
  under it. The bytes equal the `land.dat` WA.exe writes for the same map,
  limits and archives.
- `land.hh`, `read_land`: `land.dat` as the match reads it back.
- `glyph_timings.hh`, `match_glyph_timings`: how each sprite id animates in a
  match, from the tables the match's subsystems register.

### 4.4 wh-sim: the settings block and the spawn keys

- `state/settings_block.hh`: `SettingsBlock`, the 0xDC00 bytes in WA.exe's
  layout. A field is named where the game reads it, with the width and
  signedness the game reads it with. The bytes nothing reads are
  `unused_<n>` filler. The struct has no padding, so it is the block's bytes.
- `state/settings_field.hh`: `settings_fields()`, every named field and every
  masked range (section 6.7), for reports that say which field differs.
- `state/spawn_keys.hh`: `SpawnKeys`, the land's spawn points as weighted
  keys (`x << 16 | y`, unique, at most 0x258). They are not in the stream.
  The setup places worms with them, and later respawns and crate drops use
  them.
- `state/match_transient.hh` holds the placement generator, which the reset
  of the match state seeds with `match_seed`. The worms, the mines and the
  drums draw from it as they are made. The effects' generator beside it is
  not drawn by the setup.

### 4.5 wh-sim setup: the request

The headers are in `setup/`.

- `match_request.hh`: `MatchRequest`, what the front end has chosen when a
  match starts: what the replay's setup reads from a `.WAgame`, and what the
  host screen leaves for a live match.
- `player_choice.hh`, `team_choice.hh`, `alliance_choice.hh`: one of the 13
  player slots, one of the 6 team selectors and the recorded turn order. A
  team's flag and gravestone pictures are part of the request because the
  team selection copies them into the roster records, so they are block
  bytes.
- `land_facts.hh`: `LandFacts`, what the simulation takes from `land.dat`.
  The art is drawing and stays out.
- `game_data.hh`: `GameData`, the sprites' timings and the collision shapes.
- `setup_blocker.hh`, `setup_stop.hh`: why and where the setup stopped. A
  kind of match the setup does not play is refused, not approximated.

**What the machine decides.** `host_switches.hh`: `HostSwitches` holds the
inputs that neither the scheme nor a replay's header gives. Each either
equals WA.exe's default on every machine or reaches no hashed byte.

| Input | Read by | What it is |
|---|---|---|
| `/rwemu=`, `/pxbugemu=` | the scheme's expansion, only when the match plays a recording | Also the registry options EmulateRubberWorm (default 1) and EmulateProjectXBugs (default 0), which the game writes from the registry as it starts. They give the block's emulation bytes, from `pixel_bug` to `early_emulation` |
| `from_wormnet` | the team selection | While set, a byte of each player slot goes to its roster record |
| the display | the settle rule of a played recording, the pacing | The match is drawn, under /play and on every machine |
| the weapon rows' special slots | the alliances' weapon rows | A fresh process's values: the special-slot list starts empty (-1) and the 22 slot records are zero |
| two bytes of the front end's state | the scheme's expansion | The header writes their low byte; the upper bytes have no effect |
| the Gfx archive (Gfx0, Gfx1 or Gfx) | the sprites' timings, the shapes | All three give the same timings and shapes, so it is the caller's choice and not a switch |
| the music picks, the options and the paths past `local_player` | presentation | Masked when two blocks are compared (section 6.7) |

### 4.6 wh-sim setup: the pre-match (request to block)

The pre-match functions work in place on `PreMatch` (`pre_match.hh`): the
settings block, the active scheme (the expansion edits it, and the weapon
rows read it after), the rolling seed, the count of earlier games and the
alliances' stocked weapons.

| Header | What it does |
|---|---|
| `worker_stores.hh`, `begin_pre_match` | the replay setup's own stores (steps 2a and 2b) |
| `team_selection.hh` | the teams and the scheme (step 2c) |
| `scheme_expansion.hh` | the scheme expanded into the block, ending with the logic version's compatibility overrides (step 2d) |
| `alliance_order.hh` | the alliance draw, the recorded order and the seed roll (steps 2e and 2f) |
| `alliance_weapon_rows.hh` | the alliances' weapon rows (step 2f) |
| `prepare_settings.hh` | all of the above in the replay setup's order, up to the land |
| `land_limits.hh` | the land builder's gates |
| `settings_finish.hh` | `indestructible_border`, then the teams' flags fixed up (step 2g) |

### 4.7 wh-sim setup: the construction (block to state)

`built_match.hh`: `BuiltMatch` is the match's state and the settings block.
The match data's last setup edits the block on the way, so the edited block
is part of the result.

| Header | Points | What it does |
|---|---|---|
| `match_world.hh`, `init_match_world` | S1 to S2 | the engine's playback store and the simulation part of the match's subsystems |
| `landscape_setup.hh` | within S1 to S2 | the landscape: the collision mask with the rows from the water line down cleared; and the spawn keys |
| `collision_shapes.hh` | within S1 to S2 | the shapes cut out of `masks.img` and the aim arrows |
| `version_compat_flags.hh` | within S1 to S2 | the compatibility flags each logic version sets |
| `finalize.hh`, `finalize_match_data` | S2 to S3 | the match data's last setup, up to the manager's construction |
| `map_border.hh` | within S2 to S3 | the map's border, painted into the mask |
| `participant_rules.hh` | S1 to S2, S2 to S3 | the compatibility flags and the participants' traits |
| `weapon_table.hh` | within S2 to S3 | the weapon table and each weapon's availability |
| `match_objects.hh`, `construct_objects` | S3 to S4 | the manager's construction and the rest of the setup: the tree in the manager's order, the scheduler's cursors, the placement wait |

Each kind's constructor is private to the library, one file per kind in its
own area under `src/`, so `construct_objects` reads as WA.exe's order and
nothing else.

### 4.8 wh-sim: the checksum

`checksum/match_checksum.hh`: `match_checksum`, the hash of the stream's
hashed record plus the hash of the collision mask. Before the first step it
is command 9. At every sync point it is the value of command 8.

The mask is one bit a pixel. Below logic version 33 WA.exe adds the art,
which is one reason replays below 33 are not supported
([rules.md](../rules.md), rule 10).

### 4.9 The glue

`wh-match-setup` (`code/engine/match-setup`):

- `game_data_loader.hh`, `load_game_data`: the archives into `GameData`,
  through `assets::match_glyph_timings` and `sim::setup::build_collision_shapes`.
- `match_land.hh`, `build_land` and `read_land_facts`: the map stage. The
  land's builder writes `data\land.dat`, and the match reads it back.
- `match_setup.hh`, `set_up_match`: the whole setup in /play's order. The
  pre-match (`prepare_settings`), the land (the gates and `land.dat`), the
  settings after the land (`finish_settings`), the game data, the
  construction (`init_match_world`, `finalize_match_data`,
  `construct_objects`) and the start checksum. `SetupTrace` keeps every
  stage's result, for a comparison with WA.exe's state at each point.
- `game_schemes.hh`, `game_builtin_schemes`: the game's built-in schemes, read
  from the SCHEMES resources of the player's WA.exe
  (`assets::BuiltinSchemes`). Every request below that can name a built-in
  takes them.
- `live_request.hh` and `online_request.hh`: the request of an offline match
  and of an online round, as WA.exe's screens leave it for the launch.
- `replay_request.hh`, `request_from_header`: what the replay's setup reads
  from a replay's header chunk, as a request. Field copies, and the scheme
  through `assets::scheme_from_replay`.
- `replay_map.hh`, `map_request` and `land_source`: the map descriptor as the
  replay's setup stores it and as the land's builder builds from it.
- `replay_speech.hh`, `speech_places` of a header: where a replay's teams'
  speech banks are.

`wh::filesystem::GameFolder` (`wh-filesystem`) is the only place the setup
touches a disk: the game's files by WA.exe's relative paths, matched without
regard to case.

## 5. What each piece takes and gives

| Piece | Takes | Gives | Reads besides |
|---|---|---|---|
| `request_from_header` | the header, `HostSwitches`, the game's `BuiltinSchemes` | `MatchRequest` | the default extended options (wh-assets) |
| `prepare_settings` | `MatchRequest` | `PreMatch`, through the seed roll | the scheme tables (setup/scheme_tables_data.cc) |
| `land_limits` | `MatchRequest`, `PreMatch` | `LandLimits` | nothing |
| `build_land` | `LandSource`, `LandLimits`, `GameFolder` | `land.dat`'s bytes, `LandFacts`, `MapChoice` | the theme's archive, the water archive |
| `finish_settings` | `MapChoice`, `PreMatch` | the S1 block | nothing |
| `load_game_data` | `GameFolder`, the archive choice, the theme, the version | `GameData` | the Gfx, water and level archives |
| `init_match_world` | the S1 block, `LandFacts`, `GameData`, `HostSwitches` | `BuiltMatch` at S2 | nothing |
| `finalize_match_data` | `BuiltMatch` at S2 | at S3 | the built-in weapon definitions (setup/weapon_defaults.cc) |
| `construct_objects` | `BuiltMatch` at S3 | at S4 | nothing |
| `match_checksum` | `MatchState` | command 9 | nothing |

Each stage needs only the stage before it. The construction needs a block,
the land facts and the game data, which a recording holds. The pre-match
needs a request, which a header gives. The land builder needs a map, its
limits and the archives.

## 6. How each piece is checked

### 6.1 Three kinds of check

1. **One step against WA.exe's.** WA.exe's own step runs on the same inputs,
   and every output byte is compared. This reaches version branches no
   recording reaches.
2. **Checkpoints.** WA.exe's state at one point goes in, and WA.exe's state
   at the next must come out, region by region, with `settings_fields()` and
   the state's layout naming the first difference. They check the order of
   work between steps: the generator's draws in tree order, the handles the
   worms take, the lists. They run from the recordings.
3. **The start checksum.** One number per replay. It is the acceptance test
   of the whole chain and a poor diagnostic, because several things never
   reach it: the plain fields and the unhashed record, the transient values,
   the weapon table, the timings and the shapes, the spawn keys and the
   placement generator. A mistake there shows thousands of frames later, so
   the checkpoints check those first.

The checks against WA.exe's own steps (the first kind, 6.3 and 6.4) were
made while the code was written. They need the original game running, so
they are not among the repository's tests and cannot be run again from it.
The checkpoints and the start checksum run from the datasets
([../testing.md](../testing.md)).

### 6.2 The recording's checkpoints

A recording (`wh/sim/recording/recording.hh`) is a match WA.exe played,
written as it played. From format 4 it carries WA.exe's state at the
points:

| Field | Point | Used by |
|---|---|---|
| `origin`: the match's name, or the replay's file name and SHA-256 | | reports |
| `host` (`HostSwitches`) | | the construction in the tests |
| `replay`: the header chunk, the container format, the map block | | the pre-match from the file |
| `worker`: the block, the active scheme, the rolling seed, land.dat's SHA-256 | S0 | `prepare_settings` and `finish_settings`; the land builder |
| `launch_settings`: the 0xDC00 block | S1 | every construction test's input |
| `land` (`LandFacts`) | S1 | every construction test |
| `before_finalize`: a `Checkpoint` of regions, values, the landscape and the spawn keys | S2 | `init_match_world` |
| `before_tree`: a `Checkpoint` | S3 | `finalize_match_data`, `construct_objects` |
| `scheme`, `setup_fields`, `glyphs`, `shapes`, `weapons`, `initial` | S4 | the construction's result; `scheme` is the block after the setup |
| `start_fingerprint`, `start_checksum` | S4, S5 | `match_checksum` |
| per step, `sync` {frame, hash} | | the checksum at every sync point |

A checkpoint is generic: named regions and named values. The region names
are constants in `recording.hh` (`regions::SETTINGS`, `SETUP_FIELDS`,
`FRAME_BLOCK`, `HANDLES`, `RANDOM_BLOCK`, `TEAM_REGION`, `ALLIANCE_TURNS`,
`WORLD_WIND`, `WORLD_SETTLE`, `LIVE_BLOCK`, `WEAPON_TABLE`).
`WEAPON_SPAWN_FLAGS` is named too, but WA.exe's stream has no such region,
so no recording carries it.

A map's mask travels four times in a recording (the land, S2, S3, S4), so a
recording of a large map is large.

### 6.3 Checks of one step

The pre-match steps, the land builder's steps, the weapon table, the
participant rules, the sprites' timings, the collision shapes and the spawn
key steps were each compared with WA.exe's own on the same inputs: real
headers and blocks, and generated ones that sweep the version gates with
playback on and off.

Three facts those checks rest on:

- The replay's setup in mode 3 runs the whole pre-match through the seed
  roll, with no test of the mode along the way. So a header can be checked
  without a map.
- The width and signedness of each field of the settings block are those
  the game reads it with. Scheme bytes 0x81, 0x16 and 0xAD are read signed;
  0xC1 is compared as a byte.
- The scheme's strengths are read by a signed index into four tiers of
  five. Before the tiers and past them the game reads zeros, with two
  exceptions where the setup stops (`UNPORTED`): logic version 29, whose
  tiers lie 8 apart, at an index between them or past the last; and 34, 41
  and 42, which read other data, at an index past the tiers.

### 6.4 Every replay's header

For a replay, the library side is `request_from_header`, `prepare_settings`
and `fix_team_flags`. It is compared with WA.exe's state after the replay's
setup ran in mode 3 and the teams' flags were fixed up after it: the block up
to `local_player`, the replay setup's named fields after it (the map
descriptor's and the playback fields), the active scheme, the rolling seed
and the match seed. `indestructible_border` and the land need the map, so
the setup recordings check them. A file the library stops on reports its
`SetupStop`.

### 6.5 The setup recordings

A setup recording is S0 to S5 of one replay under /play, with no steps:
WA.exe stops before the first one. They are part of the project's recordings
([testing.md](../testing.md)), and `tests/sim/match/setup_recordings_tests.cc`
reads them. The recordings of whole matches carry S1 to S5 with their steps;
they go through the front end's launch, so they check the construction only.

The recorder also notes WA.exe's own verdict on command 9: it compares its
start checksum with the file's command 9. A replay WA.exe 3.8.1 itself does
not reproduce (another build's, or one made with a module loaded) is listed
with that reason and is not counted against the setup.

### 6.6 The start checksum

- `match_checksum` of a recording's starting state equals its
  `start_checksum`, and the construction from S1 gives the same number
  (`tests/sim/checksum/`).
- `wh::match_setup::set_up_match` from a replay's header chunk and map block
  alone gives land.dat's facts, the S1 block (section 6.7's ranges) and
  command 9 as WA.exe has them (`tests/match-setup/match_setup_tests.cc`,
  which needs the game's folder).
- `wh-sim-replay` (`code/tools`) plays a `.WAgame` and reports the first
  checksum that differs.

### 6.7 Comparing settings blocks

- **Up to `local_player`** the block is compared whole. The replay's setup
  clears it, so every byte there is the replay's.
- **After it**, only the named fields the setup writes are compared: the
  map's and playback fields, `indestructible_border`, `local_player` and the
  emulation bytes. Every other range is masked. Each mask names its writer:
  the music picks and the options after them (the registry's options, and
  16 `rand() % 11 + 1` music picks), the speech name and the playback path.
- The range between `local_player` and `map_descriptor_kind` is the
  process's: at S1 it holds bytes an earlier part of the process left. The
  setup leaves it zero.
- The mask list is part of `settings_fields()`, so the tests and the tools
  share it. A difference outside a mask fails.

## 7. WA.exe's quirks the setup keeps

Each is named in the code where it happens.

- The crate chances are renormalised in the settings block itself, so
  `BuiltMatch::settings` is the edited block.
- `drop_excludes_super_sheep`, `score_spending_blocked` and
  `particle_event_variant` are copied into the match's data in that order,
  the last two crossed from their order in the block.
- A shuffle-bag run is pushed only if all of it fits the bag's 100 entries.
- Bag 4 takes the raw availability below logic version 77, and only "above
  0" from 77.
- The handle registry holds 256 slots below logic version 60 and 1024 from
  60.
- The frame block's first word is 1792 below logic version -1, else 2048.
- A negative water level is clamped from logic version 378.
- The camera ceiling saturates from logic version 287.
- A team record's alliance group is written one record late.
- The decor uses its own generator, seeded 0x12345678, and only on a map
  without a border.
- The weighted pick of a spawn key takes the roll's low 16 bits, and
  `sum << 16` is truncated to 32 bits before the divide.
- A header that counts 0xFFFF earlier games draws the alliances and then
  writes the recorded order over the draw, so the seed still rolls.
- Only the local slot's low byte comes from the header.
- A worm's health is `energy + (u16)(25 * energy * handicap / 100)`.
- The land's builder clamps the map's water percent, not its objects
  percent: a value above 50, below logic version 72, becomes 50, and only for
  old peers. With participants the test is participant 0's build below 29,
  signed. When the match plays a recording, the local participant's build
  decides instead when it is below 0x1B3, and a recording with no local
  participant is always clamped.
- The spawn limit is 32 or 300. It is 300 when, from logic version 59, the
  team selectors in use hold more than 18 worms; otherwise 300 when, from
  58, scheme byte 0x11 is 8 or more or `placed_objects` is neither 0 nor 8.
- With `indestructible_border` set, all four sides of the border are painted
  into the collision mask and the match notes the border. Without it, a
  land.dat with a border gets only its top edge painted. The border is part
  of the hashed mask.
- The mines-and-drums loop carries its counter from one phase into the next.
- A seeded map (descriptor kind -1) ignores its descriptor's seed. The
  generator rolls the match's rolling seed six times: the seed, the object
  seed, the variant, the objects and bridges percents and the theme. It has
  no water and no cavern, and a spawn limit of 32 whatever the gates. The
  replay setup's seeded path jumps past `indestructible_border`, so the block
  keeps the pre-match's value, and it stores 0xF8 in the byte after the map's
  name on the way.
- The spawn keys are used up at S4: a 300-key list of a large map holds a
  few keys when the setup returns.

## 8. What the setup does not reproduce

A comment names each where WA.exe does it.

- `srand(time)` in the expansion and in the terrain object. Nothing draws
  from either afterwards: the generator and the land's builder call no
  `rand`.
- The music picks.
- The speech bank's folder fallback in the team selection, which writes only
  past the settings block. `wh-match-setup`'s `team_speech.hh` gives each
  team's speech place.
- The display, the sound, the speech, the HUD texts, the weapon panel and
  the network state.
- The listeners that write nothing to the stream (kinds 13 and 14).

Nothing in the setup draws. The team pictures travel only as block bytes,
and the team panel is the standings, which keep only what the turn waits on
and the checksum hashes.

## 9. What the setup refuses

`SetupBlocker` (`setup/setup_blocker.hh`) names every reason the setup stops,
and `SetupStop` adds a detail. Among them: a mission (header kinds 2 and 3);
a header below format 3, where the built-in scheme's index is whatever the
process held before; a logic version older than the oldest stream layout the
simulation reads; logic version -2's other manager; and anything WA.exe's
own setup refuses too.
