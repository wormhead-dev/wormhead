# WORMHEAD rules base

Planned on the [roadmap](../roadmap.md) as the base that every WORMHEAD
rule stands on: [community rules](community-rules.md),
[battle royale](battle-royale.md) and [fog of war](fog-of-war.md). Fog of
war needs only the rules block and the lobby step, and the logic version
too only if its sight goes into the simulation. On its own the base changes
nothing a player sees.

## What it covers

A WORMHEAD rule changes how a match plays. Rule 9 says that may never touch
a match of the original game. So every such rule needs the same four
things:

- a way for the simulation to know it is in a WORMHEAD match;
- a way to carry the rules to every machine in the game;
- a way to keep them in a recording;
- a place for their state in the match.

This page is about those four, built once and shared.

## How it works

### A logic version of WORMHEAD's own

- **The version.** It is a logic version above every one the original game
  knows. Only WORMHEAD's own match setup moves a match to it, after the
  original's setup has run at an original version. No match of the
  original game and no recording of one ever has it.
- **One predicate.** `Rules` gets a single check that every WORMHEAD rule
  asks (architecture principle 5). No rule compares version numbers
  itself.
- **The original's rules play as at their newest.** Every rule that holds
  from some version on holds, and every rule kept only for older versions
  doesn't.
- **Commands keep working.** The online session encodes and decodes each
  command by the logic version (docs/formats/protocol/session.md, section
  1). So the command tables must treat WORMHEAD's version as the newest one
  they know, and a test must cover every command at it.

### The rules block

- **The bytes.** A small block that holds the rules of one game: a version
  byte, then one record per rule the game has, each with its kind and its
  values: the game options (game mode, turn mode, turn end and ghost worms),
  the map's spawn and finish zones, community rules, fog of war and rising
  water. The records are little-endian and each kind appears at most once.
- **The reader** refuses another version, a kind it doesn't know, a record
  twice, a wrong length, an enum, flag or value out of range, or a map zone
  with negative or misordered bounds. A readable block is not necessarily
  playable: match setup checks whether its rules can be combined and applied.
  It reads outside bytes, so it gets a fuzz target (rule 14).
- **Saved beside the scheme.** The original game refuses a `.wsc` file with
  extra bytes. So WORMHEAD's rules for a scheme are saved in their own file
  beside it, a `.wscx` with the same name.

### In the lobby

- **The host greets every player who joins** with the game's rules block,
  before the password or the accept. A WORMHEAD player answers and keeps
  them, or leaves when it can't play them.
- **A player of the original game** never answers, and is turned away with
  a clear reason after a few seconds.
- **A game without WORMHEAD rules** is the original's, byte for byte.

### In a recording

A recording of a match with WORMHEAD rules must carry them. A community rule
ends a turn inside the simulation, so a recording without its rules would
play back differently. Opening such a recording sets the match up with those
rules, at WORMHEAD's logic version when any of them changes how the match
plays. A block that holds only fog of war, worked out in the view, leaves the
match at the original's logic version.

Such a match is saved in a `.WAgame` file of a container format of its own, 21.
The original game reads formats 1 to 20 and refuses any other before it reads
on, so it never plays the match by the wrong rules. The file holds, in this
order, the numbers little-endian:

| Part | Bytes |
|---|---|
| The letters `WA` | 2 |
| The container format, 21 | 2 |
| The map, as in format 20 | its size (4), then its bytes |
| The header chunk, as in format 20 | its size (4), then its bytes |
| The rules block | its size (4), then its bytes |
| The commands | the rest of the file |

The commands are those of format 20 and two more, which no other format and
no network game carries:

| Command | Its byte | Then |
|---|---|---|
| A round of simultaneous turns opens | 240 | the teams that play it, team 1 as bit 0 (1 byte) |
| A team's time in the round is up | 241 | the team (1 byte) |

A file of format 21 whose rules are missing, don't read or can't be played by
this version of WORMHEAD is refused, and the player is told why. Every match
without WORMHEAD rules is still saved in format 20, as the original game saves
it.

### In the match's state

- **Outside the original's layout.** The rules' state sits beside the
  original's state, not inside it, so the original's layout stays byte for
  byte.
- **Kept by the reload and the instant replay,** like the rest of the
  match.
- **In the checksum** only under WORMHEAD's logic version, so every match
  of the original game checksums as before.

## Where it goes

- **The rules block's layout and reader** go in `wh-assets`, beside the
  scheme file's reader, since the scheme file, the lobby and the recording
  all read it. Its fuzz target goes in `fuzz/assets`.
- **The lobby's greeting** is a new message beside the original's lobby
  messages in `wh-protocol`. The host's and the player's side of it go
  where the app runs the lobby today.
- **The recording's block** is written and read with the recording, in
  `wh-protocol`. `wh-protocol` links nothing from the project, so it
  carries the block as plain bytes; `wh-match-setup` and the app's lobby
  hand those bytes to the reader.
- **The match setup** (`wh-match-setup`) turns a rules block into the
  match's rules, as it turns a scheme into them today.
- **The logic version's predicate** and the rules' state are in `wh-sim`,
  behind `Rules`.

## Rules it keeps

- Rule 6 and rule 9: every recording of the original game plays with the
  same checksums. Every online game without WORMHEAD rules is the
  original's on the wire.
- Rule 11: the lobby's tests use loopback and the fakes, never a real
  server.

## Tests

- Every rule of the original game at WORMHEAD's logic version, and every
  command encoded and decoded at it.
- The rules block: each kind, each refusal, and a fuzz target with a seed
  dataset.
- The lobby:
  - a WORMHEAD player gets the rules and keeps them;
  - a fake client of the original game is turned away;
  - a game without rules is unchanged on the wire.
- A recording with rules plays back with the same checksums as the match
  it recorded.
- Every recording of the original game in the dataset plays with the same
  checksums.

## Size

Estimate, with tests:

- the logic version: about 200 lines;
- the rules block, its reader and its fuzz target: about 500;
- the lobby's greeting: about 600;
- recordings: about 400.

## Open questions

- **WormNET.** Should a game with WORMHEAD rules be listed there at all?
  Players of the original game would see it and fail to join. It could be
  listed with a mark in its name, or listed only to WORMHEAD players.
