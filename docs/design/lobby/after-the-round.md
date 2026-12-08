# The lobby after an online round

What a WA.exe 3.8.1 client does on the host's connection once a round it
joined has been played: the screens between rounds, what they send and
take, and how the next round or the next match starts. wh-protocol's
`lobby::Client` follows it (`round_played` and the steps END_SCREEN and
MATCH_OVER); the app plays the rounds
(`code/app/game/src/rounds/online_play.hh`).

## 1. After the round

The first round of a match starts from the client lobby; later rounds start
from the end screen. Both play the round on the lobby's connection, then
decide where to go:

1. The connection is no longer up: the client leaves (the stream closed, the
   network menu shown).
2. The round did not end (end state 0 or 1): the client leaves the game.
3. The match is over (the scheme asks for no wins, or the winner has the
   scheme's wins): the match-over screen.
4. Otherwise the end screen after the first round; after a later one the end
   screen shows itself again and clears every row's ready flag, telling no
   one.

The client counts the round as the offline screen does
(wh::sim::setup::count_round) and also adds a win to the lobby's own team
table: every active team whose colour is the winner's gets one more win.

## 2. The round's winner

The round's winner is a roster index, or -1: none for a round with no top
team, one that did not end (end states 0, 1, 2, 6 to 9) and, with the
snapshot rule, one shorter than 15 seconds or whose turn was shorter than 5.
The screens report the winner's alliance, the colour the team selector gave
the winner's roster record, or -1.

## 3. The end screen

Opening, every row's back flag is cleared, then opcode 49 is sent:

| Opcode | Bytes | Layout |
|---|---|---|
| 49 ROUND_WINNER | 8 | u16 49, u16 0, i32 the winner's alliance or -1 |

Messages, before the lobby's own:

| Opcode | Check | What the client does |
|---|---|---|
| 25 PLAYER_LEFT | 8 bytes or more, row 1-12 | the row and its teams cleared, then its own ready taken back (READY 0 sent when it was set) |
| 30 BACK_TO_LOBBY | the lobby's logic version 67 or more | the host's lobby again, see below |
| 36 RETURN_CALL | none | row 0's back flag set; when its own row's is not, opcode 37 sent |
| 38 RETURNED_ROWS | 16 bytes or more | the 13 back flags from byte 2 |
| 41 QUIT_TAKEN | none | the client leaves |
| others | | the lobby's: chat 0, READY 15, GAME_CLOSED 27, START 28, the map 32, 33, 43 |

| Opcode | Bytes | Layout |
|---|---|---|
| 37 RETURNED | 8 | u16 37, u16 0, i32 the client's row |
| 40 QUITTING | 8 | u16 40, u16 0, i32 the client's row |

The ready button is enabled once every present row is back. With a start
pending it takes the start (its own ready set, the start's seed and logic
version set, the next round launched); otherwise, with every present row
back, it sends READY with its own ready flag flipped and is disabled until
the echo. Leave asks, then sends QUITTING and leaves.

The next round is launched with the settings and the network: the teams and
scheme from the lobby's tables, the stockpiles and the lead alliance
carried, the recording "Online", the rolling seed the START message set.
`wh::sim::setup::next_round_request` builds that launch
(`tests/sim/setup/next_round_tests.cc`).

## 4. The match-over screen

Opening, every row's back flag is cleared, the winner's line shown, the
team statistics updated, then:

| Opcode | Bytes | Layout |
|---|---|---|
| 45 MATCH_WINNER | 8 | u16 45, u16 0, i32 the winner's alliance or -1 |

Messages (a message under 2 bytes, or a short one, ends the pass): chat 0
(3 bytes or more), PLAYER_LEFT 25 (8 bytes or more, row 1-12; no ready taken
back), BACK_TO_LOBBY 30 (no version check), RETURN_CALL 36, RETURNED_ROWS 38
(16 bytes or more). Anything else is ignored. Leave asks and leaves, sending
nothing.

## 5. Back to the host's lobby

On BACK_TO_LOBBY, with the game's window active (else the window flashes,
and the screen waits for it), the lobby is made again: every team's wins
cleared, its own start-pending and ready-button state cleared, and no team
on its way to the host. A team still on its way when the host started went
with the lobby's screen after the round, and the end screens take no echo
of it (TEAM_ADDED is not among their messages). The tables, the scheme and
the map stay as the end screen left them; the next START starts a new
match's first round.

## 6. What the host sends

The host's side is in [hosting.md](hosting.md) (section 13, "After the
round"); `lobby::Host` follows it. In short: after a round it clears every
row's back flag but its own, and every ready flag only after a later round,
not after a match's first. Every 2 seconds, until every present row is
back, it sends RETURN_CALL 36 (8 bytes). On RETURNED it sets that row back
and sends RETURNED_ROWS to everyone. A player whose connection is gone is
back at once and leaves once everyone is back: PLAYER_LEFT, then in the end
screen RETURNED_ROWS and READY 0 for the host when it was ready. On
QUITTING it answers QUIT_TAKEN. BACK_TO_LOBBY (2 bytes) goes once every
present row is back, from the end screen only when every player is 67 or
newer.

## 7. The ready flag after a round

After a match's first round neither side clears a ready flag: the host
clears none, and the client clears none of its own. So a client that was
ready in the lobby is still ready in the end screen: the next START is taken
at once (the lobby's own ready check), and its first press there flips the
flag as it stands.

After a later round both sides clear all 13 flags, each in its own table and
with no READY sent: the host's end screen and the client's. The host's start
button does not look at the flags.

`lobby::Client` (`round_played`) against `lobby::Host` plays this
(`tests/protocol/lobby/host_tests.cc`, "a lobby::Client plays a match with
the host").

## 8. Not settled

- When the client's stream goes back on the lobby channel after the round is
  inferred (the lobby reads channel 1 again), not seen. The host puts every
  player's stream back on channel 1 when it launches the round.
