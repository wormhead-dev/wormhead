# Sounds: WAV readers, the effect table, team speech banks, front-end samples and streams

How WA.exe 3.8.1 reads its sound files, which files it asks for and under
which numbers. `wh-assets` follows it in `wh/assets/sound/wav.hh`,
`wh/assets/sound/sound_tables.hh` and `wh/assets/sound/speech_banks.hh`
(section 11).

## 1. Summary

- WA.exe has **three** WAV readers, not one. The match (effects and team
  speech) reads the file itself, walking the RIFF chunks. The front end (FESfx, fanfares, the speech
  preview) reads with winmm's `mmio` calls. The music streams use `mmio` too,
  in a reader of their own. They accept different files: section 5 has the
  comparison.
- None of them converts anything. The 18-byte `WAVEFORMATEX` (from the file)
  and the `data` bytes go to DirectSound as they are; DirectSound mixes 8-bit
  unsigned or 16-bit signed PCM itself. Only the front-end and stream readers
  check `wFormatTag == 1`; the match reader leaves every format check to
  `IDirectSound::CreateSoundBuffer`.
- Ignored chunks: everything except `fmt ` and `data` (`LIST`, `smpl` loop
  points, `cue `, `fact`). Odd chunk sizes are skipped with their pad byte.
- Effects: a 126-entry table of `{id, name}`, ids 1..126, path
  `data\wav\Effects\<name>.wav`; the id is the sample slot and the number the
  game plays. Missing or bad files are silent, never an error.
- Speech: a 61-entry table of `{category, name}`, 54 categories (1..56
  without 21 and 54); equal neighbours are alternative file names. Per team,
  `<base>\<bank>\<name>.wav`; when every alternative fails, the **last**
  alternative's name is tried in the default bank. Loaded samples get ids
  127, 128, ... in load order, deduplicated by the relative path
  `<bank>\<name>.wav`.
- Banks live in `Data\User\Speech\<bank>` (44 retail banks) or
  `<game dir>\User\Speech\<bank>` (user banks). A bank folder that cannot be
  entered is replaced before the match by the default bank (chosen by the
  player's country).
- Front end: 28 FESfx samples loaded at start-up; **any failure is fatal**
  (message box `START_SOUND_LOAD_ERROR`, and the game does not start).
- The game's own files: all 2,776 `.wav` are canonical
  `RIFF{fmt (16), data, [LIST/smpl/cue]}` PCM, no odd chunks, no truncation,
  RIFF sizes exact; 16-bit except one 8-bit effect; all three readers load
  all of them identically.

## 2. Who reads what

| files | reader | read when | path WA builds | on failure |
|---|---|---|---|---|
| effects, `DATA\Wav\Effects` | match | the match's effect bank (section 6) | `data\wav\Effects\<name>.wav` | slot empty, silent |
| team speech, `Data\User\Speech\<bank>` / `User\Speech\<bank>` | match | the teams' banks (section 7.1) | `<base>\<bank>\<name>.wav` | next alternative, then default bank, then silent |
| front-end table (28) `FESfx` | front end | at start-up, and again after DirectSound is set up again (a windowed display restored, a match left) | `fesfx\<file>.wav` | **fatal at start-up**; ignored the later times |
| title/armoury FESfx (6) | front end | the title and the armoury | `FESfx\<file>.wav` | result ignored, silent |
| ad-hoc FESfx by name | front end | a few screens | `fesfx\%s.wav` | not played |
| fanfares `DATA\User\Fanfare` | front end | a team's fanfare | `<data root>\user\Fanfare\%s.wav` or `user\Fanfare\%s.wav` | the country's default fanfare, else nothing |
| speech preview (team editor) | front end | the team editor's test button | `<root>\user\speech\<bank>\<name>.wav` | not played |
| music `DATA\Streams` (in match) | stream | the match's music | `<streams folder>/<file>` | track not played |
| music `DATA\Streams` (front end) | stream | the front end's music | `<data root>\streams\%s.wav` | not played |

The data root is `"Data"` on an installed game, else `"<cd>:\Data"`. WA's
working directory is the game folder, so every relative path above is
relative to `WA\`. All lookups go through Windows and are
**case-insensitive**: 67 of the 126 effect names differ from the retail file
names in case only (`LongbowImpact` vs `LongBowImpact.wav`, `Cough1` vs
`COUGH1.WAV`). A reader on a case-sensitive file system must match names
case-insensitively.

## 3. The match reader

It loads a file into a sample slot and answers 1 or 0. The sound system
keeps 500 slots (index = sample id) and a running count of the bytes loaded.

1. No DirectSound: answer **1**, nothing read.
2. An id outside 1..499: 0.
3. A slot already filled: 0 (a slot is never reloaded).
4. `fopen(path, "rb")` fails: 0.
5. It reads the RIFF tag (4 bytes) and the size (4 bytes), notes
   `riffEnd = ftell() + size` (a 32-bit add), and reads the form (4 bytes).
   A tag that is not `RIFF` or a form that is not `WAVE`: 0. When the file is
   shorter than 12 bytes the three values are never written, so they are
   unset (in practice the answer is 0).
6. If `ftell() >= riffEnd`, compared **signed**: answer **1** with no sample
   (for example a RIFF size of 0 to 4, or a RIFF size of 0x7FFFFFF8 or more,
   which makes `riffEnd` negative).
7. Then, until a sample is loaded:
   - It reads a chunk's tag and size into the same values as before. At the
     end of the file `fread` stores nothing, so **the tag and the size keep
     the previous chunk's values** (a partial read overwrites only the low
     bytes).
   - `next = (ftell() + size + 1) & ~1` (a 32-bit wrap).
   - `next > riffEnd`, compared **unsigned**: 0. This is checked for every
     chunk, `fmt ` and `data` included, before the tag is looked at.
   - `fmt `: a size over 18 (unsigned) gives 0. Otherwise an 18-byte
     `WAVEFORMATEX` is zeroed and `size` bytes read into it (a short read
     leaves the rest zero). A later `fmt ` chunk replaces an earlier one.
   - `data`: without a format, 0. A DirectSound buffer is made for the
     format and `size` (on failure, 0), and locked (on failure, 0, and the
     buffer stays in the slot). `size` bytes are read into it **unchecked**:
     a short read leaves the rest of the buffer as DirectSound made it. The
     byte count grows by `size`, the buffer is unlocked (its answer
     ignored), and the sample is loaded.
   - Any other tag is skipped.
   - It seeks to `next`, and stops when `ftell() >= riffEnd` (**signed**).
8. Answer **1**, whether or not a `data` chunk was found.

The buffer is made with `DSBUFFERDESC{dwSize 0x24, dwFlags 0xE8 or 0x80E8,
dwBufferBytes = size, lpwfxFormat = the format}`: 0xE8 is LOCSOFTWARE |
CTRLFREQUENCY | CTRLPAN | CTRLVOLUME, and 0x8000 (GLOBALFOCUS) is added
when an option of the game's is set, presumably "play audio in background".
The format passed is 20 bytes: the 18 read and 2 never written. On failure
the slot stays empty.

Consequences a reader must reproduce or name:

| input | WA.exe |
|---|---|
| file missing | 0 |
| shorter than 12 bytes | compares values never written: in practice 0, formally undefined |
| not `RIFF`/`WAVE` | 0 |
| RIFF size leaves no room (`12 >= riffEnd`, signed) | 1, no sample (silent) |
| a chunk whose padded end is past `riffEnd` | 0, even if it is the `data` chunk; an **odd** `data` (or any) chunk whose pad byte the RIFF size does not count fails |
| `fmt ` > 18 bytes (`WAVE_FORMAT_EXTENSIBLE` 40, ADPCM 20 or 50) | 0 |
| `fmt ` < 16 bytes | missing fields are zero (e.g. a 14-byte `WAVEFORMAT` has 0 bits per sample); DirectSound decides |
| `fmt ` 16 bytes | `cbSize = 0` |
| `data` before `fmt ` | 0 |
| no `data` chunk | 1, no sample (silent) |
| `data` larger than the file but inside `riffEnd` | 1; the buffer has the declared size, the tail is DirectSound's initial content |
| RIFF size larger than the file, no `data` reached | stale-chunk walk: the last chunk header is re-used from the end of the file; a stale `fmt ` re-zeroes the format; ends with 0 (past `riffEnd`) or 1; **a stale zero-size chunk loops forever** (WA hangs) |
| non-PCM tag, bad channels/bits/rate/block align, size < 4 or > 0x0FFFFFFF | whatever `CreateSoundBuffer` decides (not in WA.exe) |
| second load into the same id | 0 |

## 4. The front-end reader

It loads a file into a front-end sample, which keeps a record of its buffer,
its path, its format and its size. Its errors go into a ring of 16 that the
front end reports.

1. No DirectSound: success, nothing read (so without a sound device no
   front-end file is ever checked).
2. `mmioOpenA(path, NULL, MMIO_ALLOCBUF)` fails: error **2091** "mmioOpen".
3. `mmioDescend(MMIO_FINDRIFF, fccType 'WAVE', no parent)`: scans top-level
   chunks for `RIFF` with form `WAVE`; on failure error **2092**
   "mmioDescend".
4. `mmioDescend(MMIO_FINDCHUNK 'fmt ', parent RIFF)`; on failure 2092
   "mmioDescend".
5. The format chunk is read, **at most 1024 bytes**. More than 1024 bytes
   (when the file has them) are undefined, in practice a crash. A short
   read is undefined too, then
   error 2092 "mmioRead".
6. The first 18 bytes are the format; for a 16-byte `fmt ` the `cbSize` is
   unset (DirectSound ignores it for PCM).
   `wFormatTag != 1`: error **2093** (no text).
7. `mmioAscend(fmt)`, then `mmioDescend(MMIO_FINDCHUNK 'data', parent RIFF)`
   from **after** `fmt `: a `data` chunk before `fmt ` is not found (2092
   "mmioDescend").
8. `data.cksize == 0`: error 2092 (no text).
9. The sample's previous record is freed (its name and the record, **not**
   its DirectSound buffer), a new record made, and `CreateSoundBuffer` called
   with `DSBUFFERDESC{0x24, 0xE2 [| 0x8000], size, &fmt}` (0xE2 = STATIC |
   CTRLFREQUENCY | CTRLPAN | CTRLVOLUME; GLOBALFOCUS only with the option of
   section 3 and a focus argument of 0 or more; the `menu-loop` entry passes
   -1). On failure, an error "IDirectSound::CreateSoundBuffer" with its
   HRESULT.
10. `Lock(0, size)`, `mmioRead(size)`: a short read is error 2092 "mmioRead"
    (the buffer made leaks; on a Lock failure the mmio handle leaks too).
11. `Unlock`, `mmioClose`; the record keeps the buffer, a copy of the path,
    the format (18 bytes) and the data's size. Success.

When DirectSound reports a buffer lost (`DSBSTATUS_BUFFERLOST`), the front
end runs this reader again with the record's path (error 2090 without a
record, 2102 without a path).

## 5. The stream reader

It opens a stream and answers an HRESULT. The stream takes the file's full
path (`_fullpath`), and a timer refills its buffer as it plays.

1. `mmioOpenA(path, {cchBuffer 1024}, MMIO_ALLOCBUF)` fails: E_INVALIDARG.
2. `mmioDescend(no flags)`: the **first** chunk must be `RIFF`/`WAVE`, else
   DSERR_BADFORMAT (0x88780064).
3. The `fmt ` chunk is found inside the RIFF chunk and read: a `fmt `
   larger than 0xFFFF bytes is **undefined**, in practice a crash. A short read:
   DSERR_BADFORMAT. `min(cksize, 18)` bytes are copied into a zeroed format;
   `wFormatTag != 1`: DSERR_BADFORMAT.
4. `mmioAscend`, `mmioSeek(RIFF data offset + 4)` (back to just after
   `WAVE`), then `mmioDescend(FINDCHUNK 'data', parent RIFF)`: here `data`
   may come **before** `fmt `.
5. The data chunk is kept; nothing else is read now.

Playback facts a player needs: the buffer is
`bufferSegments * (int64)(nAvgBytesPerSec / 1000.0 * refillMs)` bytes
(floating-point arithmetic; the music's flags give 4 segments of 400 ms)
with `DSBUFFERDESC.dwFlags = 0xE8` (no STATIC). A file on a removable drive
(`GetDriveTypeA == DRIVE_REMOVABLE`) is refused (E_FAIL). Every read is
clamped to `cksize - bytesRead - 256` (**unsigned**), so the **last 256 bytes
of every stream are never played**, and a `data` chunk shorter than 256
bytes underflows and reads on to the end of the file. A looping stream
restarts at the data offset **+ 4** (the first 4 bytes, one stereo 16-bit
frame, play only once); a short `mmioRead` with the repeat flag set means
"end of data, loop".

### 5.1 Reader comparison

| | match | front end | stream |
|---|---|---|---|
| finds RIFF | must start the file | first top-level `RIFF`/`WAVE` anywhere | must be the first chunk |
| `fmt ` size | 0..18 (zero-filled) | any up to 1024 (beyond: the game crashes) | any up to 0xFFFF (beyond: the game crashes) |
| tag check | none (DirectSound) | `== 1` (2093) | `== 1` |
| `data` position | after `fmt ` | after `fmt ` | anywhere in the RIFF |
| chunk past RIFF end | fails (0) | OS `mmioDescend` semantics | OS semantics |
| odd chunk | padded skip | padded skip | padded skip |
| unpadded odd chunk | misreads the next header (all three); as the last chunk it fails because its padded end is past `riffEnd` | misreads the next header | misreads the next header |
| empty `data` | DirectSound refuses (< 4 bytes) | 2092 | allowed (reads to EOF) |
| no `data` | success, no buffer | 2092 | DSERR_BADFORMAT |
| truncated `data` | success, tail unset | 2092 "mmioRead" | treated as end of stream |
| conversion | none | none | none |

## 6. The effect bank

The match loads its effects as it is set up, when the match has a sound
system and a flag whose meaning isn't known yet is clear, right before the
teams' banks. For each entry, in table order, until the name is empty or the
id 0: the match reader loads `data\wav\Effects\<name>.wav` (the path cut
at 255 characters) into slot `id`, its answer **ignored**, then the loading
bar moves one step (the bar's total is
`teamCount * 56 + 126 + 0x2AD`).

The table has 126 entries of `{sampleId, name}` and an empty one at its end.
Ids are 1..126, each exactly once; the id is the sound system's slot and the
value callers pass to play it: its low 16 bits are the sample id, 0x10000
plays it looped (`DSBPLAY_LOOPING`) and 0x20000 ignores the master volume;
an empty slot or an id outside 1..499 gives -1 and nothing plays. A play
duplicates the slot's buffer and sets its frequency to the buffer's own
`GetFrequency()` (the file's `nSamplesPerSec`) times the 16.16 pitch and the
system's rate ratio, capped at 200000 Hz, so the file's rate is part of the
game's pitch arithmetic. Ids are the stable numbering; the load order
matters only for the progress bar.

| id | name in WA.exe | load order |
|---:|---|---:|
| 1 | `Morse` | 1 |
| 2 | `CrowdPart1` | 35 |
| 3 | `CrowdPart2` | 36 |
| 4 | `NukePart1` | 37 |
| 5 | `NukePart2` | 38 |
| 6 | `FrenchAnthem` | 39 |
| 7 | `IndianAnthem` | 40 |
| 8 | `Twang1` | 41 |
| 9 | `Twang2` | 42 |
| 10 | `Twang3` | 43 |
| 11 | `Twang4` | 44 |
| 12 | `Twang5` | 45 |
| 13 | `Twang6` | 46 |
| 14 | `Cough1` | 2 |
| 15 | `Cough2` | 3 |
| 16 | `Cough3` | 4 |
| 17 | `Cough4` | 5 |
| 18 | `Cough5` | 6 |
| 19 | `Cough6` | 7 |
| 20 | `DonorCardAppears` | 8 |
| 21 | `DonorCardCollect` | 9 |
| 22 | `FlameThrowerAttack` | 10 |
| 23 | `FlameThrowerLoop` | 11 |
| 24 | `Freeze` | 12 |
| 25 | `UnFreeze` | 13 |
| 26 | `JetPackStart` | 26 |
| 27 | `JetPackFinish` | 27 |
| 28 | `LongbowImpact` | 14 |
| 29 | `LongbowRelease` | 15 |
| 30 | `NukeFlash` | 16 |
| 31 | `ScalesOfJustice` | 17 |
| 32 | `UnderWaterLoop` | 23 |
| 33 | `VikingAxeImpact` | 21 |
| 34 | `VikingAxeRelease` | 22 |
| 35 | `WormLanding` | 20 |
| 36 | `JetPackLoop1` | 18 |
| 37 | `JetPackLoop2` | 19 |
| 38 | `MoleBombDiggingLoop` | 31 |
| 39 | `MoleBombWalkLoop` | 32 |
| 40 | `MoleBombSqueak` | 33 |
| 41 | `SkunkGasLoop` | 30 |
| 42 | `SkunkWalkLoop` | 28 |
| 43 | `SkunkSqueak` | 29 |
| 44 | `Armageddon` | 24 |
| 45 | `StartRound` | 25 |
| 46 | `CameraPan` | 34 |
| 47 | `Walk-Compress` | 121 |
| 48 | `Walk-Expand` | 122 |
| 49 | `CowMoo` | 47 |
| 50 | `SheepBaa` | 48 |
| 51 | `PigeonCoo` | 49 |
| 52 | `AirStrike` | 50 |
| 53 | `BlowTorch` | 51 |
| 54 | `WormPop` | 52 |
| 55 | `Sizzle` | 53 |
| 56 | `SnotPlop` | 58 |
| 57 | `Splash` | 59 |
| 58 | `Splish` | 60 |
| 59 | `Petrol` | 61 |
| 60 | `WormBurned` | 62 |
| 61 | `SalvationArmy` | 54 |
| 62 | `MagicBullet` | 55 |
| 63 | `WormSpring` | 57 |
| 64 | `VaseSmash` | 99 |
| 65 | `OldWoman` | 56 |
| 66 | `Fuse` | 63 |
| 67 | `Teleport` | 64 |
| 68 | `Communicator` | 65 |
| 69 | `Explosion1` | 66 |
| 70 | `Explosion2` | 67 |
| 71 | `Explosion3` | 68 |
| 72 | `ThrowPowerup` | 69 |
| 73 | `ThrowRelease` | 70 |
| 74 | `RocketPowerup` | 71 |
| 75 | `RocketRelease` | 72 |
| 76 | `SuperSheepRelease` | 73 |
| 77 | `SuperSheepWhoosh` | 74 |
| 78 | `UziFire` | 75 |
| 79 | `MinigunFire` | 76 |
| 80 | `ShotgunFire` | 77 |
| 81 | `ShotgunReload` | 78 |
| 82 | `HandgunFire` | 79 |
| 83 | `Ricochet` | 80 |
| 84 | `Drill` | 81 |
| 85 | `DrillImpact` | 82 |
| 86 | `NinjaRopeFire` | 83 |
| 87 | `NinjaRopeImpact` | 84 |
| 88 | `MineArm` | 85 |
| 89 | `MineTick` | 86 |
| 90 | `MineDud` | 87 |
| 91 | `WeaponHoming` | 88 |
| 92 | `PauseTick` | 89 |
| 93 | `TimerTick` | 90 |
| 94 | `SuddenDeath` | 91 |
| 95 | `KamikazeRelease` | 98 |
| 96 | `BaseballBatRelease` | 92 |
| 97 | `BaseballBatImpact` | 93 |
| 98 | `BaseballBatJingle` | 94 |
| 99 | `DragonBallRelease` | 95 |
| 100 | `DragonBallImpact` | 96 |
| 101 | `FirePunchImpact` | 97 |
| 102 | `HolyDonkey` | 100 |
| 103 | `HolyDonkeyImpact` | 101 |
| 104 | `HolyGrenade` | 102 |
| 105 | `HolyGrenadeImpact` | 103 |
| 106 | `FrozenWormImpact` | 104 |
| 107 | `MineImpact` | 106 |
| 108 | `WormImpact` | 105 |
| 109 | `CrossImpact` | 107 |
| 110 | `CrateImpact` | 108 |
| 111 | `BananaImpact` | 109 |
| 112 | `GirderImpact` | 110 |
| 113 | `GrenadeImpact` | 111 |
| 114 | `OilDrumImpact` | 112 |
| 115 | `CratePop` | 113 |
| 116 | `KeyClick` | 114 |
| 117 | `KeyErase` | 116 |
| 118 | `WormSelect` | 115 |
| 119 | `CursorSelect` | 117 |
| 120 | `WarningBeep` | 118 |
| 121 | `LoadingTick` | 0 |
| 122 | `TeamDrop` | 119 |
| 123 | `TeamBounce` | 120 |
| 124 | `Collect` | 123 |
| 125 | `ThrowPowerdown` | 124 |
| 126 | `RocketPowerdown` | 125 |

(`WormSelect`'s and `Armageddon`'s names are texts the game uses elsewhere
too; `Collect` is shared with the speech table.)

## 7. Team speech banks

### 7.1 In the match

The teams' banks are loaded after the effects. A table of
`sample ids[6][60]` (by team and category) is cleared, then each team's bank
is loaded, for `team = 0 .. teamCount-1`, with the team's base path and bank
name, walking the speech table from its first entry until the name is
empty:

```
i = 0
while table[i].name:
    rel  = bankName + "\\" + table[i].name + ".wav"     # at most 255 characters
    full = basePath + "\\" + rel                         # at most 255 characters
    if load_team_sample(team, table[i].category, rel, full):
        while table[i+1].category == table[i].category: i += 1   # skip the other alternatives
        i += 1
    elif table[i+1].category == table[i].category:
        i += 1                                                   # try the next alternative
    else:                                                        # last alternative failed
        rel  = defaultBankName + "\\" + table[i].name + ".wav"
        full = defaultBasePath + "\\" + rel
        load_team_sample(team, table[i].category, rel, full)     # result ignored
        i += 1
```

`load_team_sample` answers 0 or 1:

1. It looks for `rel` among the names loaded so far (up to 360 names of 64
   bytes each), by an exact, **case-sensitive** `strcmp`. Found at k: the
   team's category takes `127 + k`, the loading bar moves one step, and the
   answer is 1.
2. Otherwise `id = 127 + count`, and the match reader loads `full` into it;
   0: the answer is 0 (nothing assigned, no step).
3. The team's category takes `id`; `rel` is kept as name `count` (its first
   63 bytes and a terminator); `count` grows by one; the bar moves one step;
   the answer is 1.

Consequences:

- Ids: speech samples are 127, 128, ... in the order they are first loaded;
  teams sharing a bank share ids. The key is the **relative** path, so a
  user bank and a built-in bank with the same name share samples (whichever
  loads first wins), and a relative path of 64 characters or more never
  matches its truncated key (it is reloaded under a new id each time). At
  most 6 x 54 = 324 distinct samples per match (ids up to 450, inside the
  499 limit; the names hold 360).
- "Success" means the match reader answered 1, which includes a valid RIFF
  without a `data` chunk and a missing DirectSound device: such a file stops
  the alternative search and leaves its category silent.
- The fallback uses the **last** alternative's name: `OhDeer`, `oof1`,
  `oof2`, `oof3`, `TakeOver`, `UhOh`. No retail bank (English included) has
  those names, so for a bank that lacks every alternative of categories 33,
  35, 36, 37, 48 or 50 the fallback fails and the category stays silent.
- Categories 21 and 54 have no table entry (their alphabetical places,
  between `Hello` and `Hurry` and between `WhatThe` and `YesSir`, suggest
  `Hmm` and `Wobble`): retail banks' `HMM.WAV` and `WOBBLE.WAV` are never
  loaded, and every team's categories 21 and 54 stay 0 (silent if played).
- The match reads the table by the team's number counted from 1, as
  `ids[team - 1][category]` (e.g. `[2]` Boring, `[22]` Hurry, `[35 + roll]`
  ooff1-3, `[38 + roll]` ow1-3).
- The base path and the bank name come from fixed fields of 129 and 65
  bytes (below); with terminated contents the paths stay well under
  255 characters (128 + 1 + 64 + 1 + 15 + 4 = 213).

### 7.2 Where the base paths and bank names come from

The match's settings keep a base path (129 bytes) and a bank name (65
bytes) for the default bank and for each of the six teams.

- The default bank's are filled as the game reads its options: the base is
  `<data root>\user\speech` and the name is the player's default bank (64
  bytes of it).
- A team's are filled by the team selection, as the match is set up: for
  each team it copies the 65-byte bank name from the team's record and sets
  the base to `"<root>\user\speech"`, with the data root (`"Data"`) as root
  when the team's bank is a built-in one, else the game folder (a user
  bank). Then it `_chdir`s to `"<base>\<bank>"`; if that fails (the bank
  folder does not exist), the team gets the base
  `"<data root>\user\speech"` and the player's default bank, or, in a case
  not followed further (probably an online one), the default bank of a
  country found through the team's owner. It sets the working directory
  back to the game folder afterwards.

The player's default bank is set at start-up from the player's country;
countries outside 2..49 give "English":

| bank | country ids |
|---|---|
| English | 0, 1 (United Kingdom), 7 Canada, 8 Croatia, 9 Bosnia, 10 Cyprus, 11 Czech, 18 Hong Kong, 20 Iceland, 21 India, 22 Indonesia, 26 Israel, 28 Japan, 31 Malaysia, 32 Malta, 34 Morocco, 36 New Zealand, 41 Romania, 43 Singapore, 48 Turkey, > 49 |
| American | 23 Iran, 24 Iraq, 49 United States |
| Hispanic | 2 Argentina |
| Australian | 3 Australia |
| German | 4 Austria, 16 Germany, 29 Liechtenstein, 30 Luxembourg, 47 Switzerland |
| French | 5 Belgium, 14 France |
| Portuguese | 6 Brazil, 39 Portugal |
| Danish-Pyrus | 12 Denmark |
| Finnish | 13 Finland |
| Russian | 15 Georgia, 42 Russia |
| Greek | 17 Greece |
| Hungarian | 19 Hungary |
| Irish | 25 Ireland |
| Italian | 27 Italy |
| Spanish | 33 Mexico, 40 Puerto Rico, 45 Spain |
| Dutch | 35 Holland |
| Norwegian | 37 Norway |
| Polish | 38 Poland |
| Africaan | 44 South Africa |
| Swedish | 46 Sweden |

### 7.3 The speech table

61 entries of `{category, name}`, and an empty one at its end.

| table index | category | name in WA.exe | role |
|---:|---:|---|---|
| 0 | 1 | `Amazing` | only |
| 1 | 2 | `Boring` | only |
| 2 | 3 | `Brilliant` | only |
| 3 | 4 | `Bummer` | only |
| 4 | 5 | `Bungee` | only |
| 5 | 6 | `ByeBye` | only |
| 6 | 7 | `Collect` | only |
| 7 | 8 | `ComeOnThen` | only |
| 8 | 9 | `Coward` | only |
| 9 | 10 | `DragonPunch` | only |
| 10 | 11 | `Drop` | only |
| 11 | 12 | `Excellent` | only |
| 12 | 13 | `Fatality` | only |
| 13 | 14 | `Fire` | only |
| 14 | 15 | `FireBall` | only |
| 15 | 16 | `FirstBlood` | only |
| 16 | 17 | `Flawless` | only |
| 17 | 18 | `GoAway` | only |
| 18 | 19 | `Grenade` | only |
| 19 | 20 | `Hello` | only |
| 20 | 22 | `Hurry` | only |
| 21 | 23 | `IllGetYou` | only |
| 22 | 24 | `Incoming` | only |
| 23 | 25 | `Jump1` | only |
| 24 | 26 | `Jump2` | only |
| 25 | 27 | `JustYouWait` | only |
| 26 | 28 | `Kamikaze` | only |
| 27 | 29 | `Laugh` | only |
| 28 | 30 | `LeaveMeAlone` | only |
| 29 | 31 | `Missed` | only |
| 30 | 32 | `Nooo` | only |
| 31 | 33 | `OhDear` | first choice |
| 32 | 33 | `Oh Dear` | alternative |
| 33 | 33 | `OhDeer` | last alternative (fallback name) |
| 34 | 34 | `OiNutter` | only |
| 35 | 35 | `ooff1` | first choice |
| 36 | 35 | `oof1` | last alternative (fallback name) |
| 37 | 36 | `ooff2` | first choice |
| 38 | 36 | `oof2` | last alternative (fallback name) |
| 39 | 37 | `ooff3` | first choice |
| 40 | 37 | `oof3` | last alternative (fallback name) |
| 41 | 41 | `Oops` | only |
| 42 | 42 | `Orders` | only |
| 43 | 43 | `Ouch` | only |
| 44 | 38 | `ow1` | only |
| 45 | 39 | `ow2` | only |
| 46 | 40 | `ow3` | only |
| 47 | 44 | `Perfect` | only |
| 48 | 45 | `Revenge` | only |
| 49 | 46 | `RunAway` | only |
| 50 | 47 | `Stupid` | only |
| 51 | 48 | `TakeCover` | first choice |
| 52 | 48 | `TakeOver` | last alternative (fallback name) |
| 53 | 49 | `Traitor` | only |
| 54 | 50 | `Uh-Oh` | first choice |
| 55 | 50 | `UhOh` | last alternative (fallback name) |
| 56 | 51 | `Victory` | only |
| 57 | 52 | `WatchThis` | only |
| 58 | 53 | `WhatThe` | only |
| 59 | 55 | `YesSir` | only |
| 60 | 56 | `YoullRegretThat` | only |

Note the order: `ow1`-`ow3` (38-40) are loaded after `Ouch` (43).

### 7.4 The team editor (front end)

The team editor lists a bank for its "test this soundbank" button: the path
is `"%s\\user\\speech\\%s"` with the game folder for a user bank (from
`user\Speech`) and the data root for a built-in one (from
`<data root>\user\Speech`). It `_chdir`s there and runs `_findfirst("*.wav")`,
keeping the base name (`_splitpath`) of every entry that is not a directory
and has a size above 0 (signed), at most **57**, each in 20 bytes; the copy
is an unbounded `strcpy`, so a base name over 19 characters runs into the
next one. Then it `_chdir`s back to the game folder. If the selected bank is
out of range, its name is unset. The button plays
one of the names at random through the front-end reader.

## 8. Front-end samples, fanfares and streams (brief)

- **The FESfx table**: 28 entries of `{path, focus argument}`, all
  `fesfx\<name>.wav`: borderoff, borderon, changegraphicsstyle,
  changetoeditmode, changetopreviewmode, changewatertype,
  clearandgeneratethumbnail, decreaseiconnumber, doinvert, editwaterlevel,
  emptyfill, importselect, increaseiconnumber, KEYCLICK, KEYERASE, makeholes,
  maketunnels, newthumbnailappear, previewcomplete, solidfill,
  trashlandscape, TurnFillOn, undo, softclick, menu-loop (focus argument -1),
  negative-soft, positive, cantclickhere. At start-up each entry is loaded in
  turn; the first failure releases everything, shows
  `START_SOUND_LOAD_ERROR` (language id 0x783), and **the game does not
  start**. With no DirectSound device every entry "succeeds" without reading
  the file.
- Other FESfx (front-end reader, result ignored): heartbeat, meganuke,
  letterbang (focus argument 1), Twang1 (1) for the title, armoury-close,
  armoury-open. A few screens play `fesfx\%s.wav` by name (changetoeditmode,
  positive, solidfill, armoury-open/close, borderon/off, twang1,
  changetopreviewmode). `FESfx\sfxlist.txt` is not read by WA.exe.
- **Fanfares** (front-end reader): a team's fanfare is
  `<data root>\user\Fanfare\<name>.wav` (built-in) or
  `user\Fanfare\<name>.wav` (user); on failure the country's default plays,
  by the country less 1 (UK, Argentina, ... USA; "Simple" for several
  countries and out of range; `default_fanfare` has the whole map).
- **Music streams** (stream reader, `DATA\Streams`, all 16-bit stereo PCM):
  in the match, track 1..11 = `ingame-01-generic.wav` ...
  `ingame-11-rain&surf.wav`, 12 = `suddendeath2-loop.wav`, 13 =
  `suddendeath1-loop.wav`, path `"%s/%s"` with the streams folder
  `"<data root>\streams"`, set as the game reads its options, which also
  fills a 16-entry playlist with `rand() % 11 + 1`; the stream repeats, with
  400 ms refills in 4 segments, and starts at once. The front end plays
  `<data root>\streams\<name>.wav` for title, stats, new-lose,
  new-win-bronze, new-win-silver, new-win-gold, new-win-gold-special. At
  start-up the game sums 25 bytes at a fixed place in each of the 15 stream
  files and `resource\resource.dat` (an install check; a missing file shows
  an error box).

## 9. WA.exe on bad input, and the error `wh-assets` gives

| case | reader | WA.exe | `WavError` |
|---|---|---|---|
| file missing | match | 0 (effect silent; speech: next alternative / fallback) | the caller's (it applies WA.exe's fallback) |
| file missing | front-end table | fatal start-up error box | the caller's |
| < 12 bytes | match | compares values never written | `TRUNCATED_HEADER` |
| not RIFF/WAVE | all | 0 / 2092 / DSERR_BADFORMAT | `NOT_RIFF_WAVE` |
| RIFF size leaves no chunk room | match | success, no buffer | `NO_DATA` (WA.exe counts the sample as loaded) |
| chunk padded end past RIFF end (incl. unpadded odd chunk) | match | 0 | `CHUNK_PAST_RIFF_END` |
| `fmt ` > 18 | match | 0 | `FORMAT_CHUNK_TOO_LARGE` |
| `fmt ` > 1024 | front end | crash | `FORMAT_CHUNK_TOO_LARGE` |
| `fmt ` > 0xFFFF | stream | crash | `FORMAT_CHUNK_TOO_LARGE` |
| `fmt ` read short | front end | crash | `TRUNCATED_FORMAT` |
| `fmt ` < 16 | front end | the missing fields are unset | `FORMAT_CHUNK_TOO_SMALL` |
| no `fmt ` / `data` before `fmt ` | match, front end | 0 / 2092 | `DATA_BEFORE_FORMAT` / `NO_FORMAT` |
| no `data` | match | success, no buffer | `NO_DATA` (as above) |
| tag != PCM | front end, stream | 2093 / DSERR_BADFORMAT | `NOT_PCM` |
| tag != PCM, channels, bits, rate, block align | match | DirectSound decides | `UNSUPPORTED_FORMAT` (this library's rule: PCM, 1-2 channels, 8/16 bits, 100..200000 Hz, consistent block align) |
| `data` 0 bytes | front end | 2092 | `EMPTY_DATA` |
| `data` < 4 or > 0x0FFFFFFF bytes | match, front end | DirectSound refuses (documented limits) | `BAD_DATA_SIZE` |
| `data` truncated | match | plays what was read, tail unset | none: `Wav::samples` is shorter than `data_size` |
| `data` truncated | front end | 2092 "mmioRead", buffer leaked | `TRUNCATED_DATA` |
| `data` < 256 bytes | stream | read clamp underflows, reads to EOF | `STREAM_TOO_SHORT` |
| RIFF longer than the file, no `data` reached | match | reuses the last chunk header: fails, loads nothing or **hangs** | `TRUNCATED_RIFF` |
| bank name > 64 / base path > 128 chars | speech | the fields are 65 / 129 bytes | `SpeechBankError::NAME_TOO_LONG` |
| more than 6 teams | speech | the game takes six teams at most | `SpeechBankError::TOO_MANY_TEAMS` |

## 10. The game's own files

The game has 2,776 `.wav` files: 126 effects in `DATA\Wav\Effects`, 2,418
speech files in the 44 banks of `DATA\User\Speech`, 120 fanfares, 34 front-end
samples in `FESfx` and 20 streams.

- Every file has a 16-byte `fmt ` first and `data` second, a RIFF size of the file size
  less 8, no odd-sized chunk and no truncation. After `data` come `LIST`, `cue ` and
  `smpl` chunks (loop points WA.exe never reads).
- All are PCM. The effects are mono at 7874 to 22050 Hz, 16-bit but for one 8-bit file.
  Speech is mono 16-bit at 22050 Hz, four files at 44100 Hz. Streams are 16-bit stereo.
- The three readers load every file and agree byte for byte on format and data (but for
  the front-end reader's `cbSize`, section 4).
- Effects: all 126 are there; 67 differ from the table's name in case only.
- Speech banks: 34 satisfy all 54 categories with the first choices. The others use
  one or more of the alternative names (`oof1`-`oof3`, `UhOh`, `Oh Dear`, `OhDeer`,
  `TakeOver`), and one has no file for category 44, which then comes from the default
  bank. Banks also hold files no table entry names; those are never loaded.
- A bank that does not exist falls back sample by sample to the default bank and ends
  with no sample for categories 33, 35, 36, 37, 48 and 50 (7.1).
- `User\Speech` in the game folder is where a player's own banks go.

## 11. In wh-assets

- `wh/assets/sound/wav.hh`: `read_wav` reads a file's bytes by the rules of
  one of the three readers (`WavReader::MATCH`, `FRONTEND`, `STREAM`) and
  gives the format, the place and size of the data, or the `WavError` of
  section 9. `pcm16_samples` turns the data into 16-bit samples for a backend
  that wants them.
- `wh/assets/sound/sound_tables.hh`: the tables of sections 6, 7.3 and 8
  (`effect_files`, `speech_files`, `frontend_sample_files`), `effect_path`, the defaults by country
  (`default_speech_bank`, `default_fanfare`) and `match_track_file`.
- `wh/assets/sound/speech_banks.hh`: `load_team_speech` is section 7.1 as a
  function of the teams' bank places: it calls the caller's loader with each
  path in WA.exe's order and returns each team's sample numbers.
  `team_speech_place` is the first step of 7.2.

The effect numbers and speech categories themselves are in `wh-ids`
(`wh/ids/sound_ids.hh`). The tests are in `tests/assets/`.

## 12. Not verified

- DirectSound's own validation (`CreateSoundBuffer`): which non-PCM tags,
  channel counts, bit depths, rates and block aligns it refuses, and whether
  a buffer size that is not a multiple of the block align is rounded.
  `wh-assets`' `UNSUPPORTED_FORMAT` / `BAD_DATA_SIZE` rule is the documented
  DSBUFFERDESC/WAVEFORMATEX limits, not WA.exe.
- The initial contents of a new DirectSound buffer (what a truncated
  in-match sample plays after the bytes read).
- Windows `mmioDescend` details the front-end and stream readers assume:
  padded skips, and failing once a header would start at or past the
  parent's end (taken from the documentation). No file of the game reaches
  them.
- Exactly what the player sees after a short `fmt ` in the front end, or a
  `fmt ` past its limit: a crash, wrong sound or nothing, depending on the
  Windows version.
- The option behind GLOBALFOCUS: "play audio in background"
  (`H_PLAYAUDIOINBACKGROUND`) is the likely one.
- The team selection's second fallback (a bank from a country found through
  the team's owner): what decides it.
- Whether anything plays speech categories 21 or 54, or plays effect ids
  outside the table (all 126 slots are filled from the table).
- Replays: whether the bank names in a replay pass through the same
  front-end `_chdir` fallback before the match.
- Stream playback on a truncated `data` chunk (a short `mmioRead` is taken
  as the end); the 256-byte tail and the loop restart at data + 4 are as the
  game reads the stream, not heard.
