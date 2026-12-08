# Worm order

A small planned change from the [roadmap](../roadmap.md). It does not
need the effects pipeline.

## What the player sees

Each worm's name tag starts with a small number: how many of its team's
turns are left before that worm plays. "1 Boggy" plays on the team's next
turn, "2 Spadge" on the one after. The team's current worm shows no number.

## How it works

- **Counting.** The number follows the way the game picks a team's next
  worm: from the worm that last played, the next one in the team's order
  that is still alive, going round. The count is worked out from the
  match's state each frame, so a worm that dies renumbers the rest at once.
- **One rule, in one place.** The count comes from a function in `wh-sim`
  that the match's own pick of the next worm also uses. The view never
  keeps a second copy of the rule, so the number can't drift from what the
  match does.
- **Only when the order is fixed.** The scheme's worm select option picks
  the turn's worm in one of three ways: in order, chosen by the player, or
  at random from the match's generator. Numbers show only with "in order".
  With the other two, nobody can know the next worm, so no number is
  shown. The scheme's loose worm order changes only the random pick, so it
  never reaches the count.
- **Where it goes.** The match view draws the name tags, so the number goes
  there, before the name, in the tag's own font. It is a `match_view`
  option the app passes in, off by default.
- **Rule 8.** As with [team colours](team-colours.md), the app passes the
  option only when a GPU renderer draws the match. The CPU renderer's tags
  stay the original's.

## Rules it keeps

- View only: it reads the match's state and writes nothing.
- Off: the draw list equals the original's.

## Tests

- The count:
  - a team with dead worms;
  - no numbers when the worm is chosen or drawn at random;
  - the worm that just played;
  - going round the end of the team;
  - several teams.
- Match view: the tag's text and width with and without the number. With
  the option off, the draw list equals the original's.

## Size

Estimate: about 140 lines of code and 70 of tests.

## Open questions

- **Worm select until sudden death.** With this option the order is chosen
  until sudden death and fixed after it. The proposal: numbers appear once
  sudden death starts.
