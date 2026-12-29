# The rules

What is not open to negotiation in a pull request, each rule with its reason.

This is the one place the project's rules are written down. The other
documents link here and don't repeat them. How code is written is in the
[style guide](style-guide.md), and how each check is run is in
[testing.md](testing.md).

Other documents cite a rule by its number. A new rule takes the next number
and goes in the section it belongs to, so the numbers do not run in order
from one section to the next. A number is never used again.

## The original game's material

1. **No file of the original game goes into the repository.** Not a sprite,
   not a sound, not a map, not a scheme, not a line of its text. The game
   belongs to Team17. Tests build their inputs or use files you made yourself;
   tests that need the real game read it from your own copy and skip without
   one.
2. **The code is our own.** WORMHEAD behaves as the game does, but every line
   is written for this project. Don't copy code from anywhere else, whatever
   its licence says, without asking first.
3. **Describe what the game does, in the game's terms.** Comments, documents,
   commits and pull requests say what the original game does: what the
   player sees, what a file or a network message holds, in what order things
   happen. A file's or a network message's layout, offsets included, can be
   described in full, because those formats are public. Some tables list the
   game's own file names, ids and values, as WA.exe 3.8.1 has them, because a
   replay or a network match only plays the same with the same values. Such
   a table says what it holds in the game's terms, and
   [NOTICE.md](../NOTICE.md) names them all.
4. **The licence is GPL-3.0-or-later, and there is no contributor agreement.**
   You keep the copyright on what you write, and by sending it you publish it
   under that licence. Source files carry the SPDX line
   ([style-guide.md](style-guide.md), "Files").
5. **The name is not part of the licence.** See [TRADEMARK.md](../TRADEMARK.md).

## Behaviour

6. **A match plays as it does in Worms Armageddon 3.8.1**: the same checksum
   at every sync point, the same bytes on the wire, the same files on disk. A
   change that makes any replay or network match differ is a bug, however
   reasonable it looks. Where the code and the game disagree, the game is
   right.
7. **Behaviour is verified against the original game, and the pull request
   says how.** "It looks the same" is not a check
   ([testing.md](testing.md)).
8. **The CPU renderer gets no features.** It draws what the original draws,
   pixel for pixel, and is what everything else is compared with. Our own
   additions go in the GPU path and the app. One exception, in what the match
   view hands to both renderers: a match of WORMHEAD's own modes may show
   WORMHEAD's own text, in the game's font and box. Those modes are the
   matches played by WORMHEAD's own rules, such as simultaneous turns, which
   the original game can't play. The CPU renderer's own code still gets
   nothing for it, and a match the original game could play is still drawn
   pixel for pixel as the original draws it.
9. **A feature the original game does not have never changes how the original
   game's matches play.** Talk to the maintainer before starting one.
10. **Replays recorded with a logic version below 33 are not supported.**
    They are refused when loaded.

## Network

11. **Tests and tools never connect to a real server.** Not WormNET, not
    anyone's hosted game. Use loopback and the fakes in
    `tests/support/wormnet`. The servers and their players are not ours to
    test on.

## Code

12. **The layering holds** ([architecture.md](architecture.md)). The
    libraries know nothing of the app; the simulation knows nothing of
    pictures, sound, files or the network; SDL, RmlUi and `<windows.h>` each
    stay in their one library.
13. **The simulation is deterministic and takes only commands.** The renderer
    only reads it ([architecture.md](architecture.md), principles 2 to 4).
14. **Every change has tests.** Libraries under `code/engine` stay at 100%
    coverage, the app at 80% or more, and every parser of outside bytes has a
    fuzz target ([library-checklist.md](library-checklist.md)).
15. **Warnings are errors on every compiler**, and `clang-format` 23 and
    `clang-tidy` pass ([style-guide.md](style-guide.md)). CI builds with every
    compiler but runs neither tool, so you run them before you push
    ([pull-requests.md](pull-requests.md), "Before you push").
16. **Never weaken a check to get a green build.** Don't skip, disable or
    delete a failing test, switch off a warning, or add a blanket `NOLINT`.
    Fix the cause, or ask.
17. **No new dependency without the maintainer's agreement first.** One that
    is agreed has a permissive or GPL-compatible licence, is fetched by CPM at
    a pinned version, and gets a row in `NOTICE.md`.
18. **`README.md` is the maintainer's.** Don't edit it in a pull request about
    something else.

## Process

19. **Ask before you build something large**: a new feature, a new library, a
    change to what a library may link, removing something. An issue with a
    short plan saves a rejected pull request.
20. **Everything reaches `main` through a pull request** from a branch. The
    maintainer merges by squash, except when bringing a tagged release commit
    into `main`. That pull request uses a merge commit so builds on `main`
    can read the release tag. Nobody pushes to `main`.
21. **Every pull request is reviewed, and every finding is answered**: fixed
    in a new commit, the small ones too, or discussed in the thread. Nothing
    is left hanging.
22. **Don't rewrite a branch under review.** Fixes are new commits. The one
    exception is a rebase onto `main`, pushed with `--force-with-lease`
    ([pull-requests.md](pull-requests.md)).
23. **Commit messages are written to be read on `main`**, because the squash
    keeps every one of them.
