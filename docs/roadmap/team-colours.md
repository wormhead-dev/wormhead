# Team colours

A small planned change from the [roadmap](../roadmap.md). It does not
need the effects pipeline.

## What the player sees

Each worm's Ninja Rope, laser sight and name-tag outline are drawn in its
team's colour instead of the original's single colour. The worm's name and
health keep their usual look.

## How it works

- The match view makes each worm's rope, laser sight and tag outline with
  its colour as a value, taken from the HUD's palette where the draw is
  made. With the option on, the team's colour is passed there instead.
  Nothing shared changes: no palette entry is set and set back.
- **Where it goes.** It is a `match_view` option that the app passes in,
  off by default. The colours are the team colours the match already uses
  for names and the team panel.
- **Rule 8.** The match view feeds the CPU renderer too. The app passes the
  option only when a GPU renderer draws the match, so the CPU renderer
  stays pixel for pixel the original's. The option follows the renderer
  when it changes during a match (the match screen's switch of backend),
  so a switch to the CPU renderer turns it off on that frame. One
  alternative is a draw record only the GPU recorder reads, but that adds
  a record kind for one feature. The proposal is the app-side switch.

## Rules it keeps

- View only. Off: the draw list is the original's, byte for byte.
- The match's state and its checksum are never touched.
- Rule 8, as above. The Settings row says "Needs an SDL renderer".

## Tests

- Match view:
  - with the option on, each worm's rope, sight and tag draws in its
    team's colour;
  - other worms' and other draws' colours do not change;
  - with the option off, the draw list equals the original's.
- The app: the CPU renderer never gets the option, also after a switch of
  renderer during a match.

## Size

Estimate: about 90 lines of code and 50 of tests. The smallest item on the
roadmap.

## Open questions

- Should allied teams share one colour for this? The proposal is no: each
  team keeps its own colour, as the team panel shows it.
