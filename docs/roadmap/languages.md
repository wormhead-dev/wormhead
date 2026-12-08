# Languages

Planned on the [roadmap](../roadmap.md): the menus and the match in more
languages.

## What the player sees

Settings > General gets a **Language** row. It changes the menus and the
match at once, with no restart. The first languages are:

- English;
- Polish;
- the original game's other languages: Dutch, Finnish, French, German,
  Italian, Portuguese (Brazil), Russian and Spanish.

The match's own words come from the original game's language file for the
same language. Those words are its messages, such as a worm's turn or
"drowned", and the weapons' names on the panel.

## How it works

- **A catalog per language.** WORMHEAD's own texts are kept in gettext
  `.po` catalogs, with the English text as the key. A catalog is named by
  the same stem as the original game's language file (`Polish.po` beside
  the game's `Polish.txt`), so one choice picks both. Catalogs are
  installed in `languages/` beside the program.
- **The pages** (RmlUi) are translated as they are loaded. Changing the
  language reloads the pages on screen. Texts built in C++ (values, counts,
  reasons) take the catalog and translate everything they put together.
  A plural uses the language's own plural rule.
- **Every text has a note.** Each text gets a short written note saying
  where it shows and what it means. The note goes into the catalog for the
  translator. A check fails when a text has no note, or when a
  translation's placeholders differ from the English.
- **Fonts.** The title font has no Cyrillic, so Russian falls back to the
  body font. A test checks that every catalog's letters are covered by a
  loaded font.
- **What stays English:** the logs, and the default name of a hosted game
  (other players see it in their own lists).

## Rules it keeps

- Nothing in a match depends on the language. Commands, checksums and the
  wire are the same in every language.
- The original game's language files are read from the player's own copy;
  none goes into the repository (rule 1).

## Tests

- The catalog reader, plural rules and placeholders.
- Every page loaded in a test language (a "Pirate" catalog where every
  text changes) shows no untranslated text.
- The catalog check: every text has a note, and every translation keeps its
  placeholders.
- Screenshots of the longest translations at the smallest window, so
  nothing is cut off.

## Size

Estimate:

- about 2,000 lines of code and 1,000 of tests;
- the catalogs themselves, about 800 texts each.

## Order

1. The catalogs and the pages in the chosen language.
2. Texts built in code, and the Language setting.
3. English and Polish: the English is simplified where it is
   overcomplicated, and the Polish is reviewed by a native speaker.
4. The other eight languages, translated from the notes, then fixed by
   native speakers over time.

## Open questions

- Should a player be able to pick a language the original game has no file
  for? Then the match's own words fall back to English.
