# Battle royale and simultaneous turns: implementation plan

This plan covers implementing the [battle royale roadmap](../roadmap/battle-royale.md)
in WORMHEAD's own codebase: hidden simultaneous turns, races with rollback, the
rising water, and the WORMHEAD rules base they need. It is based on the working
implementation in the parent repository (`Worms/code`, old `wh-sim` /
`wh-engine` / `wh-setup` layout) and its old design documents for simultaneous
turns and races.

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
- Battle royale: a preset composition, not a separate game mode. It uses
  `STANDARD` victory conditions with `SIMULTANEOUS` turns and its independent
  rules (map zones, community rules, fog of war, optional rising water), with
  hidden simultaneous play using commit and reveal between players; SHA-256
  lives in `wh-protocol`. The same simultaneous turn window composes with a
  race's finish zone and ghost worms.
- The rules compose independent settings: a game mode (standard or race), a
  turn mode (sequential or simultaneous), a turn-end policy
  (immediate or settle), ghost worms, optional map spawn and finish zones,
  community rules, fog of war and an optional rising water schedule. There is
  no shrinking zone.

## Phase 0: WORMHEAD rules base (prerequisite)

1. **Logic version and predicate (`wh-sim`).**
   - Add `WORMHEAD_LOGIC_VERSION = 0x10000` and `Rules::wormhead()` to
     `code/engine/sim/include/wh/sim/state/rules.hh`.
   - Cover the cut-off in `tests/sim/state/rules_tests.cc`.
   - Add optional rule state fields to `MatchState`; preserve them in
     `code/engine/sim/src/match/reload.cc`; add them to `match_checksum` only
     under the WORMHEAD predicate.

2. **Rules block (`wh-assets`, `wh-match-setup`).**
   - Design the block anew in `wh-assets` under version 1: a version byte,
     then records `GAME=1` (game mode, turn mode, turn end, ghost worms),
     `MAP=2` (optional spawn and finish zones), `COMMUNITY=3`, `FOG=4` and
     `WATER=5`, the numbers little-endian, each kind once, with default
     records left out.
   - The reader checks the version, record kinds, uniqueness, lengths, enum
     and flag ranges, the fog and water ranges, and each map zone's
     non-negative coordinates and order. Match setup decides whether a
     combination is playable, such as whether a race has a finish zone or
     whether simultaneous turns can use ghost worms.
   - Keep the bytes and plain reader in `wh-assets` beside scheme handling,
     free of `wh-sim` types; convert to sim rule structs in `wh-match-setup`.
   - Tests for every record, value range and refusal, writer-reader
     agreement, plus a fuzz target with seeds in the new format.

3. **Setup plumbing.**
   - Carry rules bytes through `OnlineChoices`, live/offline choices and
     `OnlineRound`.
   - After WA setup runs, decode and apply the game mode, turn mode, turn-end
     policy, ghost worms, map spawn and finish zones, community rules, fog of
     war and rising water before the first engine frame. Setup refuses
     combinations it cannot play.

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

Port the design from the old sim match's simultaneous-turn code and the water
pieces from `zone.cpp` into `code/engine/sim`, adapted to the composed rules
and the new state layout.

### 1a. Turn modes, turn end and game modes

- Add the simulation state for the game mode (`STANDARD`, `RACE`), turn mode
  (`SEQUENTIAL`, `SIMULTANEOUS`), turn-end policy
  (`IMMEDIATE`, `SETTLE`), ghost worms, map spawn and finish zones, and
  rising water. Sequential play with the default policy follows WA's turn
  order without changing WA matches.
- Hook `manager/turn_start.cc` and `turn_end.cc`: in simultaneous turns, start
  every other in-play team's worm and turn (`NextWorm`, `TurnStarts`,
  `TurnStarted`), end all of them (`TurnEnds`, `WormTurnOver`, `RetreatEnds`).
  Keep the sequential and simultaneous behavior in their own turn-policy
  implementations under `src/turn/`, as implementations of one virtual
  turn-policy interface, with shared manager, weapon and worm code calling
  the policy's operations instead of checking simultaneous state.
- Under `IMMEDIATE`, the next turn starts after the final input frame while
  physics continues. Under `SETTLE`, the next turn waits for physics and
  pending actions to resolve. Both policies compose with either turn mode.
- Ghost worms pass through other worms without knocking them, as an
  independent rule beside the turn mode. A race's finish starts from the `MAP`
  record's finish zone, with each team's finishing frame, the first team
  winning and ties broken by team order.
- `STANDARD` keeps WA's normal victory conditions: the last surviving team or
  surviving alliance wins. Battle royale is a preset composing `STANDARD`,
  `SIMULTANEOUS` turns and its independent rules, not a game-mode value.
- Per-team random streams seeded from the match seed and team number; route
  team-owned draws through `src/match/draws.hh`; shared events keep the match
  generator.
- Tests: two scripted teams alone and merged, both turn modes, both turn-end
  policies, ghost worms, race finish, standard victory, a battle-royale preset
  composition, determinism and checksums.

### 1b. Simultaneous play and hidden input

- Simultaneous turns use the hidden commit/reveal flow from the old plan:
  each team records its move hidden, crates are claimed by first touch with
  rotating tie order, and the merged run plays out as the turn's replay.
- Hook command refusal and routing in manager/team handling
  (`hidden_move_refuses`, `refused_in_hidden_move`, `start_hidden_retreat`,
  `run_hidden_retreats`).
- Handle per-team hidden retreats, crate claims, mines returning to sense
  after the move, and optional held fire keys with the merge's final input
  frame.
- Tests: alone equals merged per worm, crate ties, worms passing through,
  retreat, held fire timing and merged weapons.

### 1c. Rising water and map zones

- Add the simulation state for `WormheadMapRules` and
  `WormheadRisingWaterRule`: spawn and finish zones as map regions in pixels,
  and the water schedule's first turn, interval and rise in pixels.
- Apply the water schedule on turn end using WA's existing water rise, with no
  shrinking zone or terrain cuts. The optional rising water record alone
  changes the schedule; a game without it keeps WA's sudden death water.
- Keep map zone use in setup and the match: race uses the finish zone and
  leaderboard, battle royale may use the spawn zone.
- Tests: spawn and finish regions, water schedule at and around its first
  turn, interval and rise, turn-mode composition, and checksums.

## Phase 2: engine and network

Port the old engine's rollback frame code, `hidden_script.*`,
`rejoin_point.*` into `wh-match-engine`, and the protocol pieces into
`wh-protocol`.

1. **Link layer and race rollback.**
   - Extend `wh/match_engine/network.hh` with `RollbackPart`, `AheadStep`,
     `RollbackLink`, `KeptStep`; extend `EngineOptions` with `rollback_delay`,
     `rollback_window`, `random`, `step_final`, `after_rollback`,
     `keeps_steps`.
   - Add `src/rollback_frame.cc`: per-machine parts merged in player order;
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
   - Host page: game mode (standard, race), turn mode (sequential,
     simultaneous), turn-end policy (immediate, settle), ghost worms, map
     spawn and finish zones, community rules, fog of war and the rising water
     schedule, plus the Battle Royale preset that composes `STANDARD`,
     `SIMULTANEOUS` turns and its independent rules. Defaults leave out the
     WORMHEAD block; carry rules through `HostedLobby` / `JoinedLobby` /
     `OnlineChoices` / `OnlineRound` / `LocalChoices` and into match setup.
   - Add the race input delay setting (0 to 2 frames) to app settings and the
     match settings page.
2. **Input and controls.**
   - Verify `MatchInput`'s per-team producers and focus stacks work when every
     team owns a turn; simultaneous phases refuse keys as the sim expects;
     check held fire key handling at the final input frame.
3. **Match screen.**
   - Add round/phase HUD: move clock, waiting for others, simultaneous phases.
   - Wire `EngineOptions::step_final` and `after_rollback` through
     `game::Match`, `MatchWorld` and `MatchSound`: keep the final land/world
     state for rollback, restore it and reapply ahead-step events; on hidden
     play-out reset the world and sound to the shared base and apply merged
     steps.
   - Port the `RollbackSounds` idea into `wh-audio` / `MatchSound` so loops and
     one-shots converge after a correction.
   - Show the rising water's next rise if in scope; race finish and winner
     presentation.

## Phase 4: later items

- **Tuning and bots:** old `wh-bot` (`hidden_turn`, `zone_goal`, arena report)
  has no counterpart here; port separately if solo play with bots is wanted.
- **More than 6 teams:** old code stopped at six teams;
  widening team arrays, lobby, session and view is a large separate phase.
- **Viewer data:** old director and kill feed can be added in the match view
  after the core modes play.
- **Sized battle-royale maps:** generated map sizing outside the rules block.

## Verification

- Existing replay/parity datasets unchanged; synthetic match tests cover all
  new sim and engine branches at 100% library coverage.
- Fuzz targets for rules blocks (with seeds in the current format), lobby
  greeting/refusal, hidden scripts, rejoin points and lobby rejoin state
  machines.
- Linked-session tests with latency: rollback produces the same steps and
  commands as lockstep; two machines commit, reveal and take the host's
  verdict; rejoin at the next hidden move works.
- App tests cover mode choices, race delay setting, round/phase display and
  rollback land/sound restoration using fakes and loopback only.
- Desktop manual check on the PC for a real two-machine round and race.
