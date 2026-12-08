<!--
Title: <area>: <what the change does>, for example
"protocol: the lobby's chat line is cut at 500 bytes, as the game cuts it".
docs/pull-requests.md has the whole guide. Delete any section that does not apply.
-->

## What this does

<!-- What is true after this change, in a few plain sentences. Describe the
change as it is, not how you got there. Link the issue if there is one. -->

## Where

<!-- Which libraries it touches, and why the code belongs there
(docs/architecture.md). Say so if it adds a link between libraries, a
dependency or a new public header. -->

## Checked against the original game

<!-- For anything that changes how the game plays, reads or writes a file, or
talks on the network: what you compared with Worms Armageddon 3.8.1, and how.
For example the replays that play through wh-sim-replay with every checksum
matching. Write "Not applicable" for a change the original game has no part in. -->

## Tests

<!-- The tests you added and what they cover. Which presets you built and ran
(MSVC x64, MSVC x86, GCC, Clang), and which gate parts (format, tidy,
coverage, sanitize, fuzz). -->

## Screenshots

<!-- For anything a player sees. -->

## Checklist

- [ ] The change keeps every rule in `docs/rules.md`
- [ ] The checklist for each library I changed is done (`docs/library-checklist.md`)
- [ ] The commits and the title follow `docs/pull-requests.md`
- [ ] I ran `clang-format` and `clang-tidy` myself, since CI runs neither (`docs/pull-requests.md`, "Before you push")
