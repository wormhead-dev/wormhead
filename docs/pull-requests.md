# Pull requests

Everything reaches `main` through a pull request, and the maintainer merges it
by squash. This page says how to get one merged with as few rounds as possible.

## Before you start

- A small fix needs no discussion. Send it.
- For a feature, a new library, a new dependency, or anything that changes
  what a library links, open an issue first and say what you plan. See
  [rules.md](rules.md).
- One pull request does one thing. A large feature is a series of small pull
  requests that each build, pass their tests and make sense alone.

## Branch and commits

Branch from `main` and give the branch a short name for the work
(`lobby-chat`, `scheme-saving`).

Make **small, readable commits**, each one a step a reviewer can follow, and
each one building and passing its tests.

### Commit messages

The squash merge keeps every commit's message: the commit on `main` lists each
one as `* subject` with its body. So write every message as if it will be read
on `main`, because it will be.

```
<area>: <what is true after this commit>

<Why, and anything a reader of the code would not see at once. Wrapped at
about 76 columns. Optional for a small commit.>
```

- **The area** is the library's name without `wh-`: `sim`, `protocol`,
  `filesystem`, `app-core`, `app-wormnet`. Use `app` for a commit across
  several app libraries, or list two (`app-wormnet, app-core:`). Use `build`,
  `ci` and `docs` for those.
- **A commit that changes only tests** says so: `tests: ...`,
  `app-core tests: ...`, `protocol fuzz: ...`.
- **The subject says what the code does now**, in the present tense, in the
  game's and the player's words:

  ```
  filesystem: GameFolder::remove takes a file away by its path in any case
  app-core: Match setup's scheme steps through the player's saved schemes
  app-game tests: a scheme file's bytes are read each as a byte, as MSVC wants
  ```

- **No history of the work.** Not "fix review comments", "address feedback",
  "WIP", "oops", "move X from Y". A commit that fixes a review finding says
  what it changes, like any other commit.
- Don't refer to private conversations or to anything a reader of the
  repository cannot see.
- A `Co-Authored-By:` trailer is welcome where it is true. Add no other tool
  trailers and no links to tool sessions.

## Before you push

```
clang-format -i <the files you touched>
python scripts/library_gate.py --only format,tidy --changed
cmake --build --preset <your preset>
ctest --preset <your preset> --parallel 8
```

CI builds and tests with every compiler, but it does not run `clang-format`
or `clang-tidy`. Those two are yours to run.

For a change to a library under `code/engine`, also run
`python scripts/library_gate.py --only coverage`.

Then go through [library-checklist.md](library-checklist.md) for the library
you changed.

## Opening the pull request

- **The title** follows the commit subject format: the area first, then what
  the change does. It becomes the subject of the commit on `main`. (For a
  pull request with a single commit, GitHub uses that commit's subject, so
  make the two the same.)

  ```
  app-core: Match setup's SAVE AS and DELETE save and delete the player's schemes
  ```

- **The description** follows the template
  (`.github/pull_request_template.md`): what it does, how it was checked
  against the original game, how it was tested.
- Describe the change as it is. No story of earlier attempts.
- Add a screenshot for anything a player sees.
- Open it as a draft if you want early comments.

## Review

Every pull request is reviewed. A review looks at:

- **correctness**, and whether the behaviour is the original game's;
- **the rules** in [rules.md](rules.md) and the [style guide](style-guide.md);
- **the tests**: do they cover the change, and would they fail without it;
- **architecture and file tree**: is the code in the right library and
  folder, are the layers respected, is the split into classes and files
  sensible, are the names good.

When you get findings:

- **Fix every one, the small ones too**, each as a new commit on the branch.
  If you disagree with a finding, say why in its thread.
- **Don't force-push to fix things.** Reviewers read the new commits; a
  rewritten branch makes them start again.
- Reply in the thread when a finding is done, with the commit.
- When CI fails, fix the cause. Never skip or disable a test to get it green.

## Keeping up with `main`

When `main` has moved and your branch conflicts, **rebase onto `main`** and
push with `--force-with-lease`. Don't merge `main` into your branch. This is
the one case where rewriting a branch under review is right; say in the pull
request that you rebased.

```
git fetch origin
git rebase origin/main
git push --force-with-lease
```

## Stacked pull requests

A series where each pull request builds on the one before:

- Open each against the branch of the one before it, and say so in the
  description.
- A fix for a finding goes on the branch of the pull request it belongs to,
  and only there. Don't carry it up through every later branch each time.
- When the first one is squash-merged, the next still holds its old commits.
  Rebase the next one onto `main`, leaving those commits behind, push with
  `--force-with-lease`, and change its base to `main`:

  ```
  git fetch origin
  git rebase --onto origin/main <the merged branch's last commit> <your branch>
  git push --force-with-lease
  ```

- Change the next one's base to `main` before the branch below it is
  deleted. GitHub closes a pull request whose base branch is deleted, and it
  can't be reopened while that branch is gone.

## Merging

The maintainer squash-merges once the review is done and CI is green. You
don't merge your own pull request. After the merge you can delete your
branch.
