# Style guide

The language is C++23. Most of this guide is checked by a tool: `.clang-format`
for layout, `.clang-tidy` for names and banned calls, and the compilers'
warnings, which are all errors. What no tool checks is checked in review.

## Formatting

- `clang-format` 23 with the repository's `.clang-format` decides the layout.
  Run it on every file you touch, before every commit:
  `clang-format -i <files>`. Other versions format a few things differently, so
  use 23.
- 4 spaces, 120 columns, braces on every block, even a one-line `if`.
- Text files end lines with LF (`.gitattributes`).

## Files

- Sources are `.cc`, headers are `.hh`.
- Every C++ source and header, CMake file, Python script, shader and
  workflow file starts with `// SPDX-License-Identifier: GPL-3.0-or-later`
  (`#` in CMake, Python and YAML). Documents, pages (`.rml`, `.rcss`) and
  configuration files such as `.clang-format` don't carry it.
- Headers use `#pragma once`.
- One class to a header and a source file, named after it in snake case:
  `GameFolder` lives in `game_folder.hh` and `game_folder.cc`. Keep headers
  small.
- A library's public headers are in `include/wh/<name>/`. Headers only the
  library needs are in `src/`, beside the sources.
- A file's first comment says what the file is for, in a few lines.

## Includes

- Always angle brackets: `#include <wh/sim/match.hh>`, never quotes, never
  `../`.
- `clang-format` sorts the includes into groups with a blank line between:
  the file's own header, the library's private headers, `<wh/...>`,
  `<support/...>`, Catch2, RmlUi, SDL, spdlog, toml++, then the standard
  library. Don't fight the grouping.
- Include what you use. libc++ is stricter than the others about missing
  includes, and CI builds with it.

## Names

`clang-tidy` enforces these.

| Thing | Style | Example |
|---|---|---|
| Namespace | `lower_case` | `wh::match_engine` |
| Class, struct, enum, alias, concept | `CamelCase` | `GameFolder`, `EntryKind` |
| Function, method | `lower_case` | `path_of` |
| Variable, parameter, member | `lower_case` | `logic_version` |
| Private or protected member | `lower_case_` | `root_` |
| Constant, enumerator, macro | `UPPER_CASE` | `FRAMES_A_SECOND`, `EntryKind::FILES` |

- Namespaces are `wh::<library>`, targets are `wh-<library>`, folders are
  `code/engine/<library>`.
- Acronyms stay uppercase in type names: `UI`, `GPURenderer`, `VDFNode`. A few
  older names don't follow this. Leave them unless renaming is the point of
  your pull request.
- A namespace alias has a meaningful name:
  `namespace lobby = protocol::lobby;`, not a two-letter abbreviation.
- Names say what the thing is in the game's terms. Where the original game has
  a name for something, use it.

## Types and values

- **No magic numbers.** A number with a meaning gets a named constant
  (`inline constexpr` in a header, `constexpr` in a source). The original
  game's own ids that more than one library needs live in `wh-ids`.
- **An integer field with named values is an `enum class`** with the same
  underlying type as the field:
  `enum class EntryKind : std::uint8_t { FILES, FOLDERS };`.
- Use the fixed-width types (`std::int32_t`, `std::uint8_t`) wherever a width
  matters, which in the libraries is nearly everywhere.
- **Write every conversion out.** A value that changes width or signedness on
  its way is the bug this project finds most often, so the conversion and sign
  warnings are on everywhere. Use `static_cast`, or a typed literal such as
  `std::size_t{0}` or `10U`.
- **Signed arithmetic that may overflow goes through `wh::math`**
  (`wrapping_add`, `wrapping_mul`, `divide`, the `Fixed` type). The original
  game's integers wrap; C++'s signed overflow is undefined.
- A layout that must match the game byte for byte is pinned with
  `static_assert` on its size and offsets.
- In such a layout, a field whose use is not known yet is `unknown_<n>`, and
  bytes nothing reads are `unused_<n>` filler, numbered from 1 in each
  struct. A name never carries an offset.
- A message's payload is read through its layout (`decode<T>`), never by a
  word's index. The library gate rejects index reads in library sources.

## Functions

- A function that returns a value is `[[nodiscard]]`.
- **Errors are values.** A function that can fail returns
  `std::expected<T, E>` when the caller needs the reason, or
  `std::optional<T>` when "nothing there" is the whole story. Exceptions are
  not part of any interface. Where a dependency throws, catch at the call.
- Argument passing in app code:
  - an object the function reads: `const T&`;
  - an object the function takes over: `T&&`;
  - scalars, enums, pointers, `std::string_view` and `std::span`: by value.

  Library code written before this rule sometimes takes an owner by value and
  moves it. Leave it unless you are changing that function anyway.
- **A function with several optional parameters takes an options struct**
  (`AppOptions`, `HostedGameOptions`) with a default for each member. A
  reference the function only borrows stays a separate parameter, outside the
  struct.

## Classes

- Keep the public interface minimal. Nothing is public only because a test
  wants it. A test that needs a library's private header adds that library's
  `src/` folder to its include path, as `tests/app/sdl/CMakeLists.txt` does.
- No global state in the libraries. State lives in objects the caller owns.
- An owner of a system resource is a small move-only type that releases it in
  its destructor.

## Comments

- A comment says why, or what the original game does that the code follows. It
  does not repeat what the next line says.
- Where code follows something the original game does, its comment says what
  the game does, in the game's and the player's words: "a worm that lands
  past its fall limit loses health" ([rules.md](rules.md), rule 3). A comment
  may give a file's or a network message's layout in full, offsets included.
  A scheme option is cited by its name, or by its byte in the .wsc file.
- Arithmetic that must match the game is said in words: "a 32-bit multiply
  that wraps", "rounds toward negative infinity".
- Comments must be true. When the code changes, the comment changes with it.
- Comments describe the code as it is, not how it got there. No "moved from",
  "used to", "fixed in review".
- A comment may cite a document by its path (`docs/style-guide.md`).

## Determinism in the libraries

The libraries under `code/engine` must give the same result everywhere, so
`clang-tidy` bans these headers in `code/`: `<unordered_map>`,
`<unordered_set>`, `<random>`, `<chrono>`, `<ctime>`, `<thread>`,
`<windows.h>`, and the C headers `<cstdio>`, `<string.h>`, `<stdlib.h>`,
`<math.h>`.

The same list covers the app. Where app code truly needs one of them (a
thread for a name lookup, for example), the include carries a `NOLINT` with
the reason on the same line. A library under `code/engine` gets no such
exception.

It also bans these calls:

- the `printf` family and C stdio: use `std::print`, `std::format` or streams;
- C string functions (`strlen`, `strcpy`, `atoi`, ...): use
  `std::string_view` and `std::from_chars`;
- `malloc` and `free`: use a container or an owning object;
- `rand`, `srand`, `time`, `clock`: random numbers come from `wh::math`'s
  generators, passed in explicitly.

Tests, tools and fuzz targets get a relaxed list (their own `.clang-tidy`):
they may use `<random>` with a constant seed, and tools may talk to the host.

## Warnings

Every target compiles with `wh_warnings(target)` (`cmake/Warnings.cmake`), and
every warning is an error: `-Werror` on GCC and Clang, `/WX` on MSVC. The set
is `-Wall -Wextra -Wpedantic` plus conversion, sign, shadowing, old-style cast,
missing declaration and similar warnings, and `/W4` with the matching extras
on MSVC.

- Don't switch a warning off in a file to get past it. Fix the code.
- `WH_WARNINGS_AS_ERRORS=OFF` exists only to list every warning in one build.
  Nothing merges with a warning.
- MSVC's SSA optimizer is off for every MSVC build (`/d2SSAOptimizer-`). At
  `/O2` it folded `wrapping_mul(wrapping_sub(a, b), 100) / 50` into
  `(a - b) * 2`, which loses the wrap the original game keeps.
  `tests/math/wrapping_tests.cc` holds the case.

## What only MSVC catches

CI builds with MSVC on x64 and x86, GCC and Clang. Code that is clean on Linux
still fails on MSVC in a few known ways. Check for these before you push:

- **A conversion inside a standard template.** `std::optional<std::size_t> x = 0;`,
  `std::pair<int, std::uint32_t>{20, 10}` and `views::take(v.size())` on a
  range of `int` all convert an `int` inside the library, where GCC and Clang
  stay quiet and MSVC reports C4365 or C4242. Write `std::size_t{0}`, `10U`,
  `std::ssize(v)`.
- **x86 has a 32-bit `size_t`.** A `std::uint64_t` used as an index is a
  narrowing conversion there (C4244). Cast after the range check.
- **A standard iterator is a class on MSVC.** `const auto* it =
  std::ranges::find(array, x)` builds with libc++, where array iterators are
  pointers, and not with MSVC. Write `const auto it`.
- **A `constexpr` object with a `std::string` or `std::vector` member** fails
  on MSVC (C2131), whose library allocates at compile time. Make it `const`.
- **The main thread's stack is 1 MB on Windows.** A match's state is tens of
  kilobytes. Don't keep a second one by value in a local or inside another
  large object; hold it through a `std::unique_ptr`.
- **Narrow string literals.** Every MSVC target is built with `/utf-8`, so
  `"é"` is the same two bytes on every compiler. Don't rely on the
  system's code page anywhere.

## CMake

- **Every source and every header is listed** in its `add_library` or
  `add_executable`. No globbing.
- One `target_include_directories` call per target, with `PUBLIC` and `PRIVATE`
  in the same call.
- Every target calls `wh_warnings(target)` and `wh_source_groups(target)`.
- A target's first comment says what it is and what it may depend on.
- A new dependency is fetched with CPM in its own `cmake/<Name>.cmake` at a
  pinned version, built as a system library so its warnings stay out, and
  listed in `NOTICE.md` with its licence. Two older ones are fetched where
  they are used: Catch2 in `cmake/Settings.cmake` and zlib in
  `code/engine/assets/CMakeLists.txt`. A fix to a dependency is a patch file in
  `cmake/patches/`, applied by CPM.
- The Visual Studio solution shows each target in a folder (`CMAKE_FOLDER`) and
  its files as they are on disk. Keep that working when you add a target.

## Python

Scripts are Python 3 with the standard library only. After the SPDX line comes
a docstring that says what the script does and how to run it.

## Words

- Write **WORMHEAD** in prose and `wormhead` in code, file names and commands.
- The original program is "WA.exe" or "the original game".
- A set of test inputs is a **dataset**, not a corpus.
- The code and its comments use British spelling: colour, centre, licence.
- Plain words and short sentences, in comments, commit messages and documents
  alike.
