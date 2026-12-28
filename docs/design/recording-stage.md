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

`RecordedInput` plays a log for one team. It builds a synthetic binding with
one control for each action and feeds the recorded held and repeated bits and
pointer motion to a fresh `MatchInput`; the ordinary producers then make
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

### A team's own clock

Under Immediate each team's turn runs out by itself, so each has a clock of its
own (`SimultaneousTeamTurn`): the hot seat delay holds it, Double Time doubles
it and a time crate adds to it. The recording ends when the private match ends
the team's turn, its retreat included. A turn of 45 seconds gives 45 seconds,
and a turn that ends early, by a shot, by an injury or by Skip Go, ends the
recording there.

A recording also has a longest length, for a turn that never ends and for input
that cannot be trusted. `sim::round_most_frames` works it out from the scheme:
the hot seat delay, four times the turn, two retreats and ten seconds for a
shot in progress. A turn without a time limit counts as 180 seconds, and
placing a worm always fits. The wire's own limit is 15,000 frames, five
minutes. A Settle round keeps its shared length: the turn, 30 seconds at most.

### When a log runs out

A team whose frames have all been played has its keys let go, and `TURN_TIME_UP`
ends its time through the way every time-up takes. What the worm is doing is
finished first: a shot charging, winding up or between two of its bursts comes
out. The scheme's retreat follows. No Skip Go is played for anybody.

A worm hit by a shot still flying from the turn before loses its turn, as being
hit does in the original game, unless the rules let it keep it. Its player's
recording then ends with that turn.

## 4. From the stage to the play-out

`Match::start_recording_stage` begins the stage, `Match::recording_done` says
when it is complete, and `Match::finish_recording_stage` ends it and returns
the local team's `RoundInput`. `RoundInputs` is the form a round exchange
carries. `Match::play_out` starts the play-out on the real match from that same
round-start state, with a round number for its team order.

The stage mirrors a live displayed frame: it samples the local input and
pointer motion once, ticks the display, then runs the engine frames the stage
clock makes due up to the same real-time allowance as live play. Every due
stage step of an open round logs an `ActionFrame` and plays it, through the
same `RecordedInput` the play-out uses; pointer motion, repeated strokes and
elapsed time accumulate across frames with no due step and belong to the next
frame's first logged step only. A recording in which no key was held is sent
without frames, so nobody has to watch it.

`RoundPlayback` owns one `RecordedInput` per team and merges their commands
frame by frame. Within a frame the teams go in a fixed order chosen by the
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
marked as having left and surrendered on every surviving machine before frame 0
of the play-out.

### One deadline

Machines reach a round at different times and may stop for a while, so the host
does not count a turn's seconds. It closes the commits as soon as everybody has
committed. Until then:

| What happens | What the host does |
|---|---|
| A client plays on, recording or watching the last play-out | It sends `PROGRESS` once a second, and is waited for |
| A client's `PROGRESS` stops for 10 seconds | The host sends `CLOSING` |
| A client was never heard in the match | It has 60 seconds, for its loading |
| A client goes on past the longest recording and a minute more | The host sends `CLOSING` |
| A client disconnects | It is left out at once |

`CLOSING` tells every machine still recording to commit what it has. Two
seconds later the host sends the list with whoever committed; a machine left
out of it plays the round with empty input and stays in the match. A client
that hears nothing from the host for a minute ends the match with the host
lost. A minimised machine does not record while it is minimised, but its
play-outs go on, so it stays with the others.

### Matches that have parted

Each commit carries the checksum of the match as the round began, and the close
list passes them on. Where one differs, both machines log an error with the
round and the checksums, and show the notice "Out of sync" with the players'
names, once in a match.

### The wire's version

Every message and payload begins with the round exchange's version, now 2. A
machine that hears another version marks that peer with the fault "another
version" and reads no more of its bytes.

A recording is stored as the frames that differ from the one before. One that
still outgrows the wire's 256 KB, such as minutes of a mouse in constant
motion, is cut to its first half until it fits.

### Placing worms by hand

With the Immediate turn end and worms placed by hand, each placement is a round
of its own before the first combat. Only the player whose worm is being placed
records; the others commit empty input. Such a round lasts the ten seconds a
placement has, whatever the scheme's turn time, and its recording ends once the
worm is placed. A recording that ends without placing the worm leaves it to the
time running out, which places it. The first combat turn has its whole time.

## 6. Limits

- A player of several teams plays the first of them in play in every round. The
  others keep still.
- Chat text typed during a stage is not part of a team's simulation input.
- Online turns in sequence with the Immediate turn end need none of this: they
  are played in lockstep like any online match, with the next turn starting
  while the last one's shots are still flying.
