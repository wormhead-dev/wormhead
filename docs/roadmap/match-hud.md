# WORMHEAD's own match HUD

Planned on the [roadmap](../roadmap.md). It is drawn by the app's
interface and does not need the effects pipeline.

## What the player sees

The match's on-screen information is redrawn in the menus' style: the dusk
palette, the menus' fonts and rounded cards.

| Piece | The original | WORMHEAD's |
|---|---|---|
| Weapon panel | A grid of small cells with the F-key rows. | The same rows and keys as cards with the game's icons, ammo and delay badges, and the lit weapon's name under the grid. |
| Messages | One line at the top that fades. | Up to three cards, the newest on top, each with its team's colour. |
| Wind | A bar with arrows, bottom right. | A card with a bar from the centre, moving chevrons and the strength as a number. |
| Teams | A row per team, bottom centre. | A card per team: its colour, name, health bar and number, and a pip per worm. The turn's team is outlined, allies sit together, and a beaten team greys out. |
| Chat | A band pulled over the top of the screen. | A card top left: recent lines fade in and out; open, it shows the history, the players and the line being typed. |
| Turn clock | A box bottom left with the turn's and the round's time. | A card in the same place, in the turn's team colour. |

The replay clock and the worms' name tags stay the original's. **The
original HUD stays a choice** in Settings > Match ("WA's match HUD"). With it
on, the match looks exactly as it does today.

## How it works

- **It only reads.** Each frame the HUD's data comes from three places, and
  nothing it shows is kept in the match:
  - the match's state: teams, health, wind, the message lines and their
    timing;
  - the controls' state: the weapon panel and the chat line;
  - the game's language file, for the weapons' names.
- **Commands do not change.** A weapon picked on the new panel goes through
  the controls' weapon panel and becomes the same command the original
  panel sends. Chat goes through the same chat line. Checksums, recordings
  and online peers can't tell which HUD a player uses.
- **Drawn by the app's interface (RmlUi)** as a page laid over the match.
  A `MatchHUD` page in `wh-app-core` gets its values from a view built
  each frame, like the menu pages. It would follow a HUD scale on
  Settings > Match, apart from the world's zoom. That setting is proposed;
  it does not exist yet.
- **The Escape menu.** The Escape menu is the original's, drawn into the
  match's picture, and the interface's pages are drawn over that picture.
  So a HUD page would cover it. The proposal: the HUD page is hidden while
  the Escape menu is open. Making the Escape menu a page of its own is the
  other way, and a larger one.
- **The original HUD is left out** of the match's picture while the new one
  shows, in two parts:
  - The match view already has a flag for this (`FrameInput`'s
    `wa_hud_hidden`). It leaves out the turn clock, the message line, the
    team panel, the wind bar and WORMHEAD's own line (the round's status in
    a match of its own modes), and `HudScenes` holds what they would have
    shown. It is tested, but the app never sets it yet. The match
    still works out everything they show, so their timing and order stay
    the game's. Because the flag hides the turn clock too, the new HUD
    draws its own (the table above).
  - The weapon panel, the chat band and the phone are not behind that
    flag. The app draws the chat band and the phone itself, and leaves
    them out while the new HUD shows. The match view draws the weapon
    panel from a scene the app passes in, so the app leaves it out by
    passing none.
- **Input.** Mouse, keyboard and pad work as with the original panel:
  right-click or Y opens it, and the F-keys work open or closed. While it
  is open, the d-pad or arrows move the lit cell and A or Enter picks. These
  bindings live in the controls' panel context, so the Controls page lists
  them and they can be rebound.

## Rules it keeps

- View only. With "WA's match HUD" on, the frames are the original's.
- Rule 8. The new HUD itself is the app's interface, drawn over either
  renderer's picture. But it needs the match view to leave the original
  turn clock, team panel, wind bar and message line undrawn, and the match
  view feeds the CPU renderer too. So with the CPU renderer chosen, only
  the original HUD is offered, and the CPU renderer's picture stays the
  original's.

## Tests

- The HUD's view: values from scripted matches (teams, a beaten team,
  allies, wind both ways, message timing, the turn clock).
- The app: with the new HUD on, the weapon panel, the chat band and the
  phone are not drawn into the match's picture, and the HUD page hides
  while the Escape menu is open.
- The panel:
  - a pick by mouse, key and pad makes the same command as the original
    panel;
  - a match played with each HUD gives the same commands and checksums.
- Screenshots at several window sizes and HUD scales.

## Size

Estimate: about 2,500 lines of code, pages and styles, and 800 of tests, in
steps:

1. teams, wind and the turn clock;
2. messages;
3. the weapon panel;
4. chat.

## Open questions

- Should the new HUD be the default once done, with the original HUD a
  choice, or the other way round?
- The phone (a new chat line) is not drawn with the new chat, since the
  line itself shows. Is that right?
- Should the turn clock stay the original's instead? Then the match view's
  flag has to be split, so that it hides the team panel, wind bar and
  message line but not the clock.
