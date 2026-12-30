# Architecture

WORMHEAD is an independent game engine compatible with Worms Armageddon 3.8.1.
It plays that game's replays and network matches, so its simulation has to give
the same result as Worms Armageddon 3.8.1 on every frame.

The code has two halves:

- **The engine** (`code/engine`) is the game itself: the simulation, the file
  formats, the network protocol, the sound and the match's picture. Its
  libraries are plain C++ with no platform code, no window and no global
  state.
- **The app** (`code/app`) is the program a player runs: the window, the GPU,
  the menus, the sockets and the settings. It uses the engine. Nothing in the
  engine uses the app.

## Repository layout

```
code/engine/<name>/     an engine library: include/wh/<name>/, src/, sometimes tools/
code/app/<name>/        an app library, laid out the same way
code/app/core/main.cc   the wormhead executable
code/tools/             command-line checks that play replays through the engine
tests/<name>/           a library's tests (tests/app/<name>/ for an app library)
tests/support/          helpers the tests share, included as <support/x.hh>
tests/deps/<name>/      a dependency's own tests, as the project builds it (RmlUi)
fuzz/<name>/            a library's libFuzzer targets and their seed datasets (fuzz/app/<name>/ for an app library)
cmake/                  build settings and the dependencies' fetch files
scripts/                the library gate (docs/testing.md)
docs/                   these documents
```

A library's tests and fuzz targets are never inside the library's own folder.
They live in the top-level `tests/` and `fuzz/` trees under the same name.

A library of more than about 30 files puts them in folders by area, each of
at least three classes, with what runs the library left at the top. A public
header sits in the same folder as its source (`include/wh/assets/landgen/`
beside `src/landgen/`). wh-sim groups its public headers its own way: what a
match holds in `state/`, what it tells in `events/` and a few at the top,
whatever folder their sources are in. A library's tests follow its folders once they are
more than about 30 files; fuzz targets stay flat. A smaller library stays
flat.

Comments in the code cite the documents that describe the original game's
internals and the libraries' designs, section by section:

| Document | What it describes |
|---|---|
| [design/sim.md](design/sim.md) | how wh-sim is built: the object tree, the composition stage, the sync checksum |
| [design/setup.md](design/setup.md) | how a match is set up, from a replay or a lobby to the first frame |
| [design/audio.md](design/audio.md) | the match's sound, from WA.exe's sound system to wh-audio and the app |
| [design/audio-emit-sites.md](design/audio-emit-sites.md) | where wh-sim tells each sound cue |
| [design/recording-stage.md](design/recording-stage.md) | the Battle Royale recording stage: held-action frames, its private picture and the play-out |
| [design/lobby/hosting.md](design/lobby/hosting.md) | the host's lobby, from the join to the screens between rounds |
| [design/lobby/after-the-round.md](design/lobby/after-the-round.md) | the client's side of the lobby after an online round |
| [formats/assets/missions.md](formats/assets/missions.md) | mission and training files (`.wam`) |
| [formats/assets/sounds.md](formats/assets/sounds.md) | the WAV readers, the effect table and the speech banks |
| [formats/assets/frontend_graphics.md](formats/assets/frontend_graphics.md) | the front end's pictures, palettes and fonts |
| [formats/protocol/session.md](formats/protocol/session.md) | the session that carries an online match's commands |
| [formats/protocol/wormhead_replay.md](formats/protocol/wormhead_replay.md) | the replay file of a match with WORMHEAD rules |

Every section has a number and a title, and a comment cites it by either,
so keep both when you edit one of these. Change the document when the code
it describes changes.

## Design principles

These hold everywhere. A change that breaks one of them needs a very good
reason, agreed with the maintainer before the code is written.

1. **Behaviour is the original game's.** A match played here gives the same
   checksum on every sync point as WA.exe 3.8.1 gives, the bytes on the wire are
   the ones WA.exe sends, and the files are read and written as WA.exe reads and
   writes them. The code is our own; the behaviour is the game's.
2. **The simulation is deterministic.** It has no clock, no threads, no hash
   containers whose order can differ, and no random numbers but its own
   generators passed in. Its arithmetic is integer and fixed point, done the
   way the game's processor does it. Given the same commands it gives the same
   state on every compiler and system.
3. **Commands are the simulation's only input.** Keys, pads, the network and
   replays are all turned into commands first. Nothing else reaches into a
   match.
4. **The renderer only reads the simulation.** Nothing visual lives in the
   match's state, and a visual effect never draws from the simulation's random
   generator. A match plays the same with any view, or with none.
5. **Logic version gates live in one place.** A replay names the logic version
   it was played with. Every rule that depends on it is a named predicate in
   `wh::sim::Rules` (`code/engine/sim/include/wh/sim/state/rules.hh`), never a bare
   version number at the point of use.
6. **Loaders are byte-exact.** `wh-assets` keeps the game's data as the files
   hold it (indexed colour plus palette, the game's own tables). Conversion for
   the screen happens later, in the renderer.
7. **Formats are apart from transport.** `wh-protocol` is pure byte functions.
   It opens no socket and reads no file; the app carries its bytes.
8. **Only `wh-filesystem` touches the disk.** Every other library's sources
   take the bytes they are given. The command-line tools in a library's
   `tools/` folder are programs of their own, not part of the library, and
   read the files they are run on.
9. **WA.exe's own numbers have names.** Ids that more than one library needs
   (weapons, sounds, sprites) are enums in `wh-ids`.
10. **The CPU renderer is the reference.** `wh-renderer-cpu` draws every pixel
    as the original game draws it, and everything else is compared with it.
    Additions such as zoom or the drop shadow belong to the GPU path. The one
    thing of WORMHEAD's own that reaches both renderers is text the match view
    adds in a match of WORMHEAD's own modes ([rules.md](rules.md), rule 8).

## The engine (`code/engine`)

Target names are `wh-<name>`, namespaces are `wh::<name>` with underscores for
hyphens, and public headers are included as `<wh/<name>/x.hh>`.

| Target | Folder | Namespace | What it is | Links |
|---|---|---|---|---|
| `wh-math` | `math` | `wh::math` | 16.16 fixed point, wrapping integer arithmetic, the game's random generators and trigonometry, and the random numbers of what WORMHEAD makes itself | nothing |
| `wh-ids` | `ids` | `wh::ids` | The game's ids as enums (weapons, sounds, speech, sprites). Header-only | nothing |
| `wh-filesystem` | `filesystem` | `wh::filesystem` | `GameFolder`: the game's folder, by the game's relative paths in any case | `wh-ids` |
| `wh-sim` | `sim` | `wh::sim` | The deterministic simulation: a match's state, its step, its checksum | `wh-math`, `wh-ids` |
| `wh-assets` | `assets` | `wh::assets` | The game's files as plain data: archives, pictures and palettes (`pictures/`), sprites (`sprites/`), fonts and languages (`text/`), sounds (`sound/`), maps (`maps/`) and the land generator (`landgen/`), schemes, teams and missions (`game_files/`), a Windows program's parts (`program/`) | `wh-ids`, zlib |
| `wh-renderer` | `renderer/base` | `wh::renderer` | The match's picture as data: art, the draw list, the display driver, palettes | `wh-math`, `wh-assets`, `wh-ids` |
| `wh-renderer-cpu` | `renderer/backend-cpu` | `wh::renderer::cpu` | The reference backend: an 8-bit picture in memory, pixel for pixel the game's | `wh-renderer`, `wh-math` |
| `wh-renderer-gpu` | `renderer/backend-gpu` | `wh::renderer::gpu` | The driver's pixel writes recorded as ops for a GPU to draw, and the CPU specification of the resolved picture's effects. No SDL: `wh-app-gpu` draws them | `wh-renderer`, `wh-assets`, `wh-math` |
| `wh-renderer-match-view` | `renderer/match-view` | `wh::renderer::match_view` | What a match looks like, drawn from its state into a draw list, with the HUD | `wh-renderer`, `wh-sim`, `wh-assets`, `wh-math`, `wh-ids` |
| `wh-audio` | `audio` | `wh::audio` | Sound banks, the director that starts voices, the integer mixer | `wh-assets`, `wh-ids`, `wh-sim`, `wh-math` |
| `wh-protocol` | `protocol` | `wh::protocol` | Network and replay formats as byte functions: session, lobby, WormNET, LAN, `.WAgame` | `wh-ids` |
| `wh-match-setup` | `match-setup` | `wh::match_setup` | The game folder's files, and a `.WAgame`'s header and map block, turned into what the simulation's setup takes | `wh-sim`, `wh-assets`, `wh-filesystem`, `wh-protocol` |
| `wh-controls` | `controls` | `wh::controls` | Device-neutral input events, actions, bindings and contexts, turned into commands | `wh-sim`, `wh-assets`, `wh-ids`, `wh-math` |
| `wh-match-engine` | `match-engine` | `wh::match_engine` | The engine around the simulation's step: command sources, sync, network frame, instant replay, playback and a `.WAgame`'s commands cut into steps | `wh-sim`, `wh-protocol`, `wh-math` |
| `wh-highlights` | `highlights` | `wh::highlights` | The moments of a played match worth watching again | `wh-match-engine`, `wh-sim`, `wh-protocol`, `wh-ids`, `wh-math` |
| `wh-shopper-map-generator` | `shopper-map-generator` | `wh::shopper_map_generator` | WORMHEAD's own Shopper maps in four styles, drawn from a seed as land without colours. Every map's land, these included, is built by the land generator in `wh-assets` | `wh-math` |

The layers, lowest first. A library links only libraries from layers below it:

```
1  wh-math   wh-ids
2  wh-filesystem   wh-sim   wh-assets   wh-protocol   wh-shopper-map-generator
3  wh-renderer   wh-audio   wh-match-setup   wh-controls   wh-match-engine
4  wh-renderer-cpu   wh-renderer-gpu   wh-renderer-match-view   wh-highlights
```

What must stay true:

- `wh-sim` links only `wh-math` and `wh-ids`. It knows nothing of files,
  pictures, sound or the network.
- `wh-renderer` (the base) does not link `wh-sim`. Only `wh-renderer-match-view`
  reads a match, and it never writes one.
- `wh-protocol` links only `wh-ids`, which is header-only.
- No library in `code/engine` includes SDL, RmlUi, a logging library or a
  platform header.

## The app (`code/app`)

App targets are `wh-app-<name>`. Their namespaces drop the `app` (`wh::sdl`,
`wh::game`), except `wh-app-core`, which is `wh::app`.

The last column is every target the library links, as its `CMakeLists.txt`
names them. Every target, in the engine and the app, links each library whose
header it includes, not only through another library's links; the library
gate's `format` part checks it.

| Target | Namespace | What it is | Links |
|---|---|---|---|
| `wh-app-utils` | `wh::utils` | Small helpers: UTF-8 and Windows-1252 text, paths, background work | nothing |
| `wh-app-windows` | `wh::windows` | Windows' own APIs. Built on Windows only | Win32 (`bcrypt`, `user32`, `ws2_32`) |
| `wh-app-network` | `wh::network` | Non-blocking IPv4 TCP and UDP sockets, moved on once a frame | `wh-app-windows` on Windows |
| `wh-app-update` | `wh::update` | The release check: whether GitHub has a release newer than this build, asked once on a thread of its own | `wh-app-network`, `wh-app-utils`, curl, CPR, simdjson |
| `wh-app-wormnet` | `wh::wormnet` | What the app does on WormNET and the local network: `wh-protocol`'s conversations over the app's sockets. WormNET's lists and the proxy in `server/`, a hosted or joined game's lobby in `lobby/`, the game list, a hosted game and the local network's games at the top | `wh-app-network`, `wh-app-utils`, `wh-protocol`, `wh-match-setup` |
| `wh-app-sdl` | `wh::sdl` | Everything SDL: the window and cursor (`window/`), the monitors (`screens/`), the GPU device (`gpu/`), events, gamepads, text and the clipboard (`input/`), folders and picture files (`files/`), the audio stream | SDL3, SDL3_image, `wh-app-utils`, spdlog; `wh-app-windows` on Windows |
| `wh-app-steam` | `wh::steam` | Finds the installed game through Steam's files | `wh-app-utils`, spdlog; `wh-app-windows` on Windows, `wh-app-sdl` elsewhere |
| `wh-app-ui` | `wh::ui` | The interface's own input (`UIAction`, `UIInput`), made from SDL's events | `wh-app-sdl` |
| `wh-app-menu` | `wh::menu` | The menu's state in plain C++. Neither RmlUi nor SDL | nothing |
| `wh-app-sound` | `wh::sound` | What the app plays, mixed by `wh-audio`. Neither SDL nor RmlUi | `wh-audio`, `wh-assets`, `wh-ids`, `wh-sim`, `wh-math` |
| `wh-app-rmlui` | `wh::rmlui` | RmlUi: pages, layers, data models, drawn through SDL_GPU | `wh-app-sdl`, `wh-app-ui`, RmlUi with its SDL_GPU renderer, spdlog |
| `wh-app-game` | `wh::game` | A match in the app: setting it up, stepping it, its input (`match/`), its rounds (`rounds/`), the world it draws (`world/`), its resources (`resources/`); the teams (`teams/`), maps (`maps/`), recordings (`replays/`), schemes (`schemes/`) and files (`files/`) in the game folder; the menu's scene (`menu/`) | `wh-app-sdl`, `wh-app-sound`, `wh-app-utils`, spdlog, and from `code/engine`: `wh-assets`, `wh-audio`, `wh-controls`, `wh-filesystem`, `wh-ids`, `wh-match-engine`, `wh-match-setup`, `wh-math`, `wh-protocol`, `wh-renderer`, `wh-renderer-cpu`, `wh-renderer-match-view`, `wh-renderer-gpu`, `wh-shopper-map-generator`, `wh-sim` |
| `wh-app-gpu` | `wh::gpu` | The match drawn by the GPU from `wh-renderer-gpu`'s ops and resolved with its effects (`colour/`) before it is shown, and a picture of the screen shown again through a lens (the modern ways into a match and out of it) | `wh-renderer`, `wh-renderer-gpu`, `wh-app-sdl`, `wh-assets` |
| `wh-app-core` | `wh::app` | `App` and its loop, the screens and the ways into and out of a match (`screens/`), the pages' logic (`pages/`), the toast and the pages over the others (`overlays/`), the Controls page's questions (`controls/`), an offline match between its rounds (`match/`), the online flow of hosting and joining (`online/`), settings, the command line | `wh-app-game`, `wh-app-menu`, `wh-app-network`, `wh-app-gpu`, `wh-app-rmlui`, `wh-app-sdl`, `wh-app-sound`, `wh-app-steam`, `wh-app-ui`, `wh-app-update`, `wh-app-utils`, `wh-app-wormnet`, cxxopts, spdlog, toml++, and from `code/engine`: `wh-assets`, `wh-audio`, `wh-controls`, `wh-filesystem`, `wh-match-setup`, `wh-protocol`, `wh-renderer`, `wh-renderer-gpu`, `wh-shopper-map-generator`, `wh-sim` |
| `wormhead` | | The executable: `main.cc` only | `wh-app-core`, `wh-app-game`, `wh-app-network`, `wh-app-sdl`, `wh-app-steam`, `wh-app-update`, `wh-app-utils`, `wh-app-wormnet`, `wh-controls`, `wh-filesystem`, `wh-match-setup`, `wh-protocol`, spdlog |

What must stay true:

- **SDL stays in `wh-app-sdl`.** Windows, events, audio, gamepads and the rest
  are called there and nowhere else. The one exception is `wh-app-gpu`,
  which makes the SDL_GPU draw calls for the match's picture and the lens.
  Other app libraries may name SDL's types and constants (a key code, a GPU
  texture handle) but call no SDL function.
- **RmlUi stays in `wh-app-rmlui`.** No other library includes an RmlUi header.
- **`<windows.h>` stays in `wh-app-windows`.**
- **curl, CPR and simdjson stay in `wh-app-update`.** No other library
  includes their headers. Of the app, only this library is built for the fuzz
  targets, with `wh-app-network` and `wh-app-utils` under it.
- **The interface does not depend on `wh-controls`.** `wh-app-ui` has its own
  neutral input types. A match's input goes through `wh-app-game` to
  `wh-controls`.
- **`wh-app-game` never links `wh-app-ui` or `wh-app-rmlui`**, and they never
  link it. `wh-app-core` is the only place that knows both the interface and
  the game.
- **`wh-app-menu` and `wh-app-sound` stay plain C++**, so their logic is tested
  without a window.
- Logging (spdlog), settings (toml++) and the command line (cxxopts) are app
  dependencies. The libraries in `code/engine` return errors; they do not log.

### One frame of the app

`main.cc` runs one loop for the whole run:

1. **Events.** `App` handles its own (quit, resize, focus). The interface gets
   the rest. What the interface did not take goes to the match. Key and button
   releases reach every layer, so nothing stays held.
2. **Advance.** The screen runs what is due: a match's engine frames at 50 a
   second by its own clock, the network, timers.
3. **Draw.** The world (a match, or the menu's backdrop) draws into its
   texture. The interface's pages are drawn over it, ordered by layer (HUD,
   menu, dialog, overlay). One command buffer a frame.

`App` owns the window, the GPU device, the interface, the settings and the
sound for the whole run. A screen (the menu, a match) owns its world and its
pages. Screens change between frames, never in the middle of one.

### How a match reaches the screen

```
game folder --wh-match-setup--> match request --wh-sim setup--> match state
keys, pads --wh-controls--> commands --+
network, replay --wh-match-engine------+--> wh-sim step --> state, events
state --wh-renderer-match-view--> draw list --wh-renderer--> driver calls
driver calls --wh-renderer-cpu--> 8-bit picture
driver calls --wh-renderer-gpu--> ops --wh-app-gpu--> GPU --> window
events --wh-audio--> voices --mixer--> wh-app-sdl's audio stream
```

## Where does my change go?

| The change | Where |
|---|---|
| How the game plays: physics, weapons, turns, rules | `wh-sim` |
| A rule that depends on the logic version | `wh::sim::Rules`, then its use in `wh-sim` |
| Reading or writing one of the game's files | `wh-assets` (the bytes), `wh-match-setup` (into a match) |
| A network or replay message | `wh-protocol` |
| What the engine does between steps: sync, network frames, playback | `wh-match-engine` |
| A key, a binding, a gamepad action in a match | `wh-controls` |
| How something in a match is drawn | `wh-renderer-match-view` |
| The display driver, palettes, the draw list | `wh-renderer` |
| A match sound or the mixer | `wh-audio` |
| An id shared by several libraries | `wh-ids` |
| A menu page | its `.rml` in `code/app/core/pages`, its logic in `code/app/core/src/pages` |
| A setting | `wh-app-core`'s settings, and the page that shows it |
| Anything that calls SDL | `wh-app-sdl` |
| WormNET, hosting, joining, the lobby | `wh-protocol` for the messages, `wh-app-wormnet` for the conversation, `wh-app-core` for the pages and the flow from hosting or joining to the match (`code/app/core/src/online`) |
| A GPU effect on the match's picture | `wh-app-gpu` |

If a change does not fit one library, the split usually follows the layers:
the bytes and rules go in a library under `code/engine`, and what the player sees
and presses goes in the app.

## Adding a library

A new library is a design decision. Open an issue first and agree the name and
what it may link. Then it follows the same shape as the others:

- `code/engine/<name>/CMakeLists.txt`, `include/wh/<name>/`, `src/`;
- `tests/<name>/` with a `wh-<name>-tests` executable;
- `fuzz/<name>/` if it reads bytes it did not make;
- one `add_subdirectory` line each in the root, `tests/` and `fuzz/`
  `CMakeLists.txt`;
- a row in the tables above.

[library-checklist.md](library-checklist.md) has the details.
