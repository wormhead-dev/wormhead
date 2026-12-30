# The host's lobby

What a WA.exe 3.8.1 host does with the players who connect to it, from the join
request to the lobby they wait in, the start and the screens between rounds.
wh-protocol's `lobby::Host` follows it; `lobby::Client` is the other side (the
client's own story is in the comments of `wh/protocol/lobby/client.hh` and in
[after-the-round.md](after-the-round.md)).

## 1. Connections

The host listens on the game port (17011) with a backlog of 5. It refuses a
connection when none of its six player slots is free. A slot keeps:

- the bytes still to send on the connection;
- whether the connection is up;
- whether the player is in the lobby;
- the join's step: 0, 2 (challenge sent), 3 (password asked), 4 (accepted), 7
  (lobby);
- the logic version from the join request;
- the player's row, -1 for none;
- the nick from the join request (17 bytes);
- the map file's next piece, -1 when it is all sent.

A new slot has the row -1, the version -7 and the next piece -1. Nothing resets
the next piece when a player is accepted.

Every 10 ms the lobby's pass runs. For each slot that is up, it hands what
arrived to the lobby's handler (which first sends a map piece when the slot has
nothing left to send) or to the join's. A slot that is down but still has a row
is a player who left (section 9, "Leaving").

## 2. The local network

A LAN game is hosted on port 17011 under its name, or "nick HH:MM" at the local
time (its first 20 bytes) when none is given, with the password when one is. The
host makes the sockets: the game port's TCP socket (address reuse), and UDP
sockets on 17010 and 17012 (address reuse and broadcasts allowed). It fills the
game's record (188 bytes, wh-protocol's `lan::game_answer`: joinable 1),
broadcasts it to 255.255.255.255:17012 and listens with a backlog of 5.

The 17012 socket's reads go into one 500-byte buffer, and the host acts on its
word at byte 4 (`lan::HostDiscovery`): a query (2001) is answered with the
record, to the sender's address and port, while the game is hosted and not
started. The start marks the game started, clears the record's joinable byte and
broadcasts the record again; the lobby coming back clears the mark, sets the
byte and broadcasts it.

## 3. Listed on WormNET

A WormNET game is listed before its ports open. Hosting from a channel refuses a
game type 5 and a host address that is none, "0.0.0.0" or "127.0.0.1" (message
1353; the address is the options', else the IRC server's word for the host from
its own WHO, else the local address of the HTTP connection), and the channel
scheme's rank gate (1354, 1355). The host-game dialog takes the name (29
letters) and the password (16), and Game.asp's Create goes out:

    Game.asp?Cmd=Create&Name=<name>&HostIP=<address>[:<port>]&Nick=<nick>
        [&Pwd=1]&Chan=<channel, one '#' left out>&Loc=<flag>&Type=<type>

The port is left out when it is 17011. In the name, the host-game dialog turns
ASCII spaces (0x20) into non-breaking spaces (0xA0), which go raw so Game.asp
does not strip them; bytes 0x01 to 0x1F, '#', '+' and a '%' before two hex
digits go as "%XX" of themselves; '"', '&', the apostrophe, '<', '>' and '\\'
as "%10" to "%15"; every other byte raw. The other values go raw. Loc is the
flag's WormNET index (-1 for none), Type 0x64870000 plus the country's two
letters read as a little-endian word. The password is never sent, only whether
there is one.

Every 500 ms the host then looks for the answer: an Error or ServerInformation
header refuses the game; a SetGameId header lists it, and the host keeps the id
(and the SetUserId one) in 40-byte buffers, where an id of 40 bytes or more is
kept as none. Anything else waits until 30 s from the Create have passed. Once
listed, the game's ports open (as on a LAN, the LAN list's port too), the host
QUITs IRC with "Hosting a game:
<name>" and its lobby opens; a join must name the game's id there (see the
join below).

The start and leaving the lobby both take the game off with Game.asp's Close,
from the loading dialog:

    Game.asp?Cmd=Close&GameID=<id>&Name=<name>&HostID=&GuestID=&GameType=0

(a ranked game's ids and type fill the three last values). Game.asp's Failed
(`Game.asp?Cmd=Failed&GameID=<id>&UserID=<user id>`) is for a client reporting
a failed join rather than a host taking its game off the list.

Back in the lobby after a round the game is not listed again (`/open` and
`/reopen` would).

wh-protocol's `wormnet::Listing` (`wh/protocol/wormnet/listing.hh`) implements
the listing sans I/O: Login.asp with an empty name, as the browse list logs in
(keeping the server's cookies, `PlayerLevel` echoed as `UserLevel`, `SetUserId`
echoed as `UserServerIdent`, the `<CONNECT>` IRC server, and the local address
of the connection when the game names none), the address check,
`RequestChannelScheme.asp` for the channel, IRC registration and `JOIN
#<channel>` (retrying taken nicks and falling back to Create if IRC fails), the
Create, `QUIT :Hosting a game: <name>` once listed, the 30 s counted from the
Create, then Close at the start or on leaving. A game left, or timed out,
before its Create came back is taken off with Close once the answer gives its
id (WA.exe has no such case). Its tests answer every request from a script;
it is fuzzed.

The app lists a hosted game through it (`code/app/wormnet`). The IRC
connection it closes behind the QUIT is kept until the line is out, 5 s at
most (`LEAVING_TIME_LIMIT`, the app's own limit): a server that has not taken
the line by then is left without it. Nothing automated contacts a real WormNET
server ([../../rules.md](../../rules.md), rule 11).

## 4. Through WormNAT2

WA.exe has no proxy of its own. Its one trace is its exported
`SetHostingProxyAddressAndPort`, which keeps an address the host's `/url`
command then copies as its `wa://` link in place of the host's own. The
community's WormNAT2 module (wkWormNAT2, WormKit) hosts WA.exe games behind a
router that does not forward the game port. What it does, read from its
behaviour (none of its code is copied):

1. It watches the host's HTTP connection (a `connect` to port 80). On
   Game.asp's Create it takes the HostIP value out (its port, after a ':',
   is the local game port, 17011 when none), and it opens a TCP connection
   to the proxy's control port, proxy.wormnet.net:9301. It sends nothing
   there.
2. The proxy's first 2 bytes are the game's port there, little-endian. The
   Create goes out with `HostIP=proxy.wormnet.net:<port>`, whatever the port,
   and the module hands the same text to `SetHostingProxyAddressAndPort` when
   WA.exe exports it. When the control connection fails, the Create goes out
   with an empty HostIP.
3. Every later 2 bytes on the control connection are a player's port: the
   module connects to the proxy on that port, then to the game on
   127.0.0.1, and carries the bytes both ways (4096 at a time) until either
   side closes, which closes both. It sends nothing first on either. So
   WA.exe takes every proxied player from 127.0.0.1.
4. A Close whose request has a HostIP stops the control connection (WA.exe
   3.8.1's Close has none, so in practice the next Create replaces it).
   The players' connections already carried stay.

The module has no time limits and no retries; a first word of 0 leaves it
waiting forever, and 0xFFFF is its own failure mark. wh-protocol's
`wormnat::Control` (`wh/protocol/wormnat/control.hh`) reads the control
connection, sans I/O: the game's port, the advertised address, the players'
ports in order; a first word of 0 or 0xFFFF lists no game, and a player's
port 0 is no connection. Its tests and fuzzer feed it bytes in any
chunking.

The app's host goes through the proxy when its "Through WormNAT2" switch
is on (`code/app/wormnet/src/server/proxy_link.hh`). Its tests use a
scripted proxy on the loopback address; nothing automated contacts
proxy.wormnet.net.

## 5. The join

The join reads one message; under 2 bytes closes the slot.

- **JOIN (4).** 84 bytes is an older build's request (logic version -4),
  taken at any step. Anything else under 124 bytes, or a request at a step
  other than 0, closes the slot. The logic version is the block's first
  word less 16000000, or -3 when that word is smaller. Then, in order:
  - the players (the host counted) are at the screen's most: GAME_FULL (39);
  - the request must name the host's game when the client is 160 or newer, when
    the game is on WormNET, or when it names one at all; a name that differs
    from the host's (compared over 40 bytes) gets WRONG_GAME_ID (46) and then
    GAME_FULL;
  - the nick must end within 17 bytes, use the allowed characters and be no
    present row's: NICK_REFUSED (10) otherwise;
  - logic version 1 or newer: PASSWORD_REQUIRED (7, step 3) when the game
    has a password, else ACCEPTED {8, 500} (step 4); under 1 the CD
    challenge (34, step 2).

  A refusal puts the step back to 0, so the client may try again.
- **PASSWORD (6).** Under 20 bytes closes; a full game gets GAME_FULL; a
  step other than 3 closes. The password (ending within 17 bytes) equal to
  the game's: ACCEPTED, step 4; else WRONG_PASSWORD (9), step 0.
- **PLAYER_INFO (5).** Under 110 bytes closes; a full game gets GAME_FULL; a
  step other than 4 closes. The host zeroes byte 67 (the blob's last byte),
  rewrites the blob with the slot's logic version and the peer's address
  (`host_version_blob`), and adds the row (the nick must be the join's and no
  other row's, the flag 1-50, the league text under 41 bytes; the first free of
  rows 0-6). A refused row gets NICK_REFUSED. Then, in order:
  1. PLAYER_LIST (11, 1572 bytes): the player's row, the 13 rows, the
     players and the teams;
  2. a TEAM (12) for every team in the lobby;
  3. the scheme: a built-in left as it was loads as BUILTIN_SCHEME (31), and the
     host's own ready flag is taken back (see below); otherwise SCHEME (13) at
     the player's length (section 6);
  4. the map (section 6);
  5. PLAYER_JOINED (14, 112 bytes) to the players already in the lobby;
  6. the slot goes into the lobby (step 7) and every ready flag is cleared (all
     13 rows, the host's too, without a message).
- **CHALLENGE_ANSWER (35)** checks the challenge; **PING (48)** gets
  WRONG_PROTOCOL (47) and step 0.

`lobby::Host` answers no build older than 59: such a request is closed after the
nick check. The CD challenge, the worm-selection lock those builds need (opcode
24) and the scheme options their chat lines set (for versions -7, -5, -3 and -2)
go with them.

## 6. The scheme and the map

SCHEME is {13, 0, the built-in index, the modified byte, the 402-byte body}, cut
to a length that depends on the player:

- a client before 483: 304 bytes;
- a client whose blob's tag 0 is 1026-1049 (extended options that stop
  early): 404;
- otherwise 302 + k, k the last of the extended options 3-109 that is not
  its default, or 304 when none is;
- a build under -1: 228.

The map:

- a map of the library by name: MAP (32, 36 bytes);
- a map file the player can take (a kind of -2 takes 43 or newer, -4 takes 322
  or newer, any other kind is the oldest version that can): over 5120 bytes and
  a player of 5 or newer, the file goes in pieces (the next piece 0; a player
  before 121 is first sent the first team's worm count unchanged, {24, slot, 0},
  which takes back its ready flag); otherwise the next piece is -1 and MAP_FILE
  (33) goes when the message stays under 65000 bytes;
- anything else: the game's built-in default map as MAP_FILE.

A piece (MAP_CHUNK, 43: the file's length, the offset, the piece's length and up
to 5120 bytes) goes in the pass once the slot has nothing more to send; the next
piece is -1 after the last one.

## 7. In the lobby

- **CHAT (0)**, 3 bytes or more: the last byte is zeroed and the line split as
  "TYPE:FROM:TO:TEXT"; FROM must be the slot's row's nick. GLB to "ALL" goes to
  everyone but the sender; SYS to "ALL" whose text starts with the sender's nick
  and a space likewise; PRV goes to the named row's slot. The host's screen
  shows GLB and SYS lines, and PRV lines to the host.
- **READY (15)**, 12 bytes or more, once the map file is all sent: a row under
  13 whose machine is the slot takes the message's byte 4 as its ready flag; the
  message goes to everyone, its zero word cleared.
- **TEAM_REMOVED (16)**: a team named within the message and owned by the slot's
  row is removed (the owner's row's team count goes down by one, a count the
  host never raises for players' teams, so it wraps), every ready flag cleared,
  the message echoed (22 bytes).
- **TEAM_ADDED (26)**, 3456 bytes or more, owned by the slot's row, its three
  texts ending in time: no free team slot or more than 6 teams gets TEAM_REFUSED
  (42); a name in use gets nothing. Otherwise every ready flag is cleared, the
  team takes the owner's first team's colour or the first free one, the lobby's
  worm count (3 for 0 or -1), and the message goes to everyone (zero word
  cleared). A ranked WormNET game also refuses a player's second team.

## 8. The host's ready flag

Row 0's ready flag. The host's button turns it over once a team is in the lobby
and sends {15, 0, flag, 0} to everyone. It is taken back, with {15, 0, 0, 0} to
everyone, when it is set: on a joining player's built-in scheme and when a
player leaves.

## 9. Leaving

The pass finds a slot that is down with a row whose machine is the slot
("Dangling Machine ID" is reported otherwise): the row's teams are
removed, the row cleared, the players counted down, PLAYER_LEFT {25, row}
sent to everyone, the host's ready flag taken back, every ready flag
cleared.

## 10. The host's own changes

Every change below but the chat clears every ready flag without a message and
goes to every player.

- **A team of the host's** (a click in its team list): refused (a sound only)
  with no free team slot, more than 6 teams or a team of its name in the lobby;
  a ranked game also refuses the host's second team. Otherwise the team goes
  into the first free slot: its owner -20 times its computer level (0 for a
  human team), the colour of the host's first team or the first free one, the
  lobby's worm count (3 for 0 or -1), handicap 0, and its place in the team
  list. The listed team is marked brought. The message is TEAM_ADDED in the
  client's layout (the place at byte 294, the team weapon sign-extended at 296;
  byte 295 is never written, so its value is unset),
  its owner word 0 for a slot before 476. Nothing counts the host's row's teams.
- **Any team taken out**: TEAM_REMOVED {16, 0, the name} at 22 bytes (the bytes
  after the name's end are never written either), then the owner's row counts
  one team less.
- **A player sent away** (rows 1-12): GAME_CLOSED {27} to the row's machine and
  the slot closed; the pass then takes the player out as one who left.
- **A team's colour**: {22, 0, team, step}. A step past 0 or 5 does nothing
  unless the control asks to go round; then it wraps (under 0 gives 5, over 5
  gives 0). In a ranked game, or with a 1.0 player, every team of the owner
  takes it (and players before 322 are told team by team, opcode 50 from 322).
- **A team's handicap**: {23, 0, team, step}, -1 to 1, past an end only going
  round (under -1 gives 1, over 1 gives -1).
- **A team's worms**: {24, 0, team, step} when the count stays 1-8 and the
  lobby's worms plus the step stay at 48 or fewer. Past 18 worms a player of a
  build of 59-61 that joined with a password, or older, is shown one worm a team
  instead.
- **The options** (worm energy, round time, turn time, worm select, wins, worm
  placement), only when no scheme is fixed for the game: the scheme's byte set
  and the scheme marked changed, then {op, 0, value} at 8 bytes: the byte
  zero-extended for worm energy, sign-extended for the others. Worm select and
  wins work out again which is the oldest version that can play the scheme.
- **The scheme** (under the same check): a built-in is loaded and goes as
  BUILTIN_SCHEME {31, 0, index}; a file (User\Schemes) as SCHEME to every player
  at the player's length.
- **The map**: sent to every player as for one who joins; a map of the library
  goes as MAP. The pieces come from one buffer that a file's pieces fill when
  they start for a player; a map of the library leaves it and every player's
  next piece alone, so pieces under way go on from the old file. A slot keeps
  its next piece when its player leaves.
- **Chat**: {0, 0, the line} to every player and shown; a line can also go to
  one machine only, not shown.

## 11. The start button

First, no team (or no player) cannot start. A present row that is not ready
cannot start when there are other players; the host alone may start without
being ready. Every present row must be loaded, at least one must have a team (or
the host a computer team), and one alliance must be in. Otherwise the button
stays grey.

Then over rows 1-12 that are in, by each slot's logic version v:

- the version played is the smallest v, 500 at most; 301-307 play 7 older; then
  a table with an entry for each version (501 of them) is walked down from there
  to the first entry of 0 or 1;
- a player who cannot play the map or the scheme (-2 from 43, -4 from 322,
  otherwise v at least that version), a player before 476 with a host's computer
  team in, or a player shown one worm a team blocks the start (the host is shown
  who);
- v = 80 (3.6.28.22) together with any v under 80 refuses the start;
- otherwise 80-83 play 79 when the scheme has the laser sight (its ammunition at
  byte 0xC8, or utility crates at byte 0x10 read as a signed byte above 0); the
  29/30 rule and the 1.0 and 3.0 notes need versions under 59.

The text it builds goes to the players as a "SYS:host:ALL:" line once and shows
on the host's screen.

WORMHEAD adds one rule of its own, which the original game does not have: while
the lobby's WORMHEAD rules give simultaneous turns, a player with more than one
team in the lobby blocks the start, and the host is shown who. A round of
simultaneous turns plays one team of each player, the first still in play
([recording-stage.md](../recording-stage.md)), so a second team would stand
still until the first is out. `HostedLobby::start_state` lists those players
and `HostedLobby::start` refuses with them; nothing of it goes on the wire.

A lobby with WORMHEAD rules also waits for every player's answer to a change
of them. A player's game answers by itself as soon as the change arrives, and
until then the player cannot be ready, so the start stays off. A game that
owes an answer and has given none for 2 s (`RULES_ANSWER_GRACE`) stands still
or is gone. The 2 s run from the change, and again from each answer while more
are owed, so a game that is only behind a host changing the rules quickly is
not counted. `lobby::Host::rows_late_with_rules` gives those rows,
`HostedLobby::start_state` names their players, and the host's page says who
has not confirmed the new rules where it would say whom it waits for. Nobody
is sent away for it: the host waits, or takes the player out.

## 12. The start

The listener closes and the lobby's timers stop. On WormNET the game is taken
off the list (a loading dialog). Under logic version 121, a scheme with a value
those builds lack (unsigned bytes: 6 over 1, 8 over 2 with 0x18, 0xD over 1, 0xA
or 0xB over 3, 0x11 3-4 or 6-7, 0x13 over 1, 0x12 over 4, 5 over 1) goes again
to every player before 121 with {15, 0, 1, the player's row} after it. Then
START {28, 0, the seed, 'GSAW', the logic version} to every player; from 59 a
slot up but not in the lobby is closed, and every other player is from then on
shown every worm. The host then waits while any connection still holds bytes (at
most 600 times 100 ms) and plays the round on the lobby's connections.

A host who starts with nobody else in the lobby has no connection, and the
round then has no network. What goes by the network is then as in a match on
one computer: the Invisibility is withheld, a turn can end with its instant
replay, and the match waits while the Escape menu or the chat line is open. The
menu still has an online round's lines: the lobby's start takes "Force Sudden
Death" and "Draw This Round" out of it however many play. The recording is an
"Online" one all the same, with one player in it, and a match of one player is
played back without a network. A later round is played so too once every other
player has left. A round with WORMHEAD rules has a network however many play it
([wormhead_replay.md](../../formats/protocol/wormhead_replay.md), section 2).
`wh::match_setup::online_request` says which of the two a round is.

The seed is the one the game picks for the map, when the map is set and when the
game comes back to its lobby (`wh::match_setup::named_map_seed`). Every machine
builds the map's land from that seed and starts the round with it rolled once,
as the land's loading leaves it, before the match records it and draws the
alliances (`wh::match_setup::online_request`).

`lobby::Host` hosts no computer teams, no ranked game, no extra options
(BattyRope, 150% speed and the rest) and sends no SYS notes; every player it
takes is treated as one shown every worm.

## 13. After the round

The host plays the round from the lobby for a match's first round, and from the
end screen for a later one. After the round every slot's stream reads the
lobby's channel again, and unless the match is over, the round's win is added to
the lobby's teams as the client does ([after-the-round.md](after-the-round.md)).
Then:

- the round did not end (end state 0 or 1): every connection is closed, nothing
  sent, and the host's screen goes;
- the match goes on: the end screen after the first round; after a later one the
  end screen stays and clears every ready flag (no message), which the first
  round does not;
- otherwise the match-over screen, which also updates the team statistics.

Both screens open with every row's back flag cleared but row 0's, and start the
10 ms pass and the return call. Nothing is sent at the opening.

**The return call**, every 2 s: while a present row is not back, RETURN_CALL
{36, 0, 0} (8 bytes) to every player; once every row is back it stops.

**The end screen's messages:**

- RETURNED (37), 8 bytes or more: the row in the word (any row under 13, signed:
  a negative one writes outside WA.exe's table of rows; `lobby::Host` leaves it
  alone) is back; once every row is, the return call stops; RETURNED_ROWS {38,
  the 13 back flags} (16 bytes) to every player either way;
- QUITTING (40): QUIT_TAKEN {41, 0, 0} (8 bytes) to that player (a ranked
  game also records the result);
- anything else as in the lobby: CHAT and READY. TEAM_ADDED and TEAM_REMOVED are
  not handled.

**The match-over screen's messages:** CHAT of 3 bytes or more goes to every
other player with its last byte zeroed and is shown, with no check of its type
or sender; RETURNED as in the end screen. Nothing else.

**The pass.** A player whose connection is gone is back at once; it leaves once
every present row is back: its row taken off the slot, its teams out, the row
cleared, one player fewer, PLAYER_LEFT {25, row} to every player. The end screen
then sends RETURNED_ROWS and, when the host was ready, clears it with READY {15,
0, 0, 0}; the match-over screen sends neither. No ready flag is cleared
otherwise. The end screen's pass also sends map pieces; the match-over screen's
does not.

**The end screen's start button**, enabled once every present row is back: START
{28, 0, the seed (the rolling seed the round left), 'GSAW', the match's logic
version} to every player, the pass stopped, and the round played as after the
lobby's start.

**Back to the lobby.** The end screen's button once every row is back and every
present player is logic version 67 or newer; the match-over screen's once every
row is back. Both send BACK_TO_LOBBY {30} (2 bytes) to every player and make the
host's lobby again. The rows, teams, scheme and map stay; every team's wins are
cleared; the listener opens again (and 188 bytes go to UDP port 17012, read as
the LAN announce, not checked); the game is not listed on WormNET again; and
players before 134 are sent a generated map's name again, MAP {32, the name, the
byte after it}, when a map is chosen in the list.

**Leaving between rounds** (after a confirmation): every connection closed,
nothing sent.

`lobby::Host` follows all of it (`take_back`, `round_played`, `return_call`,
`start_next_round`, `back_to_lobby`, `end_game`), without the ranked game
and the statistics.

## 14. Sending

The host sends to every slot that is up and in the lobby, to all of those but
one, or to one machine.

The app (`HostedLobby`) closes the connection of a slot the lobby closed
behind what it still holds for it, such as GAME_CLOSED or a refusal, and keeps
it until those bytes are out, 5 s at most (`LEAVING_TIME_LIMIT`, the app's own
limit): a machine that takes nothing is dropped then.
