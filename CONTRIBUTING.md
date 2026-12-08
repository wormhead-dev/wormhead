# Contributing to WORMHEAD

WORMHEAD is an independent game engine in C++23, compatible with Worms
Armageddon 3.8.1. It plays that game's replays and network matches, so it has
to behave exactly as Worms Armageddon 3.8.1 does. That one goal shapes most of
the rules here.

Thank you for wanting to help. This page is the map; the documents in `docs/`
have the detail.

## What you need

- A C++23 compiler, CMake and Ninja ([docs/building.md](docs/building.md)).
- To run the app, and to check behaviour against the original: your own copy
  of Worms Armageddon 3.8.1. The repository holds none of the game's files,
  and you don't need the game to build or to run most of the tests.

## The short version

1. For anything bigger than a small fix, open an issue first and say what you
   plan. The larger features WORMHEAD plans are in
   [docs/roadmap.md](docs/roadmap.md).
2. Find where the change belongs:
   [docs/architecture.md](docs/architecture.md).
3. Write it in the project's style:
   [docs/style-guide.md](docs/style-guide.md).
4. Add what a change to that library must include (tests, coverage, fuzz
   targets, CMake entries):
   [docs/library-checklist.md](docs/library-checklist.md).
5. Build and test: [docs/building.md](docs/building.md),
   [docs/testing.md](docs/testing.md).
6. Open a pull request: [docs/pull-requests.md](docs/pull-requests.md).

## Build and test in four commands

Linux:

```
export CC=gcc CXX=g++
cmake --preset linux
cmake --build --preset linux-release
ctest --preset linux-release --parallel "$(nproc)"
```

Windows, from a Visual Studio 2026 developer prompt:

```
cmake --preset msvc
cmake --build --preset msvc-release
ctest --preset msvc-release --parallel %NUMBER_OF_PROCESSORS%
```

## The rules

[docs/rules.md](docs/rules.md) is the one list of the project's rules, each
with its reason. It is short. Read it before your first pull request: the
rules about the original game's material, about matching its behaviour and
about tests are the ones a first pull request most often breaks.

## Good first contributions

- A replay that does not play to the end with matching checksums. Even
  without a fix, a small replay that shows a difference is valuable: open an
  issue and attach it.
- A test for behaviour that has none.
- A file of the game's that a loader refuses or reads wrongly. Describe it
  in an issue; don't attach the game's own files.

## Reporting a bug

Open an issue with one of its forms: they ask for the version, the log and,
for a match that goes wrong, the replay. If you built WORMHEAD yourself, give
the commit you built. Don't attach the game's own files.

## Licence

WORMHEAD is free software under the GNU General Public License, version 3 or
later ([LICENSE](LICENSE)). There is no contributor licence agreement: you
keep the copyright on your work, and by sending a pull request you agree to
publish it under that licence.

The WORMHEAD name and logo are not part of the licence
([TRADEMARK.md](TRADEMARK.md)). WORMHEAD is not affiliated with Team17;
[NOTICE.md](NOTICE.md) has the notices and the third-party software.

## Working with AI coding agents

[CLAUDE.md](CLAUDE.md) points an AI agent at the same documents. If you use an
agent, you answer for what it writes: read it, build it and test it as you
would your own code. The same rules and the same review apply.
