# Community rules

A planned **WORMHEAD rule** from the [roadmap](../roadmap.md): it changes
how a match plays, so it runs only in WORMHEAD's own matches (rule 9). It
needs the [WORMHEAD rules base](wormhead-rules.md).

## What the player sees

Many community schemes, such as Shopper and Roper, are played by honour
rules that the original game doesn't enforce. With community rules,
WORMHEAD enforces them.

The scheme gets a **COMMUNITY** tab after WEAPONS, with four rows:

| Row | Values |
|---|---|
| Rule set | None, Shopper, Roper, or Custom once a rule is changed by hand. Picking a set sets every rule to that set's values. |
| Crate before attack | Off, Any crate, Weapon crate, Health crate. |
| Attack from rope | Off, On. |
| Target | Off, Kill the leader, Not the last. |

What each rule does in a match:

- **Crate before attack.** An attack weapon fires only after the turn's team
  has collected a crate this turn. Any crate counts, or only a weapon crate
  (utility crates and donor cards count too), or only a health crate, as
  Roper wants.
- **Attack from rope.** An attack weapon the game lets a worm use from the
  rope fires only while the worm hangs on the Ninja Rope. Guns, the flame
  thrower and close combat fire anywhere.
- **Kill the leader, or not the last.** A team that hurts an enemy but not
  the leading team (or that hurts only the last team) gets a strike. Its
  next turn ends as soon as its worm may act.
- **Never attacks:** movement and utility weapons (rope, bungee, parachute,
  teleport, girder, the utilities and the like) are never refused.

A refused attack gives the beep the game gives for any refused key, and the
attack doesn't happen. Online, the key is sent like any other: each
machine's simulation then refuses it the same way. So a client changed to
send the key anyway still can't fire.

## How it works

- **The base.** The logic version, the rules block, the `.wscx` file, the
  recording and the rules' place in the match's state and checksum are the
  [rules base](wormhead-rules.md)'s.
- **The gate** sits in the simulation's step, where a command reaches the
  turn, so every machine refuses the same key the same way. A fire key that
  would use an attack weapon is refused when a rule says no. The refused
  key is not delivered to the turn, and the instant replay's log doesn't
  keep it. The instant replay passes the gate by, since its log holds only
  what got through.
- **Recordings carry the rules.** A strike ends a turn inside the
  simulation, so a recording without the rules would play back
  differently.
- **The frontend** can ask what the turn's attack still needs (a crate, the
  rope), so the HUD can say why a shot is refused.
- **Saving.** The rules are saved in WORMHEAD's own `.wscx` file beside the
  scheme's `.wsc` (the rules base).
- **The scheme editor** around them also shows the options the original only
  offers once unlocked in single-player (blood, sheep heaven, god worms and
  the upgraded weapons). They are plain scheme bytes. An **EXTENDED** tab
  holds the game's extended options a section at a time, with the game's
  own help text.

## Online

At first, community rules play only in local matches: the original game's
players have no such rules. Online play comes with the
[rules base](wormhead-rules.md)'s lobby step: a game hosted with WORMHEAD
rules sends them to every player who joins, and a player of the original
game is turned away.

## Tests

- The simulation:
  - each crate kind, and each turn needing its own crate;
  - the weapons usable from the rope, and the worm states of the fire key;
  - leaders and last teams with ties and allies;
  - the instant replay;
  - a refused key leaving the match as if it was never pressed.
- Every recorded match of the original game plays with the same
  checksums.
- Match setup: the sets, and stepping each rule. The app: a local match
  with Shopper's rules has them on, with a start checksum that counts them.

## Size

Estimate:

- about 1,200 lines and 900 of tests for the simulation and match setup;
- about 900 for the scheme's tabs;
- the `.wscx` file and the recording are counted in the rules base.

## Open questions

- More community rules (the "no ... after ..." family many schemes use)
  can join the same tab later. Which come next?
