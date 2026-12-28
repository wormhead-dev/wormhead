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
other team out of the stage and play-out inputs. Its `keys()` reads the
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

Only the local player's first team supplies commands in the private copy. The
real `Engine`, `MatchWorld`, `MatchResources` and `MatchSound` are never
advanced or changed while the stage runs, so ending the stage restores the
real match, land, view and sound exactly.

## 3. From the stage to the play-out

`Match::start_recording_stage` begins the stage, `Match::finish_recording_stage`
ends it and returns the local team's `RoundInput`, and `RoundInputs` is the
form a later round exchange carries. `Match::play_out` starts the play-out on
the real match from that same round-start state, with a round number for its
team order.

The stage mirrors a live displayed frame: it samples the local input and
pointer motion once, ticks the display, then runs the engine frames the stage
clock makes due up to the same real-time allowance as live play. Every due
stage step logs an `ActionFrame`; pointer motion, repeated strokes and elapsed
time accumulate across frames with no due step and belong to the next frame's
first logged step only.

`RoundPlayback` owns one `RecordedInput` per team and merges their commands
frame by frame. Within a frame the teams go in a fixed order chosen by the
round number, so the order turns from one round to the next and no team wins
every tie. Its `on_event` forwards each step's events to every team's
controls; the real world and sound follow the real engine's play-out steps as
they do for a live match. The play-out finishes once every team's inputs have
run out and the match has settled (the same physics and pending-effects
condition a simultaneous turn's end waits for), leaving the match and its
sound alive so another round can start; only when the engine stops does the
match end.

## 4. Online round exchange and current limits

- Over an online simultaneous match (`wh::protocol::session::RoundExchange`),
  each machine records its team in the private stage, commits a
  domain-separated SHA-256 digest covering the round, sender, per-round nonce
  and encoded `ActionLog` bytes (`round_codec.hh`), waits for the host's
  `CLOSE_LIST`, and sends chunked reveals within the session's 1,017-byte
  frame capacity and `0x1000` / `0x4000` block queues without dropping blocks.
  Peers omitted from the host's list play empty input; listed peers whose
  reveal fails validation, mismatches its digest, times out or disconnects are
  marked as having left and surrendered deterministically on every surviving
  machine before frame 0 of play-out.
- With the Immediate turn end and worms placed by hand, each placement is a
  round of its own before the first combat. Only the player whose worm is being
  placed records, and the others commit empty input. Such a round lasts the ten
  seconds a placement has, whatever the scheme's turn time, and its recording
  ends once the worm is placed. A recording that ends without placing the worm
  leaves it to the placement's own clock, which places it. Combat rounds
  keep the scheme's turn time.
- The round clock and "waiting for the others" match screen belong to roadmap
  step 5.
- A recording-stage frame takes one private engine step; chat text typed during
  a stage is not part of a team's simulation input.
- Shooting while recording follows the private copy's simulation (its full
  flight and explosion); round length and what carries over between rounds are
  still caller/screen decisions.
