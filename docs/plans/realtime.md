# Battle royale and realtime: implementation plan

> **Updated after implementation:** Battle Royale A and its hidden phases are
> removed and rule byte 2 is refused. Race now plays as a timed hidden turn
> like Battle Royale B (own move visible, merged replay afterward) with no
> hidden retreat, so rope and weapons stay free for the turn. Battle Royale B
> ends its shared turn as soon as every team taking it is out or finished, and
> merged playback streams one live step per engine frame instead of taking all
> steps in one frame. The earlier notes below describe the original plan.

This plan covers implementing the [battle royale roadmap](../roadmap/battle-royale.md)
in WORMHEAD's own codebase: hidden simultaneous turns, races with rollback, the
zone, and the WORMHEAD rules base they need. It is based on the working
implementation in the parent repository (`Worms/code`, old `wh-sim` /
`wh-engine` / `wh-setup` layout) and the old design documents
(`Worms/docs/plans/realtime.md`, `Worms/code/docs/design/realtime.md`).

The parent implementation is the reference for behaviour, wire formats and
edge cases, but the code here is organized into the new libraries
(`wh-sim`, `wh-match-engine`, `wh-match-setup`, `wh-controls`, `wh-protocol`,
`wh-assets`, `wh-app-*`). Port the rules and the tests, not the file paths.

## Rules every phase keeps

- Worms Armageddon 3.8.1 matches, replays and network games stay byte-identical.
  WORMHEAD rules are gated by one logic version (`WORMHEAD_LOGIC_VERSION`) and
  one predicate (`Rules::wormhead()`).
- Commands remain the simulation's only input. Private turns and rollback are
  handled inside each machine using command streams, never snapshots injected
  into the match.
- Rule state lives beside WA's stream in `MatchState`, is preserved by
  `reload`, and enters `match_checksum` only under the WORMHEAD logic version.
- The renderer only reads the simulation; the codec stays apart from the
  transport; every parser of outside bytes has a fuzz target.
- Every phase is testable offline with synthetic matches, without the game's
  files, and keeps the library gate's coverage, format and tidy checks clean.

## Decisions from the old plan

- Races: rollback with an input delay the player sets (0 to 2 frames) over the
  existing TCP session. Lockstep with a fixed delay is the base rollback uses.
- Battle royale: kind B moves and shoots hidden, with the merged run played
  at normal speed as the turn's replay. Kind A was retired.
- Hidden moves use commit and reveal between players; SHA-256 in `wh-protocol`.
- The zone is crumbling edges plus the existing rising water.

## Phase 0: WORMHEAD rules base (prerequisite)

1. **Logic version and predicate (`wh-sim`).**
   - Add `WORMHEAD_LOGIC_VERSION = 0x10000` and `Rules::wormhead()` to
     `code/engine/sim/include/wh/sim/state/rules.hh`.
   - Cover the cut-off in `tests/sim/state/rules_tests.cc`.
   - Add optional rule state fields to `MatchState`; preserve them in
     `code/engine/sim/src/match/reload.cc`; add them to `match_checksum` only
     under the WORMHEAD predicate.

2. **Rules block (`wh-assets`, `wh-match-setup`).**
   - Reuse the old block layout from
     `Worms/code/libs/setup/include/wh/setup/wormhead_rules.h`: version byte,
     records `FOG=1`, `COMMUNITY=2`, `REALTIME=3`, `ZONE=4`, `LAND=5`,
     little-endian, each kind once.
   - Keep the bytes and plain reader in `wh-assets` beside scheme handling,
     free of `wh-sim` types; convert to sim rule structs in `wh-match-setup`.
   - Tests for every record and refusal, plus a fuzz target with seeds.

3. **Setup plumbing.**
   - Carry rules bytes through `OnlineChoices`, live/offline choices and
     `OnlineRound`.
   - After WA setup runs, apply `enable_realtime` / `enable_zone` in the setup
     path, as old `LiveSession` did before the first engine frame.

4. **Lobby greeting and refusal (`wh-protocol`, `wh-app-wormnet`,
   `wh-app-core`).**
   - Add `WORMHEAD_GREETING` / `WORMHEAD_ANSWER` (old values `0x5748` /
     `0x5749`) to the lobby messages, host/client state machines, tests and
     fuzzers.
   - Host greets before password or accept; WORMHEAD clients answer and keep
     the block; WA.exe clients get `WRONG_PROTOCOL` after 5 s. Games without
     rules stay byte-for-byte unchanged.
   - Plumb `HostOptions.wormhead_rules`, `JoinOptions.plays_wormhead_rules`
     through `HostedLobby` / `JoinedLobby`; show a clear toast when the client
     cannot play the rules.

5. **Recordings.**
   - Put the rules block in a WORMHEAD-only recording container format
     (proposed format 21, which WA.exe cleanly refuses as outside 1 to 20).
   - `wh-protocol` owns the block bytes and the format; `wh-match-setup`
     applies them when opening a recording; `match_engine::play_back` replays
     with the same rules. WA recordings keep format 20.
   - This placement is an open question in `docs/roadmap/wormhead-rules.md`;
     confirm the format with the maintainer before implementing.

## Phase 1: simulation

Port the design from old `code/libs/sim/src/match/realtime.cpp` and
`zone.cpp` into `code/engine/sim`, adapted to the new state layout.

### 1a. Every team plays at once

- Add `wh/sim/state/realtime.hh` and `src/match/realtime.cc`: `RealtimeMode`
  (`RACE`, `HIDDEN_MOVE`, `MOVE_AND_SHOOT`), `RealtimeRule`, `RealtimeState`,
  `HiddenRetreat`, `FinishZone`, `CrateClaim`, `MoveMark`,
  `enable_realtime`, `realtime_plays`, `realtime_turn`, `realtime_players`,
  `realtime_checksum`.
- Hook `manager/turn_start.cc` and `turn_end.cc`: start every other in-play
  team's worm and turn (`NextWorm`, `TurnStarts`, `TurnStarted`), end all of
  them (`TurnEnds`, `WormTurnOver`, `RetreatEnds`).
- Race: a timed hidden turn like kind B, with the clock running and no
  retreat at a weapon put away, so rope and weapons stay free for the turn.
- Hidden modes: the clock runs and its expiry ends all teams; kind B also ends
  the turn once every team taking it is out or finished its retreat; no
  instant replay or ready time.
- Per-team random streams seeded from the match seed and team number; route
  team-owned draws through `src/match/draws.hh`; shared events keep the match
  generator.
- Race finish rectangle: each team's finishing frame, first team wins, ties by
  team order; other teams eliminated.
- Tests: two scripted teams alone and merged, determinism, race finish,
  checksum.

### 1b. Hidden move and kinds A / B

- Hidden move rules: all teams phase through each other, worms phase through
  crates; only the moving tools fire (rope, bungee, parachute, teleport, jet
  pack); mines inert; crates claimed by first touch frame with rotating tie
  order; no instant replay or ready time.
- `MoveMark` each frame; at move end resolve crate claims and move overlapping
  worms apart to the nearest clear point within 16 pixels.
- Kind A: `LOOK_FRAMES = 100`; hidden aim allows aiming, turning, weapon
  choice and settings, refuses walking/jumping, holds the fire key and its
  release frames (`HeldKey`); fire gives held keys on its first frame in team
  order and ends after settle or `FIRE_MOST_FRAMES = 750`.
- Kind B: weapons allowed except steered sheep, low gravity and fast walk;
  shots reach other teams; per-team hidden retreat; mines sense again after
  the move; crates by first touch.
- Hook command refusal/routing in manager/team handling
  (`hidden_move_refuses`, `refused_in_hidden_move`, `start_hidden_retreat`,
  `run_hidden_retreats`).
- Tests: alone equals merged per worm, refused weapons, crate ties, worms
  apart, retreat, kind B bazookas and early finish, race's timed hidden turn.

### 1c. Zone and sized land

- Add `wh/sim/state/zone.hh` and `src/match/zone.cc`: `ZoneRule`, `ZoneState`,
  `ZoneView`, `enable_zone`, `zone_of`, `zone_checksum`.
- Pick the final zone from the match seed among spans holding enough land
  above the water; schedule steps on turn end; clear collision mask columns,
  save terrain undo, emit `ZoneCut`; water rise follows sudden death.
- Add `ZoneCut` to `MatchEvent` and handle it in the match view's land art.
- Keep land sizing (`TerrainSize`, rules record 5) as a later small PR in
  `wh-assets` / `wh-match-setup`.
- Tests: draw, cuts, undo, water, checksum, a four-turn start run.

## Phase 2: engine and network

Port old `code/libs/engine/src/realtime_frame.cpp`, `hidden_script.*`,
`rejoin_point.*` into `wh-match-engine`, and the protocol pieces into
`wh-protocol`.

1. **Realtime link and race rollback.**
   - Extend `wh/match_engine/network.hh` with `RealtimePart`, `AheadStep`,
     `RealtimeLink`, `KeptStep`; extend `EngineOptions` with `realtime_delay`,
     `realtime_window`, `random`, `step_final`, `after_rollback`,
     `keeps_steps`.
   - Add `src/realtime_frame.cc`: per-machine parts merged in player order;
     lockstep when the window is 0; prediction by the peer's last held keys
     up to 8 steps; quiet re-simulation on correction; final-step callbacks;
     checks every 50 frames; time sync; gone-player handling.
   - Integrate dispatch into `network_frame.cc` and `engine.cc`; add
     `Engine::confirmed_match()` and quiet step-retake support.
2. **Hidden turn, commit and reveal.**
   - Port `HiddenMove` and hidden script bytes/digest: private copy playing the
     move with the machine's own part only, shared match waiting at the move
     start; SHA-256 commit of turn, slot, 16-byte salt and script; 768-byte
     reveal pieces; host verdict after all taken/refused/gone or 500 frames;
     merged steps replayed in one frame and told final.
   - Add SHA-256 to `wh-protocol`; `hidden_script.hh` and `rejoin_point.hh` to
     `wh-match-engine`.
3. **Rejoin.**
   - `wh-protocol`: session rejoin (`Rejoining`, `take_back`, control packet 4,
     sequences and statuses) and lobby `RejoinDoor` / `RejoinCall` /
     `point_pieces`.
   - `wh-match-engine`: `Engine::take_back` / `Engine::rejoin`, WHRJ varint
     bytes, `REJOIN_GRACE = 6000` frames.
4. **Command codec at WORMHEAD logic version.**
   - Make `wh-protocol::commands` encode and decode every command at the
     WORMHEAD version, including command 112 blob paths.

## Phase 3: app and front end

1. **Choices and settings.**
   - Host page mode choice (turn by turn, race, battle royale kinds A and B),
     zone choice with defaults; carry rules through `HostedLobby` /
     `JoinedLobby` / `OnlineChoices` / `OnlineRound` / `LocalChoices` and into
     match setup.
   - Add the race input delay setting (0 to 2 frames) to app settings and the
     match settings page.
2. **Input and controls.**
   - Verify `MatchInput`'s per-team producers and focus stacks work when every
     team owns a turn, and hidden turns refuse keys as the sim expects.
3. **Match screen.**
   - Add round HUD: the move/race clock, waiting for others and the race
     winner.
   - Wire `EngineOptions::step_final` and `after_rollback` through
     `game::Match`, `MatchWorld` and `MatchSound`: keep the final land/world
     state for rollback, restore it and reapply ahead-step events; on hidden
     play-out reset the world and sound to the shared base and apply merged
     steps.
   - Port the `RollbackSounds` idea into `wh-audio` / `MatchSound` so loops and
     one-shots converge after a correction.
   - Handle `ZoneCut` in land art, and show the zone's warning line if in
     scope; race finish/winner presentation.

## Phase 4: later items

- **Tuning and bots:** old `wh-bot` (`hidden_turn`, `zone_goal`, arena report)
  has no counterpart here; port separately if solo play with bots is wanted.
- **More than 6 teams:** old code stopped at six (`REALTIME_TEAM_SLOTS = 6`);
  widening team arrays, lobby, session and view is a large separate phase.
- **Viewer data:** old director and kill feed can be added in the match view
  after the core modes play.
- **Sized battle-royale maps:** `TerrainSize` and rules record 5.

## Verification

- Existing replay/parity datasets unchanged; synthetic match tests cover all
  new sim and engine branches at 100% library coverage.
- Fuzz targets for rules blocks, lobby greeting/refusal, hidden scripts,
  rejoin points and lobby rejoin state machines.
- Linked-session tests with latency: rollback produces the same steps and
  commands as lockstep; two machines commit, reveal and take the host's
  verdict; rejoin at the next hidden move works.
- App tests cover mode choices, race delay setting, round/phase display and
  rollback land/sound restoration using fakes and loopback only.
- Desktop manual check on the PC for a real two-machine round and race.
