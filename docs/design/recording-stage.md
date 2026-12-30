# The Battle Royale recording stage

## 1. Held-action frames

A round's player input is recorded as **held actions per frame**, not as the
commands the controls made while recording. That is what lets the play-out
work against a different match state: if a worm is blown somewhere else, its
held walk or jump still plays from where it landed.

`wh::controls::ActionBits` is one fixed-size set of action bits;
`wh::controls::ActionFrame` is one frame's held actions, repeated strokes, the
pointer motion and the engine frame the controls saw; `ActionLog` is a team's
list of frames. The types are plain fixed values (no pointers, no match state),
so a later round format can encode them without reaching into the controls.
`ActionCapture` samples a live `MatchInput` and `Devices` into a frame. It
reads the action's physical controls without taking their latches, resolves
the binding's modifiers, records the pointer's buttons from the pointer's own
buttons, and marks an action repeated when its control took another stroke.
The stage's weapon panel is the round's own, so each frame the capture's input
follows it (`MatchInput::follow_panel`): while it is open the controls it
shares with the worm are the panel's. A control another context took while it
was down is no action's until it is let go, so the gamepad's button that
picked at the panel does not fire as the panel shuts.

`RecordedInput` plays a log for one team. It builds a synthetic binding with
one control for each action and feeds the recorded held and repeated bits and
pointer motion to a `MatchInput` of its own; the ordinary producers then make
commands against whatever match state is given. Thus `MatchInput`'s latches,
focus stacks, cursor and weapon panel still decide the commands; only the
player's input comes from the log. `MatchInput::set_only_team` keeps every
other team out of the stage and play-out inputs, those of the same player
too: another team's turn never takes the keyboard or the cursor from the
recorded one. A key held since before the round began is no new press. Its
`keys()` reads the
current frame before or after `produce()`: `produce()` moves the frame only
when the next input is applied, so keys after a step keep that step's cursor.

## 2. The private copy

`wh::game::RecordingStage` owns the stage's private picture from the round's
start:

- the match state is value-copied directly, so every `ObjectId` stays
  aligned with `MatchTransient`, `MatchView` and `ClassicDirector` instead of
  being renumbered by `sim::read_state`;
- `MatchResources::clone_for_stage` shares the immutable art, language and sky
  gradient, and makes the text pictures, weapon panel picture, Escape menu and
  chat panel its own;
- `MatchWorld::clone_for_stage` copies the view and display state, and
  `MatchLand::keep` / `put_back` carry the full land art, collision and display
  masks and the sky-shadow terrain tracking (not the instant replay's smaller
  terrain undo);
- `MatchSound::copy` shares the loaded bank and copies the mixer, voices,
  followed sounds, ambience, music stream and director state, so the copy
  starts where the real sound was.

Only one team supplies commands in the private copy: the local player's first
team in play (`sim::round_team`). A team that has lost, surrendered or has no
worm alive is passed over; a player with no team in play records nothing and
commits an empty input. The real `Engine`, `MatchWorld`, `MatchResources` and
`MatchSound` are never advanced or changed while the stage runs, so ending the
stage restores the real match, land, view and sound exactly.

## 3. Who ends a turn

The simulation does, and nothing else. No clock of the app's or the network's
ends a turn or starts one.

### The gate between two rounds

In a networked simultaneous match with the Immediate turn end the match stops
at a gate just before each turn starts (`sim::RoundGate`): before the turn's
sound, the choice of the worms and every event of the turn's start. Two
commands act on it:

- `OPEN_ROUND` starts the turn. It names the teams that go on with it. Every
  team in play starts its turn, so the wind and the worms are the same
  whichever teams go on; the others end theirs at once, with nothing said.
- `TURN_TIME_UP` says that one team's time is up although its clock has some
  left.

The gate is part of the match's checksum and of its saved state. No other
match has one: Settle, sequential turns, offline matches and Worms Armageddon's
own play as before.

The stage and the play-out both begin from the match waiting at the gate and
open the round with the same command (`RoundOpening`), then build the controls
in the same way (`round_controls`). So a team's controls hear the same turn
start in both, and turn the same frames into the same commands: until another
player's shot interferes, the play-out shows the turn as its player saw it.

### What the controls keep from round to round

A `MatchInput` remembers what the match told it: that the worm's weapon took
the cursor and where the cursor is, that the weapon panel is open, that a
detonation is owed. The match says such a thing once, so controls made new for
every round would not know it. Under Settle, where a turn runs over several
rounds, a Teleport picked in one round could then not be clicked in the next.

So a team's controls are made once, for its first round, and kept
(`TeamControls`, which the match owns). A play-out ends by handing over what it
left of each team's controls (`RoundPlayback::keep`), and the next stage and
the next play-out both start from a copy of that with a new log
(`RecordedInput::restart`, every key let go). A team that sends no frames in a
round still has its controls in the play-out: they make no command and hear
the match (`RecordedInput::listen`), so they are current when the team plays
again. The stage's own controls are never kept. What the next round starts
from is always what the play-out left, which is the same on every machine.

### Everybody's own luck and effects

A player records alone, and the play-out has all of the teams in it at once. So
nothing a team does may change what is only another's:

- **Chance.** The game has one generator of random numbers, and every worm that
  scratches its head moves it on. In a match with a gate every object of the
  match (a worm, a projectile, a mine, the match's manager) draws from numbers
  of its own instead. It gets them as the round opens, from one draw of the
  match's generator, and an object made during the round gets its own from the
  object that made it. So an Uzi's bullets and a cluster bomb's bomblets fly in
  the play-out as they did in the recording, whatever the other teams, the mines
  left over from the last round or anything that is nobody's draws meanwhile.
  One set of numbers for each team would not be enough: another team may hit a
  team's idle worm or old mine in the play-out, which then draws more or less
  than it did in the recording.
- **Things at rest.** The game looks at a worm or a mine that lies still only
  every thirteenth frame, by its place among everything in the world, to see
  whether the ground under it is gone. Another team's shots change that place. In
  a match with a gate everything at rest is looked at in every frame, so a worm
  begins to fall in the play-out when it did in the recording.
- **Low Gravity and Damage x2.** In the original game they hold for the whole
  match until the turn is over, and only one team has a turn. Here they are
  their team's own until the next round starts. Low Gravity halves the gravity
  for the team's worms and for whatever the team has fired or laid, wherever it
  flies; crates, and anything else that is nobody's, fall as ever. Damage x2
  doubles what the team's weapons do, to whomever they hit. If they held for
  everybody, a grenade thrown under full gravity would miss because somebody
  else had used Low Gravity.

Fast Walk, Laser Sight and Double Time belong to their team in every
simultaneous match. The objects' numbers and the teams' effects are part of the
match's saved state and of its checksum. A match without a gate has the game's
one generator and its effects for the whole match, as the original does.

### What allies can use

In an online Immediate round, before any worm picks a weapon, the match
divides each alliance's ammunition and utilities among its teams that play
the round. A player plays one team a round, the first of their teams still
in play (`sim::round_team`), so a player's second team of the same colour
takes no share while the first plays. The game works out the shares before
a private stage ends the other turns and before the team of a player who
left surrenders in the play-out, so the team of a player who left while
recording still counts and the others' shares stay as their stages had
them. Each ally sees its own share on the weapon panel during its turn. A
panel open for no team's turn shows all the alliance holds. Two allies with
five shots get three and two. The first spare shot goes to the first
playing team in the first combat round, the second in the next, and so on
round the teams that play. The manager counts these rounds, leaving out
manual placement. An endless supply stays endless for each team. Weapon
delays stay with the alliance.

An alliance with one playing team gives it the whole stock. A team that
sits the round out beside a playing ally holds nothing during it. Its turn
begins with the others', on the private stage and in the play-out, and ends
at once in both. It must not take the Double Time or Damage x2 the playing
team recorded with. What it picks up from a crate is its own until the round
ends. A team with no ally in play has no share and uses the alliance's stock
as before.

A crate adds to the collecting team's share. Double Time, Damage x2,
Crate Spy and Crate Shower take effect for the team that holds them. Each
shower has its own clock and draws from its team's random numbers, so two
showers can run together. When the last turn ends, all unused shares and
pickups return to the alliance, including those of a team that has left.
If the last worm of an alliance leaves a weapons crate, it draws on the
whole alliance's remaining stock. The shares and showers are saved and
checksummed with the gate. Between rounds the checksum covers the pooled
stock and the manager's turn number.

### A team's own clock

Under Immediate each team's turn runs out by itself, so each has a clock of its
own (`SimultaneousTeamTurn`): the hot seat delay holds it, Double Time doubles
it and a time crate adds to it. The recording ends when the private match ends
the team's turn, its retreat included. A turn of 45 seconds gives 45 seconds,
and a turn that ends early, by a shot, by an injury or by Skip Go, ends the
recording there. Where the rules let a hurt worm keep its turn, a worm left
without health has its turn until it lies still, even if another team's worm
is still moving. It cannot act again once it has landed.

The countdown on the screen shows the team's own clock (`round_time_left_ms`).
While neither the turn's clock nor the retreat's runs, as with a shot in the
air, it shows no number.

The match itself draws that line, in the game's font and box: "Recording: 12s",
"Recording" without a number, or "Waiting for the others" once the turn is
sent. The app hands the words to the match (`Match::show_wormhead_phase`), and the
match view puts them at the top centre, 41 pixels down. That is under a board
of one line, which ends at 38.5 when an instant replay pushes it. Where the
board has two lines, or a team's ready prompt or (in a narrow window) the
replay clock is in the way, the line goes under them. The weapon panel does not
move it: where the two meet in a narrow window, the line is over the panel's
edge, as the board's line is. It is drawn
with either renderer ([rules.md](../rules.md), rule 8), and only in an online
simultaneous match.

A recording also has a longest length, for a turn that never ends and for input
that cannot be trusted. `sim::round_most_frames` works it out from the scheme:
the hot seat delay, four times the turn, two retreats and ten seconds for a
shot in progress. A turn without a time limit counts as 180 seconds, and
placing a worm always fits. The wire's own limit is 15,000 frames, five
minutes. A Settle round lasts the length of the turn, 30 seconds at most.
If a surrender stops a private match sooner, it sends the frames it has.

The play-out has a longest length too, kept by the simulation, so it ends at the
same step on every machine: `sim::round_longest_frames`, the longest recording
and a minute more. The turns still under way then end, whatever their worms are
doing, and a match that is decided ends although something still moves. No
ordinary round comes near it.

### When a log runs out

A team whose frames have all been played has its keys let go, and `TURN_TIME_UP`
ends its time through the way every time-up takes. What the worm is doing is
finished first: a shot charging, winding up or between two of its bursts comes
out. The scheme's retreat follows. No Skip Go is played for anybody.

Under Immediate a team with no recording in the round, as when its machine was
left out, has no such retreat. `OPEN_ROUND` does not name it, so its turn ends
as the round opens and it keeps its Double Time and the other utilities that
work by themselves. A share it has of the alliance's stock goes back unused
when the round ends. A player who was there and pressed nothing does have a
recording, one without frames: the team's time is up as the round opens, and
the scheme's retreat follows. A round that places a worm by hand has only the
placing team's turn, which `OPEN_ROUND` does not end. Without a recording it
lasts until `TURN_TIME_UP`, which comes at once, and the game then places the
worm.

A worm hit by a shot still flying from the turn before loses its turn, as being
hit does in the original game, unless the rules let it keep it. Its player's
recording then ends with that turn.

## 4. From the stage to the play-out

The stage, the submission, the play-out and the next round are one class,
`RoundFlow` (`src/rounds/round_flow.hh` of `wh-app-game`), which the match as
it plays holds (`MatchPlay`, `src/match/match_play.hh`).
`RoundFlow::start_recording_stage` begins the stage,
`RoundFlow::recording_done` says when it is complete, and
`RoundFlow::finish_recording_stage` ends it and returns the local team's
`RoundInput`. `RoundInputs` is the form a round exchange carries. An online
match is handed its round by its session, and the play-out then runs on the
real match from that same round-start state, with the round's number for its
team order. `RoundFlow::play_out` starts the same play-out on a match that no
session feeds. The app plays simultaneous turns online only, so only the tests
of a play-out that need no second machine call it.

The class is private to the library, and the app reaches it only through
`Match::advance`, which in an online match drives the round around each
displayed frame. Before the frame, a round that newly takes commits gets its
stage, or an empty commit at once for a player with nothing to play. After it,
a recording that is done is finished and submitted, and one the round went on
without is discarded. The screen only calls `Match::advance` and asks the
match what to tell the player (`waiting_for_others`, `take_lost_turn`,
`take_new_round_faults`, `take_parted_peers`). The tests reach a match's
`RoundFlow` through `test::MatchAccess::rounds` (`tests/support/game`). A test
that starts, finishes and submits a recording itself advances the match's
frames without that driving, through `test::MatchAccess::advance_frame`.

The stage mirrors a live displayed frame: it samples the local input and
pointer motion once, ticks the display, then runs the engine frames the stage
clock makes due up to the same real-time allowance as live play. Every due
stage step of an open round logs an `ActionFrame` and plays it, through the
same `RecordedInput` the play-out uses; pointer motion, repeated strokes and
elapsed time accumulate across frames with no due step and belong to the next
frame's first logged step only. A recording in which no key was held is sent
without frames, so nobody has to watch it.

`RoundPlayback` owns one `RecordedInput` per team, each going on from what the
last play-out left of it, and merges their commands frame by frame. Within a frame the teams go in a fixed order chosen by the
round number, so the order turns from one round to the next and no team wins
every tie. Its `on_event` forwards each step's events to every team's
controls; the real world and sound follow the real engine's play-out steps as
they do for a live match.

The play-out is over when the match waits at its gate again, with shots of the
turn perhaps still in the air. Under Settle, which has no gate, it is over once
every team's frames have run out and the match has settled. Either way the
match and its sound stay alive so another round can start; only when the engine
stops does the match end.

## 5. The online exchange

Over an online simultaneous match (`wh::protocol::session::RoundExchange`) each
machine records its team in the private stage and commits a domain-separated
SHA-256 digest covering the round, sender, per-round nonce and encoded
`ActionLog` bytes (`round_codec.hh`). It waits for the host's `CLOSE_LIST`, and
sends its reveal in chunks within the session's 1,017-byte frame capacity and
`0x1000` / `0x4000` block queues without dropping blocks. Listed peers whose
reveal fails validation, mismatches its digest, times out or disconnects are
marked as having left on every surviving machine before the play-out starts, and
their teams surrender in it.

### When a leaver's team surrenders

The players who stayed recorded their turns on stages where the leaver's team
was still in the match. It took part in the start of the turn there: the wind
depends on whose worm the turn starts with, and each ally's turn takes one off
the delays of the alliance's weapons. So the turn starts with that team in the
play-out as well, and only then does it surrender. Otherwise a weapon a player
picked while recording could still be waiting out its delay in the play-out.

- **Decided without them.** If the match is over once the leavers are out of it,
  as when the last opponent leaves, their teams surrender in the play-out's first
  step. The simulation's own rule says so (`sim::round_end_query`). No recording is
  played: under Settle a turn may be on, and the match sees that it is over only
  once everything lies still, so whoever stayed could still kill their own worms.
  Their worms stand still, with every key let go, while the match ends. Nobody
  waits for the length of a recording.
- **Immediate.** The team has no recording, so `OPEN_ROUND` does not name it and
  its turn ends as the round opens, as it did on the others' stages. It
  surrenders in the next step, before the round's first input. In a round that
  places a worm it surrenders with `OPEN_ROUND`, for the worm to place may be
  its own.
- **Settle.** All teams share the turn's clock, the random numbers and effects
  such as Damage x2, so a surrender in the middle of the recordings would change
  the others' turns. The team stands still, as on the stages, and surrenders once
  every recording has been played. That takes as long as the longest recording,
  30 seconds at most. If the round is over before that, the match makes the teams
  of whoever is gone surrender by itself, as the original game does.

The match and the recordings alone say which step it is, so it is the same step
on every machine.

### One deadline

Machines reach a round at different times and may stop for a while, so the host
does not count a turn's seconds. It closes the commits as soon as everybody has
committed. Until then:

| What happens | What the host does |
|---|---|
| A client plays on, recording or watching the last play-out | It sends `PROGRESS` once a second, and is waited for |
| A client's `PROGRESS` stops for 10 seconds, and nobody else is waited for | The host sends `CLOSING`: stood still |
| A client was never heard in the match | It has 60 seconds, for its loading |
| A client goes on past the longest recording and a minute more | The host sends `CLOSING`: time over |
| A client was left out for standing still | It is not waited for in the next rounds until it is heard again |
| A client disconnects | It is left out at once |

`CLOSING` comes 20 seconds before the list, and what a machine makes of it
depends on why it was sent:

- **Stood still.** The machine is stopped, or it runs without playing. One that
  runs, a minimised one for example, commits what it has recorded at once. One
  that was stopped, by a dialog or a sleeping disk, finds the message when it
  moves again: its first `PROGRESS` takes the closing back, and its player goes
  on with the turn from where it stopped. So a machine may stop for up to half a
  minute without losing anything.
- **Time over.** The round has had its longest time. Everybody still recording
  commits what they have, and nothing takes the closing back.

The 20 seconds are not given a second time to a machine that is still standing
as the round's longest time runs out. A machine that still shows the last
play-out may get a `CLOSING` for the round after it. That it stood still says
nothing about a turn it has not begun, and it ignores that. That the time is over
stays true, so it commits as soon as it begins the round. A reveal may stand
still for the same half a minute. The host counts only new chunks as
progress on a reveal, not `PROGRESS`. After a minute from the list it drops
any peer still sending its recording, even if chunks keep arriving. Both
hold under Settle too.

After the 20 seconds the host sends the list with whoever committed; a machine
left out of it has no recording in the round and stays in the match. Under
Immediate its team then has no turn to play ("When a log runs out", above).
Under Settle, which has no gate, the team keeps any turn it has and stands
still. Its player reads the notice "Your turn was left out". One that stays
stopped is waited for only this once: until it is heard again, the next rounds
go on as soon as everybody else has committed. So a stopped machine holds the
others up for half a minute at most, and a round's recordings together never
take longer than the longest recording, a minute and the 20 seconds.

A client that hears nothing from the host for a minute ends the match with the
host lost. It gives a host that has yet to be heard, as one still loading,
one extra minute for the first `PROGRESS`, under Settle too. A minimised
machine does not record while it is minimised, but its play-outs go on, so
it stays with the others.

A player whose turn a `CLOSING` ended, by a minimised window or by the time
being over, reads "Your turn ended early" and why. Notices are for a player who
is there: none shows, or runs out, while the window is minimised, and several
that come together show one after another.

### Matches that have parted

Each commit carries the checksum of the match as the round began, and the close
list passes them on. Where one differs, both machines log an error with the
round and the checksums, and show the notice "Out of sync" with the players'
names, once in a match.

### The wire's version

Every message and payload begins with the round exchange's version, now 3. A
machine that hears another version marks that peer with the fault "another
version" and reads no more of its bytes.

A recording is stored as the frames that differ from the one before. One that
still outgrows the wire's 256 KB, such as minutes of a mouse in constant
motion, is sent as the longest start of it that fits, and its player reads the
notice "Your turn was cut short" with the seconds that count. A recording that
can't be sent at all is replaced at once by a commit that names no team, so
nobody waits for it. The team has no recording in the round, as if it had been
left out, and its player reads "Your turn was lost".

### Placing worms by hand

With the Immediate turn end and worms placed by hand, each placement is a round
of its own before the first combat. Only the player whose worm is being placed
records; the others commit empty input. Such a round lasts the ten seconds a
placement has, whatever the scheme's turn time, and its recording ends once the
worm is placed. A recording that ends without placing the worm leaves it to the
time running out, which places it. The first combat turn has its whole time.

## 6. Bots

The host of a lobby with WORMHEAD rules can add bots, players the game plays
itself (`wh::app::Bot`). A bot is a player like any other to the host and to
every machine in the match. It joins over a loopback connection, brings one
team, and commits and reveals a recording of its own each round. No rule of
the exchange, the stage or the play-out knows of bots, and a bot reads nothing
of what the others record.

Each bot has a match of its own, which nobody sees. `Match::play_unseen` takes
the place of `Match::show`: the match has no view, no sound and no art, and its
recording stage copies the match state alone (`RecordingStage::start_unseen`).
One thing is still read from the game's files, the line height of the weapon
panel's font. The panel's rows are laid out by it, so a click there picks the
same weapon on every machine only if they all measure alike.

`BotHands` presses the keys and moves the mouse of that match's own `Devices`,
so its turns go through the controls as a person's do. What it does is drawn
from a seed: a walk, a weapon, an aim, a shot, and a walk away.

Bots play simultaneous turns only. In other turn modes a bot isn't ready, which
holds START, and Add a bot is off. It is off too once the game has started,
since the game takes no more connections then.

## 7. Limits

- A player has one team. START refuses a player with several while the lobby's
  rules give simultaneous turns ([hosting.md](lobby/hosting.md)). The
  simulation would play the first of a player's teams still in play in every
  round. The others would keep still, and one with an ally that plays would
  hold none of the alliance's weapons during the round.
- A Crate Shower drops as many crates as the scheme's crate limit, whatever
  already lies on the land. Under Immediate each team has a shower of its
  own, so several showers in one round together drop more crates than the
  limit.
- A reveal has 60 seconds in all, whatever its size. A recording near the
  wire's 262,144 bytes needs about 4.4 KB a second to arrive in time. On a
  slower link the host drops it, and its team surrenders as with any reveal
  that times out.
- Chat text typed during a stage is not part of a team's simulation input.
- Online turns in sequence with the Immediate turn end need none of this: they
  are played in lockstep like any online match, with the next turn starting
  while the last one's shots are still flying.
