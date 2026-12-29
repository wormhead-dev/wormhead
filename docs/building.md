# Building

WORMHEAD builds on Windows and Linux with CMake presets. There is no macOS
preset yet.

## What you need

- CMake 3.28 or newer, and Ninja. On Linux also pkg-config, through which SDL
  finds most of the system's libraries.
- A C++23 compiler. CI builds with these, and older ones may not work:
  - Visual Studio 2026 (MSVC), for x64 and x86;
  - GCC 16;
  - Clang 23 with libc++.
- Git and a network connection for the first configure: the dependencies
  (Catch2, zlib, SDL3, SDL_image, RmlUi, FreeType, spdlog, toml++, cxxopts, curl, CPR, simdjson) are
  fetched by CPM.cmake at pinned versions. Set the `CPM_SOURCE_CACHE`
  environment variable to a folder to keep them between build folders.
- Python 3, only for the scripts (the library gate, the shader compiler, the
  table generators). The documents under `docs/` write the command as
  `python`. Where that name does not exist, as on many Linux distributions,
  use `python3`, as `CLAUDE.md` does.
- LLVM 23's tools (`clang-format`, `clang-tidy`, `llvm-cov`) for the checks in
  [testing.md](testing.md). A Clang build without ccache also needs
  `clang-scan-deps` ("ccache" below).

You do not need the original game to build, or to run most of the tests. You
need your own copy of Worms Armageddon 3.8.1 to run the app. The repository
holds none of the game's files and must never hold any.

## Presets

Every preset builds into `build/<preset>/`, which is git-ignored. The `msvc`
preset's folder also carries the architecture: `build/msvc-x64` or
`build/msvc-x86`.

| Configure preset | Build presets | Test presets | What it is |
|---|---|---|---|
| `msvc` | `msvc-debug`, `msvc-release` | `msvc-debug`, `msvc-release` | MSVC with Ninja Multi-Config, in the architecture of the developer prompt it runs from. What CI uses |
| `vs-x64`, `vs-x86` | `vs-x64`, `vs-x86` | | A Visual Studio 2026 solution to open in the IDE |
| `linux` | `linux-debug`, `linux-release` | `linux-debug`, `linux-release` | GCC or Clang, whichever `CXX` names |
| `linux-clang` | `linux-clang-debug`, `linux-clang-release` | `linux-clang-debug`, `linux-clang-release` | Clang with libc++ |
| `coverage`, `linux-coverage` | same name | same name | Clang with llvm-cov coverage |
| `sanitize`, `linux-sanitize` | same name | same name | Clang with AddressSanitizer and UndefinedBehaviorSanitizer |
| `fuzz`, `linux-fuzz` | same name | | Clang, the libFuzzer targets in place of the tests |

The presets without `linux-` in their name (`coverage`, `sanitize`, `fuzz`)
use clang-cl on Windows.

## Windows

From an "x64 Native Tools Command Prompt for VS 2026" (or the x86 one for a
32-bit build):

```
cmake --preset msvc
cmake --build --preset msvc-release
ctest --preset msvc-release --parallel %NUMBER_OF_PROCESSORS%
```

The build folder is `build/msvc-x64` or `build/msvc-x86`, after the prompt's
architecture. Build both before a pull request when you can: x86 has a 32-bit
`size_t`, and MSVC's conversion warnings find things there that x64 does not.

To work in the IDE instead, configure a solution and open the one it writes
in `build/vs-x64`:

```
cmake --preset vs-x64
```

## Linux

```
export CC=gcc CXX=g++          # or clang and clang++
cmake --preset linux           # or linux-clang for Clang with libc++
cmake --build --preset linux-release
ctest --preset linux-release --parallel "$(nproc)"
```

SDL finds what it can use when you configure, and builds only the parts whose
development packages are installed then. Without the X11 or Wayland ones the
app has no window, without ALSA, PulseAudio or PipeWire it has no sound, and
without udev it finds gamepads less reliably. Install them before the first
configure; on Debian and Ubuntu:

```
sudo apt install pkg-config libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
    libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev \
    libegl-dev libdecor-0-dev libasound2-dev libpulse-dev libpipewire-0.3-dev \
    libudev-dev libdbus-1-dev libssl-dev
```

The last one, `libssl-dev`, is not SDL's and is not optional: it is the
OpenSSL curl builds its HTTPS support with on Linux, for the release check,
and the configure stops without it.

SDL's `docs/README-linux.md` lists them for other distributions. It is in
`build/<preset>/_deps/sdl3-src/` after a configure, or under
`CPM_SOURCE_CACHE` when you set it. If you add a package later, configure a
fresh build folder: SDL keeps what it found the first time.

On a machine without a display, such as a container, configure as CI does:

```
cmake --preset linux -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_UNIX_CONSOLE_BUILD=ON
```

The tests that need a GPU skip when there is none. A software Vulkan driver is
enough to run them: with Mesa's lavapipe installed, set
`VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json` and
`SDL_VIDEODRIVER=offscreen`. A few window tests expect a real desktop and fail
on the offscreen driver.

### A build for other machines

The releases have no Linux archive yet. A Linux build to hand out needs two
things a local one doesn't. First, libc++ linked in, so a player needs only
the system's C library (Ubuntu 24.04's or newer for a build on 24.04).
Second, SDL with every backend it can load. Install the packages above,
then, with Clang:

```
cmake --preset linux-clang -DCMAKE_CXX_SCAN_FOR_MODULES=OFF -DCMAKE_EXE_LINKER_FLAGS=-nostdlib++ \
    "-DCMAKE_CXX_STANDARD_LIBRARIES=-Wl,-Bstatic -lc++ -lc++abi -Wl,-Bdynamic"
cmake --build --preset linux-clang-release --target wormhead
```

Before handing it out, check two things.
`build/linux-clang/_deps/sdl3-build/include-config-release/build_config/SDL_build_config.h`
must define `SDL_VIDEO_DRIVER_X11`, `SDL_VIDEO_DRIVER_WAYLAND`,
`SDL_AUDIO_DRIVER_ALSA`, `SDL_AUDIO_DRIVER_PULSEAUDIO`,
`SDL_AUDIO_DRIVER_PIPEWIRE` and `HAVE_LIBUDEV_H` as 1, since SDL leaves out
a backend it didn't find without a word. And `ldd` on
`build/linux-clang/code/app/core/Release/wormhead` must not list libc++.
`scripts/package_release.py --platform linux-x64` then packs it.

## Building part of the project

A full build takes a while. To work on one library, build and run only its
tests:

```
cmake --build --preset linux-debug --target wh-sim-tests
ctest --preset linux-debug -R "^wh-sim: "
```

Every test executable is `wh-<library>-tests` (`wh-app-<library>-tests` for the
app), and [testing.md](testing.md) lists the ctest prefixes.

## Options

Pass these with `-D` at configure time.

| Option | Default | What it does |
|---|---|---|
| `WH_APP` | `ON` | Builds the app, its libraries and their tests, and fetches SDL3, SDL_image, RmlUi, spdlog, toml++, cxxopts, curl, CPR and simdjson. `OFF` builds only the libraries under `code/engine` |
| `WH_RMLUI` | `ON` | Fetches RmlUi and FreeType and builds their tests |
| `WH_CCACHE` | `AUTO` | Compiles through ccache: `AUTO` when it is installed, `ON` to require it, `OFF` never |
| `WH_VERSION` | the newest release tag | The version, MAJOR.MINOR.PATCH ("Versions" below) |
| `WH_WARNINGS_AS_ERRORS` | `ON` | Turn off only to list every warning in one build |
| `WH_COVERAGE`, `WH_SANITIZE`, `WH_FUZZ` | `OFF` | Set by the presets of those names. They need Clang or clang-cl |
| `WA_GAME_DIR` | from the environment | The installed game's folder, for the tests that read it |
| `WH_RECORDINGS_DIR`, `WH_REPLAYS_DIR` | from the environment | Datasets outside the repository ([testing.md](testing.md)) |
| `WH_DATASETS_REQUIRED` | `OFF` | Makes a test whose dataset is missing fail instead of skip |

## ccache

When ccache is installed, the Ninja presets compile through it and say so at
configure time ("Compiling through ..."). The Visual Studio generator ignores
compiler launchers, so a cached MSVC build uses the `msvc` preset.

With ccache on, the build also embeds MSVC's debug information in the objects
(`/Z7`), turns precompiled headers off and skips the C++ module scan, because
ccache cannot cache a compile that uses any of them.

Without ccache (`WH_CCACHE=OFF`, or `AUTO` where it isn't installed), CMake
runs the module scan, and a Clang build needs `clang-scan-deps` for it: without
it every file fails at its `.ddi` step. Nothing in the project is a module, so
you can also skip the scan with `-DCMAKE_CXX_SCAN_FOR_MODULES=OFF`.

## Running the app

The executable is `wormhead`, built in `build/<preset>/code/app/core/`
(`build/msvc-x64/...` or `build/msvc-x86/...` for the `msvc` preset). The
`msvc`, `vs-x64`, `vs-x86`, `linux` and `linux-clang` presets build several
configurations, so there it is in a `Debug` or `Release` folder under that.
The command-line
tools are found the same way: `wh-sim-replay` and `wh-input-replay` in
`build/<preset>/code/tools/`, and a library's own tools beside the library:
`wh-assets-dataset` and `wh-assets-land-builder` in
`build/<preset>/code/engine/assets/`, `wh-protocol-wagame-dataset` in
`build/<preset>/code/engine/protocol/`.

The app opens its fonts and pages from `fonts/` and `pages/` beside the
executable. The build copies them there. On Windows a Release build has no
console window behind the game; a Debug build keeps its console for the log.

```
wormhead --game-dir "C:\Games\Worms Armageddon"
wormhead --game-dir <folder> some-match.WAgame
wormhead --wormnet 192.168.1.20:8080 --wormnat 192.168.1.20
```

`--game-dir` names the game's folder for one run. Without it the app uses the
folder saved in its settings, and on a first run it opens a Welcome page that
asks for one. A `.WAgame` file on the command line plays that replay.

`--wormnet HOST[:PORT]` names the WormNET server the run asks for its rooms
and games, in place of WormNET's own, on port 80 when it names none. The run
takes the chat server from that server's login page, as WA.exe does.
`--wormnat HOST[:PORT]` names the WormNAT2 server for games hosted through it,
in place of `proxy.wormnet.net`, on port 9301 when it names none. The log
says which servers the run asks.

As it starts, the app asks GitHub once which WORMHEAD release is the latest,
and the menu says so when a newer one is out. `--no-update-check` keeps a run
from asking.

Name a WormNET on your own machine by the machine's network address, not
127.0.0.1. A game hosted directly is listed at the address its host reaches
the server from, and a game at 127.0.0.1 is never listed, as in WA.exe.

The app keeps its settings and its log in the user's folder for
`wormlab/wormhead`: `%APPDATA%\wormlab\wormhead` on Windows, and
`~/.local/share/wormlab/wormhead` on Linux (under `$XDG_DATA_HOME` when that is
set).

### After editing a page

The pages (`.rml`, `.rcss`) and the fonts are copied into `pages/` and
`fonts/` beside each executable that loads them, and copied again whenever one
of them changes. A build after a page-only edit brings the new page. Only the
files listed are copied, so a new page goes in its `wh_rmlui_pages` list
(`wh_app_files` in `code/app/core/CMakeLists.txt` for the app's pages).

## Versions

WORMHEAD's version is its greatest release tag, `v<MAJOR.MINOR.PATCH>`. No
file in the repository writes the number down. The configure step reads it
(`cmake/Version.cmake`): from the greatest tag of three plain numbers merged
into the checked-out commit, so `v1.2.0-rc1` and `v01.2.3` don't count. With
no such tag in reach, as in a shallow clone, the version is `0.0.0`. A new tag
configures the project again on the next build.

Configure with `-DWH_VERSION=1.2.3` to set it yourself. It stays in the build
folder: configure with `-DWH_VERSION=` to read the tags again.

A source archive has no `.git` folder. `git archive`, and so the source
archive GitHub offers for each tag, writes the nearest tag into
`cmake/archive-version.txt` (`.gitattributes`), and the configure step reads
it from there and never asks git. An archive of a commit before the first
tag is `0.0.0`.

A build names the version with the commit it was built from, as
`1.2.3 (1a2b3c4d5e6f)`, and adds `-modified` to the commit when the build had
changes not committed. The commit is read on every build, so it never names an
older one. A build outside a git checkout names only the version.

`wormhead --version` prints it and stops. Each run writes it at the top of
its log, SDL's log names it, and on Windows the executable's Properties show
it.

## Releases

A release is a tag `v<MAJOR.MINOR.PATCH>` on `main` or on the matching
`release/<MAJOR.MINOR>` branch (for example, `v1.2.3` on `release/1.2`). Use a
release branch when `main` has changes that should wait for a later release.

1. Push the branch and wait for CI to pass on the commit. Tag that commit and
   push the tag:
   `git tag v1.2.3 && git push origin v1.2.3`.
2. `.github/workflows/release.yml` checks that the tag is three numbers on
   a commit of `main` or the matching release branch, builds Windows x64 and
   x86 (MSVC) archives with that version, and
   drafts a GitHub release of the tag with both on it. If a run fails,
   re-run it: it fills the draft a run before it left. There is no Linux
   archive yet: on Linux, build from source ("Linux" above).
3. Check the draft on the repository's Releases page and publish it.
4. If the tag is on a release branch and isn't already reachable from `main`,
   open a pull request to bring the tagged commit into `main`. Check the
   merge result against `main` so it keeps changes already there. Once the
   review is done and CI is green, the maintainer uses **Create a merge
   commit**. A squash or rebase merge would leave the release tag out of
   `main`'s history. Keep the tag on the release commit.

The workflow builds only the app and runs no tests, since CI tested the
commit. It runs only on `wormhead-dev/wormhead`, and only its last job can write
to the repository. Each archive holds
the app, its `fonts/` and `pages/`, `LICENSE`, `NOTICE.md`, `TRADEMARK.md` and
a `third-party/` folder with the licence of every library built into the app.
`scripts/package_release.py` packs one from a local build the same way.

## Shaders

`wh-app-gpu`'s shaders are HLSL files in `code/app/gpu/shaders/`.
The build does not compile them: it uses the committed
`code/app/gpu/src/shader_code.cc`. If you change a `.hlsl` file, run

```
python code/app/gpu/shaders/compile_shaders.py
```

with SDL_shadercross installed, and commit the regenerated file in the same
commit. CI fails when the committed code no longer matches the `.hlsl` files.

## The sine table

`code/engine/math/src/sine_table.cc` is written by
`code/engine/math/tools/generate_sine_table.py`, which needs nothing but
Python. Run it again rather than editing the table by hand.
