# Battle royale

A planned rules preset from the [roadmap](../roadmap.md). It is a **WORMHEAD
rule**: it changes how a match plays, so it runs only in WORMHEAD's own
matches, never in a match or recording of the original game (rule 9). It
needs the [WORMHEAD rules base](wormhead-rules.md).

## The idea

A match is played in **rounds**, and in each round every team moves at the
same time instead of waiting for its turn:

1. **Record.** Every player plays their worm at once, for a short time
   (about 5 seconds). Nobody sees what the other players do meanwhile; the
   other worms stand still where they were when the round began.
2. **Play out.** When the time is up, the simulation plays every player's
   inputs from that round together, from the round's start, all moving at
   the same time. The result is new, and won't look like what any player
   saw while recording their round: a worm walks into another's path, a
   shot meets a worm that has moved, a blast throws a worm off its plan.
   Everyone watches the same result: who got where, which shots hit, what
   blew up.
3. The next round starts from where that left off.

The same machinery gives a **race mode**. The rounds are longer, and the aim
is to reach a finish first rather than to be the last team standing.
In a race the worms are **ghosts** to each other: they pass through each
other, walking, jumping or on the rope. So there is no rope pushing, and no
worm blocks another; a racer is held back only by the land.

## How it works

### The rules it composes

Battle Royale is a preset composition, not a separate game mode: it composes
`STANDARD` victory conditions with `SIMULTANEOUS` turns and its independent
rules. The rules block composes these independent settings:

- **Game mode:** `STANDARD` (normal WA victory conditions: the last team or
  alliance standing) or `RACE` (reach the finish zone first and show a
  leaderboard). Battle Royale uses `STANDARD`.
- **Turn mode:** `SEQUENTIAL` (one team after another) or `SIMULTANEOUS`
  (every team in play plays in the same turn window). Battle Royale uses
  `SIMULTANEOUS`.
- **Turn end:** `IMMEDIATE` starts the next turn after the final input frame
  while physics continues; `SETTLE` waits for physics and pending actions to
  resolve.
- **Ghost worms:** an independent rule making worms pass through each other
  without knocking.
- **Map zones:** optional spawn and finish rectangles in map pixels; a race
  uses the finish zone, and the battle royale preset may use the spawn zone.
- **Other rules:** community rules, fog of war and an optional rising water
  schedule (first turn, interval and pixels per rise) can be combined on top.

Match setup decides which combinations are playable, such as requiring a
finish zone for a race and checking simultaneous turns with ghost worms.

It needs no live network code. Commands are already the simulation's only
input (architecture principle 3). Each player sends one round's inputs
once, and every machine plays the same inputs from the same state, so all
get the same result. No machine has to guess what another did.

### What is recorded

The first thing to decide, because everything else follows from it. The
controls don't turn a key into a fixed command: they read the match first
(the worm's state, whether its turn runs, the walk pause, the cursor). So
there are two ways to record a round:

- **Record the held actions per frame** (recommended). Each frame of the
  round keeps which of the player's actions were held: walk, jump, aim, fire
  and so on. In the play-out, the controls make the commands for every team
  from those actions, against the real state of the match, as they do for
  the local team today. The play-out then does what the player's hands
  did: a worm blown off course keeps walking from where it lands. This is
  closest to "the game plays inputs from each player".
- **Record the commands** the controls made while recording. That is
  simpler on the wire. But those commands were made against the round-start
  world, and in the play-out the worm may be somewhere else, in another
  state. Every command must then be safe to deliver in any state.

### The recording stage

- **A private copy.** Each machine runs a private copy of the match from the
  round's start. Only its own team's input goes in, and the other teams get
  none. The player sees their own worm move and their own shot fly against
  the round-start world. The real match does not advance.
- **The copy is the whole picture, not only the simulation.** The player
  watches the copy, so the land's art, the match view's own state and the
  sound follow it. All of them are put back before the play-out. The
  instant replay's undo for the land is too small for a whole round (it
  gives up when full), so the round keeps a full copy of the land.

### Sending the round

The host closes each round, so every machine plays exactly the same inputs.

- **Commit.** At the end of the recording stage, each machine sends a hash
  of its round's inputs. The hash also covers a random number the player
  picks for the round, sent later with the inputs. Without it, "did
  nothing" would always have the same hash, and anyone could see who is
  idle before the reveal.
- **The host closes the round.** It sends one message listing which
  players' hashes count. A player whose hash is not on the list has no
  inputs in the round and stays in the match. Every machine plays out
  exactly that list, so machines can never disagree about a late player.
- **Reveal.** Once the list is out, each machine sends its inputs and its
  random number. A player on the list whose inputs never come, or don't
  match their hash, is treated as having left the game, not as standing
  still. Otherwise a player could wait for everyone else's inputs (every
  packet passes through the host) and then choose between their plan and
  standing still.
- **The hash** must be one nobody can forge, such as SHA-256. The match's
  sync checksum is not made for that. Whether it is our own code or a
  dependency is the maintainer's call (rule 17).
- **Checking what arrives.** A round's inputs are outside bytes. Each list
  may hold only its sender's teams, only input, with frames inside the
  round and in order. Anything else is refused. The reader gets a fuzz
  target (rule 14).
- **Fitting the session.** One frame of the online session holds 1,017
  bytes, and its queue drops a block when it is full. A round's inputs are
  cut into pieces that fit.

### The play-out

- **Merged by frame.** The real match steps from the round's start state
  with every team's inputs merged frame by frame. Within a frame the teams
  go in an order that turns each round, so no team wins every tie (two
  worms reaching one crate). The simulation is deterministic, so every
  machine gets the same result and the same checksum.
- **The round's end.** The round ends when the inputs run out and
  everything has come to rest, as a turn's end waits today.

### In the simulation

Under the WORMHEAD logic version:

- every team in play has its turn at once;
- the turn clock becomes the round clock;
- one team's "weapon used" or "turn over" no longer ends the round for the
  others.

Today the turn is written for one team: one worm, one retreat, one "fired",
one clock. The team and worm code is written against that, so this is the
largest single change on the roadmap.

## Things to decide

- **What is recorded:** held actions or commands (above).
- **Each team's own random generator.** It is not needed for every machine
  to agree. With it, a shot plays out as it looked while recording, unless
  something touched it. Every random draw in the weapons, crates and fires
  then has to know whose it is.
- **A plan that no longer fits.** A worm can be blown off course while the
  round plays out, and its later inputs then play from a new place. Should
  they still play, or should a worm's remaining inputs be dropped once it
  takes damage?
- **What carries over between rounds.** At a round's end a worm may still
  be on its rope, in the air, charging a shot or in its retreat. Does it
  keep that into the next round? With 5-second rounds this decides whether
  the rope is usable at all.
- **Shooting while recording.** Should a shot in the recording stage
  show its full flight and explosion against the round-start world, or only
  its aim?
- **Round length:** about 5 seconds for battle royale; longer for races
  (a race may want 15 to 30 seconds, or no limit).
- **Races in rounds?** With ghost worms nothing is shared between racers,
  so a play-out shows each player what they already saw while recording.
  A round's end also cuts a rope swing in the middle. Is a race played in
  rounds, or as one run each, shown together at the end?
- **How the field closes in.** The scheme's rising water raises the water on
  a schedule (first turn, interval and pixels per rise), on top of the
  original's rises ([sim.md](../design/sim.md), section 11). Which schedule the
  preset uses is open. A shrinking zone is not part of this redesign and could
  be added later, if wanted.
- **How many teams.** The mode works with the original's 6 teams from the
  first step. More needs the match's team tables widened under the
  WORMHEAD logic version, which is its own large piece (see below). The
  online session also holds at most 13 machines in a game, as the lobby
  has 13 rows.
- **Online only?** The recording stage hides each player's moves from the
  others, which needs a screen each. On one shared screen it can't be
  hidden.

## Size and order

The largest item on the roadmap: about 6,000 to 9,000 lines with tests
before more than 6 teams, as much as all the graphics items together. It is
built in steps that each build and test alone:

1. **The simulation:** every team plays at once under the rule. Offline
   tests, with scripted inputs for several teams. About 2,500 to 4,000
   lines.
2. **Each team's own random generator,** if chosen. About 500 to 1,000
   lines, spread over every draw.
3. **The recording stage:** the private copy with its land, view and
   sound, put back before the play-out, and the round's inputs recorded by
   frame. About 1,000 lines.
4. **The round over the online session:** commit, the host's list, reveal,
   the readers and their fuzz targets, and the play-out. About 1,200 lines.
5. **The match screen:** the round clock, "waiting for the others", and the
   play-out. About 800 lines.
6. **The race mode:** the finish and the worms as ghosts, with rounds or
   one run each.
7. **More than 6 teams,** as an item of its own: the state, the team panel,
   colours and the lobby. About 1,500 lines or more.

The lobby step that sends the game's WORMHEAD rules is part of the
[rules base](wormhead-rules.md).
