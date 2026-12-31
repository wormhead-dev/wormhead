# WORMHEAD's own replay file

A match played by [WORMHEAD rules](../../roadmap/wormhead-rules.md) is saved
in a `.WAgame` file of WORMHEAD's own container format. The original game
can't play such a match, and it reads container formats 1 to 20 alone, so it
refuses the file before it reads on. Every other match is saved in format 20,
byte for byte as the original game saves it.

`wh::protocol::wagame` reads and writes the file, `wh-match-setup` turns its
rules into a match and back, and `wh-match-engine` records its commands.

## 1. The file

It is a file of format 20 with one block more, WORMHEAD's part. All numbers
are little-endian.

| Part | Bytes |
|---|---|
| The letters `WA` | 2 |
| The container format, 0x4857: the letters `WH` | 2 |
| The map, as in format 20 | its size (4), then its bytes |
| The header chunk, as in format 20 | its size (4), then its bytes |
| WORMHEAD's part (section 2) | its size (4), then its bytes |
| The commands (section 3) | the rest of the file |

So the file starts with the letters `WAWH`. The container format never
changes, and it is far from 21, the number a next version of the original
game would take. What does change with WORMHEAD is in its part.

The header chunk is the one of a match on one computer: its online byte is 0
for a network match too. The original game's online byte also says how the
original game's own network commands are laid out in the file, and this file
has none of them.

## 2. WORMHEAD's part

| Field | Bytes | What it holds |
|---|---|---|
| Logic version | 4, signed | the logic version of WORMHEAD's own the match was played at, 0x10000 today |
| Online | 1 | 1 for a match played over a network, 0 for one on one computer |
| Rules | its size (4), then its bytes | the match's rules block, as the lobby sends it (`wh/assets/game_files/wormhead_rules.hh`) |
| Later additions | the rest of the part | nothing today |

- **The logic version** says by which version of WORMHEAD's rules the match
  was played. A change to how a match with WORMHEAD rules plays raises
  `sim::WORMHEAD_LOGIC_VERSION`, as the original game raises its own logic
  version, so that a file from before the change isn't played by the new
  rules. A rule that no match played before, such as the rising water, doesn't
  raise it when matches start to play it: no file from before has the rule, and
  a WORMHEAD that doesn't play it refuses the file (section 4). The header
  chunk keeps the original's logic version, which decides how everything else
  in the match plays.
- **Online** is in the file because the number of players doesn't tell. A
  host who plays alone by WORMHEAD rules is in a network match with one
  player, whose rounds wait at a gate (section 3) all the same. By the
  original game's rules that host has no network, and a file of format 20
  with one player is played back without one.
- **The size in front of the part** lets a later version add fields to its
  end. A reader leaves what it doesn't know alone. A field that changes how
  the match plays needs a new logic version as well, so that an older
  WORMHEAD refuses the file instead of playing another match.

## 3. The commands

They are those of format 20, laid out as in a match on one computer, and two
more. No other container format and no network game of the original's carries
these two:

| Command | Its byte | Then |
|---|---|---|
| A round of simultaneous turns opens | 240 | the teams that play it, team 1 as bit 0 (1 byte) |
| A team's time in the round is up | 241 | the team (1 byte) |

In a network match with the turn end "Immediate" the match waits at a gate
before each round, in the playback too, and the round's command 240 opens it.

Every machine of a match saves a file of its own. Their commands differ in
command 12 alone, each machine's own timing report. After a match went out of
sync they also hold the checksums the other machines reported, from the first
round that differed on
([recording-stage.md](../../design/recording-stage.md), "The replay file").

## 4. What is refused

The player is told why a file isn't opened.

| The file | What the player reads |
|---|---|
| A container format that is neither 1 to 20 nor WORMHEAD's | a newer version of WORMHEAD may know it |
| A later logic version of WORMHEAD's, a rules block of a later version, or a rule this version doesn't know | it needs a newer version of WORMHEAD |
| Rules that are known, but that no match plays yet | WORMHEAD doesn't play these rules yet |
| A rules block that doesn't read or that changes nothing, or a logic version of WORMHEAD's below the first | the rules don't read |
| The file ends before its commands; or WORMHEAD's part ends inside a field, has no rules, or its online byte is neither 0 nor 1; or the header chunk doesn't read or has its online byte set | the file is cut off or damaged |
