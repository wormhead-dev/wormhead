<p align="center">
  <img alt="WORMHEAD" src="branding/png/logo/wormhead-social-1280x640.png" width="640">
</p>

<h3 align="center">A free, open-source game engine compatible with Worms Armageddon.</h3>

<p align="center">
  <a href="../../releases">Download</a> ·
  <a href="docs/building.md">Build</a> ·
  <a href="CONTRIBUTING.md">Contribute</a> ·
  <a href="docs/roadmap.md">Roadmap</a>
</p>

<p align="center">
  <a href="../../actions/workflows/ci.yml"><img alt="CI" src="https://github.com/wormhead-dev/wormhead/actions/workflows/ci.yml/badge.svg?branch=main"></a>
  <a href="../../actions/workflows/nightly.yml"><img alt="Nightly" src="https://github.com/wormhead-dev/wormhead/actions/workflows/nightly.yml/badge.svg?branch=main"></a>
  <a href="docs/testing.md#coverage"><img alt="Engine coverage" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fwormhead-dev%2Fwormhead%2Fbadges%2Fengine-coverage.json"></a>
  <a href="docs/testing.md#coverage"><img alt="App coverage" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Fwormhead-dev%2Fwormhead%2Fbadges%2Fapp-coverage.json"></a>
</p>

---

WORMHEAD is an independent, open-source game engine compatible with
**Worms Armageddon 3.8.1**. It runs on your own copy of the game and ships
none of Team17's files.

- **Compatible with 3.8.1.** Same physics, same rules, same results, so replays and online matches stay in step.
- **Online with everyone.** WormNET, WormNAT2 and LAN, with players on WA or WORMHEAD.
- **Modern UI.** Mouse, keyboard or gamepad, every button rebindable.
- **Modern renderer.** Vulkan or Direct3D 12, with zoom and shadows.
- **Open source.** GPL-3.0: read it, change it, share it.

## Play

You need your own copy of Worms Armageddon, updated to 3.8.1. Grab a Windows
build from [Releases](../../releases), unpack it and run `wormhead.exe`. It
finds a Steam copy by itself; for a GOG or CD copy, pick its folder. The
folder must be writable, since your teams, schemes and replays are saved
there.

## Limitations

- **Computer teams.** AI logic is not implemented. Replays with computer teams won't play.
- **Missions and training.** No campaign, training or deathmatch, and no replays of them.
- **Other languages.** English only, for now.
- **Very old replays.** Replays from before WA 3.6.22 (2004) don't play.
- **Windows builds only for now.** On Linux, build it from source. There's no Mac version.

## Testing

- **Coverage measured every night.** The badges show how much of the engine and the app the tests run on GitHub. GitHub has no copy of the game, so the tests that need one are left out there.
- **Fuzzed every night.** Everything that reads outside bytes, from replays and maps to schemes and network messages, has a fuzz target. Each night starts from what the nights before found.
- **Sanitizers every night.** The tests run under AddressSanitizer and UndefinedBehaviorSanitizer.
- **Strict builds.** Warnings are errors on MSVC, GCC and Clang, and clang-tidy and clang-format are enforced.
- **Checked for compatibility.** Replays recorded by Worms Armageddon play through with the same checksum at every sync point.

More in [docs/testing.md](docs/testing.md).

## Build

You need CMake 3.28 or newer, Ninja, Git and a C++23 compiler: Visual Studio
2026 on Windows, GCC 16 or Clang 23 on Linux. The first configure downloads
the libraries WORMHEAD uses, so it needs the internet.

### Windows

Open the "x64 Native Tools Command Prompt for VS 2026" and run:

```
cmake --preset msvc
cmake --build --preset msvc-release --target wormhead
```

The game is `build\msvc-x64\code\app\core\Release\wormhead.exe`. The x86
prompt makes a 32-bit build in `build\msvc-x86` instead.

### Linux

SDL builds only the window and sound parts it finds the development
packages for, so install them before the first configure. On Debian and
Ubuntu:

```
sudo apt install pkg-config libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
    libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev \
    libegl-dev libdecor-0-dev libasound2-dev libpulse-dev libpipewire-0.3-dev \
    libudev-dev libdbus-1-dev libssl-dev
```

Then:

```
export CC=gcc CXX=g++
cmake --preset linux
cmake --build --preset linux-release --target wormhead
```

The game is `build/linux/code/app/core/Release/wormhead`. If you install a
package later, configure a fresh build folder: SDL keeps what it found the
first time. To build with Clang and libc++, see
[docs/building.md](docs/building.md).

### More

`--target wormhead` builds just the game. Leave it out to build the tests
too. Running the tests, the Visual Studio solution, other distributions and
the build options are in [docs/building.md](docs/building.md).

## Licence

GPL-3.0-or-later ([LICENSE](LICENSE), [NOTICE.md](NOTICE.md),
[TRADEMARK.md](TRADEMARK.md)). A fan project, not affiliated with, endorsed
by or sponsored by Team17. Worms and Worms Armageddon are trademarks of Team17
Digital Limited, named here only to say which game WORMHEAD is compatible
with.
