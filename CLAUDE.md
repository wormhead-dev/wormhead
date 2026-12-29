# WORMHEAD: notes for AI agents

WORMHEAD is an independent game engine in C++23, compatible with Worms
Armageddon 3.8.1. It plays that game's replays and network matches, so it
must behave exactly as Worms Armageddon 3.8.1 does.

The project's rules ([docs/rules.md](docs/rules.md)) and its code style
([docs/style-guide.md](docs/style-guide.md)) follow at the end of this file,
loaded from those two documents. They are not repeated here. Read the other
documents when the task calls for them:

| For | Read |
|---|---|
| Where code goes and what may link what | `docs/architecture.md` |
| What a change to each library must include | `docs/library-checklist.md` |
| Building, presets, options | `docs/building.md` |
| Tests, coverage, fuzzing, the gate | `docs/testing.md` |
| Commits, pull requests, review | `docs/pull-requests.md` |
| What the original game does in one area | the documents listed in `docs/architecture.md` (`docs/design/`, `docs/formats/`) |

## Layout

- `code/engine/<name>`: the game itself (`wh-<name>`, namespace `wh::<name>`).
- `code/app/<name>`: the program (`wh-app-<name>`). It uses the engine;
  nothing in the engine uses the app.
- `tests/<name>`, `tests/app/<name>`: the tests. `tests/support`: shared
  helpers, included as `<support/x.hh>`.
- `fuzz/<name>`, `fuzz/app/<name>`: a library's libFuzzer targets
  (`<target>_fuzz.cc`), with each target's seeds in its
  `dataset/<target>_fuzz/`.

## Commands

```
cmake --preset linux                      # Windows: msvc, from a VS developer prompt
cmake --build --preset linux-release      # or --target wh-<name>-tests for one library
ctest --preset linux-release -R "^wh-sim: "   # app libraries: "^app-<name>: "
clang-format -i <touched files>           # clang-format 23, before every commit
python3 scripts/library_gate.py --only format,tidy --changed
python3 scripts/library_gate.py --only coverage    # after changing code/engine
```

On a machine without a display, add
`-DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_UNIX_CONSOLE_BUILD=ON` to the configure.
A full build is slow: build and run only the test targets you changed while
you work. CI does not run `clang-format` or `clang-tidy`, so run them yourself.

## How to work here

- Before writing code, find the library it belongs in
  (`docs/architecture.md`) and go through that library's list in
  `docs/library-checklist.md`.
- Before writing a test, read "Writing a test" in `docs/testing.md`.
- Before committing, read "Commit messages" in `docs/pull-requests.md`: the
  squash merge keeps every commit's message on `main`, and that section says
  which trailers a commit may carry.
- Stop and ask rather than guess: about what the original game does, about
  where code belongs, and before anything large, new or destructive.

## The rules and the style guide

@docs/rules.md

@docs/style-guide.md
