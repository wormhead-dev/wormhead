# Testing

Every change comes with tests. The simulation has to match the original game
frame for frame, and the only way to keep that true is to check everything, on
every compiler, all the time.

## What runs

| Check | What it proves | How to run it |
|---|---|---|
| Unit tests (Catch2) | The behaviour | `ctest --preset <name>` |
| Warnings as errors | No silent conversions, on MSVC, GCC and Clang | any build |
| `clang-format` | The layout | `python scripts/library_gate.py --only format` |
| `clang-tidy` | Names, banned calls, bug patterns | `python scripts/library_gate.py --only tidy --changed` |
| Coverage | Every line and branch of a library is tested | `python scripts/library_gate.py --only coverage` |
| Sanitizers | No memory errors or undefined behaviour | `ctest --preset linux-sanitize` |
| Fuzzing | Parsers survive any bytes | `python scripts/library_gate.py --only fuzz` |

CI (`.github/workflows/ci.yml`) builds and tests Release on every pull request:
MSVC x64, MSVC x86, GCC 16, and Clang 23 with libc++. Every night on `main`
(`nightly.yml`) it also runs the tests under the sanitizers and the library
gate's coverage, fuzz and tidy parts. They can be started by hand on any
branch from the Actions tab (Nightly, Run workflow). The fuzz targets keep
the inputs they find from one night to the next (`--fuzz-dataset`), merged
down to the fewest that reach the same code and committed on the
`fuzz-dataset` branch, so each night goes on from where the last one
stopped. A crash found there is fixed like any other: add its input from the
run's `fuzz-crashes` artifact as a seed.

CI has neither the installed game nor the recordings, so the tests that read
them skip there. A skipped case excuses no gap: the tests that need neither
must cover each engine library at 100% on their own. A test that needs a
match starts from one it sets up from a game folder it writes
(`support/synthetic_match.hh`) or records itself
(`support/own_recording.hh`); the parity tests against the recordings check
that the engine agrees with WA.exe.
The nightly run also measures the app (`--with-app`) and, on `main`, commits
the README's two coverage badges to the `badges` branch: the share of the
engine's lines and of the app's lines its tests ran, rounded down. Without
the game's files the engine's share is below 100%.

A pull request's CI does not run `clang-format`, `clang-tidy`, coverage or the
fuzzers. Run those yourself before you push; the review checks them too.

## Running the tests

```
ctest --preset linux-release --parallel "$(nproc)"     # everything
ctest --preset linux-release -R "^wh-sim: "            # one library
ctest --preset linux-release -R "game folder"          # by words in the name
```

ctest runs each test case as its own process. Every case's name starts with
its library's prefix:

| Tests | Executable | ctest prefix |
|---|---|---|
| `tests/<name>` | `wh-<name>-tests` | `wh-<name>: ` |
| `tests/renderer/<part>` | `wh-renderer-tests`, `wh-renderer-cpu-tests`, `wh-renderer-gpu-tests`, `wh-renderer-match-view-tests` | the same with `: ` |
| `tests/app/<name>` | `wh-app-<name>-tests` | `app-<name>: ` |
| `tests/deps/rmlui` | `wh-rmlui-tests` | `rmlui: ` |

You can also run an executable directly with Catch2's own filters:

```
build/linux/tests/sim/Release/wh-sim-tests "[rules]"
```

## Writing a test

- Tests are in `tests/<library>/`, in the same sub-folders as the library's
  sources, one file per module, named `<module>_tests.cc`.
- Add every new file to the `add_executable` list in that folder's
  `CMakeLists.txt`.
- **The name is a sentence that says what is true**, and the tag is the area:

  ```cpp
  TEST_CASE("a file reads by its path in any case, split at either slash", "[game folder]") {
  ```

- Don't start a name with `/`. On Windows Catch2 reads it as an option and the
  case never runs.
- Shared helpers are included as `<support/x.hh>`. Look for one before
  writing your own. Most are in `tests/support/include/support/`
  (`wh-test-support`): builders for the game's file formats, a synthetic game
  folder, test matches and more. Those that need an app library have their own
  folder and target: `tests/support/wormnet` (`wh-app-wormnet-test-support`:
  the fake servers and the loopback ports), `tests/support/rmlui`
  (`wh-app-rmlui-test-support`: the words a page shows), `tests/support/gpu`
  (`wh-app-gpu-test-support`: a GPU device and a frame drawn offscreen and read
  back) and `tests/support/game` (`wh-app-game-test-support`: a simultaneous
  online match of several machines in one process, and the tests' way into a
  match).
- **Each case stands alone.** ctest runs cases in parallel as separate
  processes, so two cases must never share a file or a port.
  - Files go in a `wh::testing::TempFolder`, which has a unique name and
    removes itself.
  - Network tests listen on loopback ports from
    `<support/loopback_ports.hh>`.
- A page's test checks the words the player reads, not only the values its
  model was given: `<support/shown_words.hh>` (`tests/support/rmlui`) gives
  the words an element of a shown page shows.
- **No real servers** ([rules.md](rules.md), rule 11).
  `tests/support/wormnet` has fakes of WormNET, WormNAT2, a LAN host and a
  lobby player. To try two apps against each other by hand, run a WormNET of
  your own and point both at it with `--wormnet` and `--wormnat`
  ([building.md](building.md), "Running the app").
- **No visible windows and no dialogs.** App tests create their window hidden.
  A test never waits for a person.
- **Skip what the machine cannot do.** A test that needs a GPU, an audio
  driver or the installed game calls Catch2's `SKIP` when it is missing, so
  the suite passes on a headless machine.
- **Don't sleep.** To wait for a socket or a thread, poll with the helper in
  `<support/waiting.hh>`.
- **Keep it quick.** As a guideline, a case that takes more than about 5
  seconds in an MSVC Debug build should be trimmed or split. App tests that
  wait on a window, a GPU, a socket or another machine's turn (`core`,
  `game`, `gpu`, `network`, `rmlui`, `sdl`, `update` and `wormnet`) have a
  60-second timeout, and 30 minutes under the sanitizers, where a match steps
  many times slower (`WH_APP_TEST_TIMEOUT` in `cmake/Settings.cmake`). The
  app's other tests have no timeout. Two things that are slow on real
  hardware and easy to avoid:
  - `GENERATE` runs the whole case again for each value, so a case that
    creates a GPU device or a page pays for it each time. Loop inside the case
    instead.
  - Building a random map is slow. Keep it to a few per case.
- MSVC is stricter than the others in tests too. Read "What only MSVC catches"
  in the [style guide](style-guide.md) before you push.

### A test-only pull request

A pull request that changes only tests names its commits `tests: ...` or
`<library> tests: ...` ([pull-requests.md](pull-requests.md)).

## Datasets

A set of test inputs is a dataset.

- **Tracked datasets** are small files in `tests/<library>/dataset/` and
  `fuzz/<library>/dataset/`. Git keeps them as bytes, line endings included.
  Only add files you made yourself or that you may publish under the project's
  licence, and none of the original game's ([rules.md](rules.md), rule 1).
- **Synthetic data** is better than a file where it can do the job. The
  builders in `tests/support` make archives, sprites, maps, schemes and whole
  game folders in memory.
- **Datasets outside the repository** are named at configure time, by an
  environment variable or a CMake option of the same name:

  | Variable | What it is |
  |---|---|
  | `WA_GAME_DIR` | Your installed copy of Worms Armageddon 3.8.1 |
  | `WH_REPLAYS_DIR` | The project's dataset of `.WAgame` replays |
  | `WH_RECORDINGS_DIR` | The project's recordings of the original game's state, step by step, that the simulation is compared with |

  A test that needs one skips when it is not set.

  Set `WA_GAME_DIR` if you have the game: many more tests run.

  The other two are the project's own datasets, and they are not published
  yet. Their tests ask for particular files by name, so a folder of your own
  replays does not stand in for them. Leave both unset. Those tests skip, as
  they do in CI. To check a change with your own replays, use `wh-sim-replay`
  (below) on the `.WAgame` files the game saves in its `User\Games` folder.

## Behaviour verified against the original game

"It looks right" is not the standard. A change to how the game plays, reads a
file or talks on the network has to be shown to match the original game.

- **Replays check the simulation.** A `.WAgame` recorded by the original game
  carries the game's own checksums. `wh-sim-replay` plays a replay through
  `wh-sim` and checks them:

  ```
  wh-sim-replay --game-dir <game folder> <file.WAgame or folder>...
  ```

  A replay that used your feature and still plays to the end with every
  checksum matching is strong evidence. A replay that stops early tells you
  the step where the simulation first differs. A replay can lack a checksum
  where one is due, when a player's connection dropped just then. The original
  game plays on, and so does the tool, which counts it as "missing when due".
  If the checksum comes late and is equal, the replay is a plain `finished`.
  The checksum that comes where one is due can also name another frame. The
  original game notes it without comparing it, and the tool counts it as "for
  other frames". If a checksum never comes or names another frame, the line and
  the tally say `finished, but not every check was made`. That is no failure,
  but it is weaker evidence: it does not show that the match was right at those
  points. The game saves a replay of every match in its `User\Games` folder,
  and the tool is built in `build/<preset>/code/tools/`
  ([building.md](building.md), "Running the app").
- **`wh-input-replay`** does the same for `wh-controls`: it checks that the
  keys which would make a replay's commands do make them.
- **Files**: read the game's own files with your loader (`wh-assets-dataset`
  checks every file in a game folder) and, for a writer, check that what you
  write is byte for byte what the game writes.
- **Network**: the bytes on the wire must be the ones the original game sends
  and accepts. Capture them on your own machine, between your own copies of
  the game. Never test against public servers or other people's games.
- In the pull request, say what you compared and how
  ([pull-requests.md](pull-requests.md)).

## Coverage

The numbers are rule 14 of [rules.md](rules.md). How they are measured:

- **Libraries under `code/engine`.** The gate fails when `llvm-cov` reports any
  line, function, region or branch of a library's `src/` or `include/` as not
  covered by that library's own tests, and when a `.cc` file is not linked
  into the tests at all.
- **The app under `code/app`.** Only lines count, for each app library,
  because some SDL and GPU failures cannot be forced from a test. The gate
  measures the app with `--with-app` and fails when an app library's tests
  cover less than 80% of its lines. A `.cc` file built but not linked into
  them counts with none of its lines covered. An app library or source for
  another system (`wh-app-windows` on Linux) is left out where it is not
  built. Logic that can be tested without a
  window (`wh-app-menu`, `wh-app-sound`, the pages' text and state) should
  be covered nearly in full.

Code that cannot be reached is usually code that should not exist. Before
adding a test for an unreachable branch, ask whether the branch can go.

To measure an app library on Linux:

```
cmake --preset linux-coverage
cmake --build --preset linux-coverage --target wh-app-menu-tests
LLVM_PROFILE_FILE=menu.profraw build/linux-coverage/tests/app/menu/wh-app-menu-tests
llvm-profdata merge -sparse menu.profraw -o menu.profdata
llvm-cov report -instr-profile menu.profdata \
    build/linux-coverage/tests/app/menu/wh-app-menu-tests code/app/menu
```

## Sanitizers

The `sanitize` presets build everything with AddressSanitizer and
UndefinedBehaviorSanitizer and stop at the first report:

```
cmake --preset linux-sanitize
cmake --build --preset linux-sanitize
ctest --preset linux-sanitize --parallel "$(nproc)"
```

## Fuzzing

Every function that reads bytes the project did not make (a file, a packet, a
replay) has a libFuzzer target. A target is `fuzz/<library>/<name>_fuzz.cc`,
and its seeds are in `fuzz/<library>/dataset/<name>_fuzz/`. An app library's
are under `fuzz/app/<name>/`.

A fuzz target does more than "not crash". It checks what must always hold:
nothing is written past what the function reports, encoding what was decoded
gives the same bytes, a refused input leaves the state untouched.
`fuzz/protocol/lzss_fuzz.cc` is a short example.

To run one target for a minute:

```
cmake --preset linux-fuzz
cmake --build --preset linux-fuzz --target wh-protocol-lzss-fuzz
mkdir -p /tmp/lzss
build/linux-fuzz/fuzz/protocol/wh-protocol-lzss-fuzz /tmp/lzss \
    fuzz/protocol/dataset/lzss_fuzz -max_total_time=60
```

To add a target, add its name to the `foreach` list in
`fuzz/<library>/CMakeLists.txt`, write `<name>_fuzz.cc`, and add a few small
seeds that reach different paths. If the fuzzer finds a crash, fix it and add
the input as a seed.

## clang-tidy

`.clang-tidy` turns on the checks that find bugs or enforce a project rule,
and every finding is an error.

- **On:** the bug-prone patterns, the static analyzer, memory and type safety
  from the Core Guidelines, the `misc` and `performance` groups, the naming
  rules, braces, and the banned headers and functions of the
  [style guide](style-guide.md).
- **Off:** the style groups (`modernize-*`, most of `readability-*`,
  `misc-const-correctness`). They cost a round of edits for each change and
  found no bugs that the other checks missed.
- **Off on purpose**, because the original game's own arithmetic and layouts
  trip them: signed bitwise operations (16.16 fixed point shifts signed
  values), `int8_t` treated as a number, enum sizes (enums keep the game's own
  underlying type), enum casts out of range (values not named yet are cast in
  on purpose), and struct padding (layouts are the game's, pinned by
  `static_assert`). `qualified-auto` is off because it asks for a `const
  auto*` that MSVC cannot compile. `redundant-member-init` is off because an
  explicit `{}` on a member keeps a designated initializer that leaves the
  member out free of the missing-field warning.
- Tests, tools and fuzz targets use a relaxed set (`tests/.clang-tidy`,
  `fuzz/.clang-tidy`): fixtures in static storage, `<random>` with a constant
  seed, and no static analyzer, which is slow on Catch2's macros and found
  nothing there.

A `NOLINT` needs the check's name and a reason on the same line, and should be
rare.

## The library gate

`scripts/library_gate.py` runs the checks a library must pass, with the Clang
presets:

```
python scripts/library_gate.py                         # everything
python scripts/library_gate.py --only format,tidy --changed
python scripts/library_gate.py --only coverage --report coverage-html
python scripts/library_gate.py --only fuzz --fuzz-seconds 60
```

| Part | Passes when |
|---|---|
| `format` | Every `.cc` and `.hh` matches `.clang-format`, no library reads a payload word by its index, and every target under `code/` lists each of its sources and links each library whose header it includes, PUBLIC where its public headers include it. The check reads the CMake calls without their `if()`, so a link made on one platform counts on all. It does not check the targets under `tests/` and `fuzz/`. |
| `tidy` | `clang-tidy` finds nothing in the libraries, the app, the tests, the tools or the fuzz targets. `--changed` checks only what differs from `main` |
| `coverage` | Every library's tests pass and cover all of it. With `--with-app` each app library's tests also pass and cover 80% of its lines. `--summary` writes each library's and each area's lines and covered lines as JSON |
| `sanitize` | Every test passes under ASan and UBSan |
| `fuzz` | Every fuzz target runs for `--fuzz-seconds` from its seeds without a crash or a sanitizer report |

It looks for LLVM in `LLVM_ROOT`, or else the newest `/usr/lib/llvm-N` on
Linux, or `C:\tools\LLVM` or `C:\Program Files\LLVM` on Windows. It prints
`library gate: PASS` and exits with 0 only when every part passed.

The `coverage` part measures only the libraries under `code/engine`. The
`format` and `tidy` parts cover the app as well.

`--changed` keeps the run short for most edits: a changed `.cc` is checked
alone, and a changed header or `CMakeLists.txt` under `code/engine` checks its
library. A changed header anywhere else (`code/app`, `tests/support`), or a
changed build file outside `code/engine` (the root `CMakeLists.txt`, a
`cmake/*.cmake` file, `.clang-tidy`, an app library's `CMakeLists.txt`),
checks every unit, which takes long.

The full gate takes a long time. While you work, run `format` and
`tidy --changed` before each commit, and `coverage` before you open a pull
request that changes a library.
