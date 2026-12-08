# The match's sound

How WORMHEAD plays a match's sound: what WA.exe does (section 1), the layers
of `wh-audio` (sections 2 to 4), the cues the simulation tells and how the
classic director answers them (section 5), and how it is checked (section 8).

`wh-audio` (`code/engine/audio`, namespace `wh::audio`) turns what the match
says it wants heard, and the match's state read-only, into voices on a mixer
that knows no device. It has no SDL, no DirectSound, no platform header and
no global state, and it never draws from the match's random generators.

## 0. In short

- **The shape is our own; WA.exe is a profile.** Four layers, each
  replaceable: a **sound bank** (what a cue's sound is), a **director**
  (which cues become voices, how loud, where, for how long), a **mixer**
  (voices to stereo PCM) and a **backend** (the app's audio stream, or a
  recorder in the tests).
- WA.exe's rules are the director's **classic profile**: eight voices with
  priority stealing, 64 handles, the 3/4 start volume, the logarithmic volume
  table, the stereo falloff from the camera, the end-of-step queue of 16, and
  the silence gates of a replay. They are reproduced, so WORMHEAD sounds like
  the original game. Another profile can have more voices or real spatial
  sound without touching the simulation or the bank.
- **The simulation says what, the sound decides how.** wh-sim tells sound
  cues as match events, where WA.exe plays, re-levels or stops a match
  sound. The handles WA.exe's objects keep are not match state; wh-audio
  keeps them, by the owning object and a slot number.

## 1. What WA.exe does

The match's sound and the front end's sound are two separate systems. Both
reach DirectSound directly; neither knows the other.

### 1.1 The match's voices

The match's sound system owns DirectSound, a primary buffer, 500 loaded samples
(one buffer each, numbers 1 to 499) and **eight playing slots**. What the match
asks of it:

- let go of the untracked slots whose buffer stopped;
- retune every playing slot to `rate * multiplier / divisor` (the slow motion of
  an instant replay);
- play a sound untracked (the loop flag is cleared), or tracked, which returns a
  handle 1 to 64, or 0;
- set a tracked handle's pan or volume;
- set the master volume, applied again to every slot not marked full volume;
- say whether a handle's buffer stopped;
- stop a handle and give it back;
- let go of the untracked slots still playing;
- load a sample, and say whether one is loaded.

Both kinds of play choose a slot and start a buffer the same way:

- A request is `sample | flags` (bit 16 loop; bit 17 full volume, where the
  master volume is not applied), a priority, a pitch, a volume and a pan, all
  16.16. Nothing plays when the master volume is 0, the sample number is
  outside 1 to 499 or the sample is missing.
- The slot is the first empty one; else the one with the lowest priority, the
  last of equals (`<=`). If that priority is above the request's, nothing plays.
  A stolen slot's buffer is stopped and its handle loses its slot, but stays
  allocated until it is stopped.
- The buffer is a duplicate of the sample's. Its frequency is
  `sample_rate * pitch >> 16`, then `* multiplier / divisor` (64-bit), capped
  at 200,000 Hz.
- Its volume is **3/4 of the requested volume** (`3 * v / 4`), times the master
  volume unless full volume, converted by a table of 65 millibel steps, index `v
  >> 10`, ten decibels for each halving (0 dB at 0x10000, -10 dB at a half, -60
  dB at 1/64, -100 dB at 0). Its pan uses the same table on `|pan| >> 10`
  counted from the top, negated for a positive pan. Setting a tracked handle's
  volume later leaves the 3/4 **out**, a quirk the classic profile keeps.
- Handles are 64 numbers on a free stack (a stop pushes one back, a tracked play
  pops one), with a used list compacted by swapping with the last. A finished
  tracked buffer keeps its slot until its handle is stopped, so it still counts
  in the slot choice.

### 1.2 Sounds heard from a point: 64 followed channels

The match keeps 64 entries of {followed object, x, y, volume, serial, handle} in
a ring. A positional handle is `serial | 0x40000000`.

- A sound played at a position has its volume clamped to 0x10000, a stereo gain
  and pan computed from the source's position (below), and plays tracked at
  pitch 0x10000 with volume `gain * volume >> 16`. On success it takes the next
  ring entry whose handle is 0 (serials grow from 0x600; entry `serial & 63`)
  and records the followed object (which is then held alive) or none.
- The stereo falloff: when the stereo setting is 0, the gain is 1 and the pan
  0. Otherwise the listener is the camera's presented centre (16.16), and
  two ears sit half a "width" either side, where the width is `(display_width <<
  16 << 16) / stereo_setting` (64-bit, clamped to 32 bits). With `d = 56755 *
  |width| >> 16` (the square root of 3, halved, times the width), each ear hears
  `d^2 / (d^2 + dy^2 + dx_ear^2)` capped at 1, all in 16.16 with 64-bit
  intermediates. The gain is the louder ear; the pan is right minus left.
- Once per engine frame, for each entry with a handle: a free handle is stopped
  and its entry cleared (the object is let go). Otherwise the followed object,
  if any, reports its position, the gain and pan are computed again and the
  handle's volume and pan set.
- When a followed object is destroyed, its entries forget it and keep playing
  where it was last seen. Queued sounds that follow it fall back to the point
  stored when they were queued.

### 1.3 The end-of-step queue: 16 sounds

Most one-off sounds are not played where they are decided. They are appended as
{sample, priority, pitch, volume} to a 16-entry queue. A 17th sound in one step
is dropped, and nothing is queued without a sound system. The last entry can
then be made positional: at an object (which also stores the object's position
at that moment), at a point, or at another object's position.

The engine step plays the queue once the step is over, in queue order, unless
the instant replay's slow motion was just cut short (wh-sim's
`TurnSync::replay_slowdown_over`); then it empties it:

- a positional entry plays as a sound heard from a point, at the object's
  position now or at the stored point if it has no object, unless the silence
  gate below holds or there are no followed channels. Its pitch is lost: always
  0x10000;
- a plain entry plays untracked, with the entry's pitch and volume and pan 0,
  unless the silence gate holds.

### 1.4 Sounds played at once, and the handles objects keep

The rest play where they are decided, through ways that all share the **silence
gate** (a recording played to its end after Space, or played fast to the frame M
marked, which the instant replay's end clears) and give -1 when it holds:

| Way | Heard from | Handle kept |
|---|---|---|
| following an object | its object; also silent just after the replay's slow motion is cut short | positional |
| at a fixed point | a point; the same | positional |
| a team's line at a point | a point | none (0 or 1, flagged) |
| a loop of the manager's | the screen, pitch 1, pan 0; the same | the device's |
| the crate's chime before logic version 35 | the screen, priority 8, untracked | none |

When the match ends, its sound system goes, which stops every buffer still in a
slot, slot by slot (`ClassicDirector::end`).

Before the match, the loading screen ticks: sample 121 plays untracked at
priority 8, pitch 1 + percent / 100, at the settings' volume, each time the
progress has moved 4 percent (`ClassicDirector::loading_tick`). The ticks are
untracked, so their slots are freed only when finished slots are let go (first
as the match's setup ends, before the manager is built, then each frame). Ticks
still playing as the first step runs keep anything quieter than priority 8 out;
when the loading is fast, the first turn's opening line (priority 3) is not
heard.

Objects keep the returned handles:

- every entity, one for its own sound;
- a worm also two for its held loops, and two for its restarted sounds;
- a projectile two for its flight loops;
- the manager two for the nuke's loops;
- the match one, for the charge loop.

Later they restart them, re-level them, stop them or let go once finished.
Destroying an entity stops its own sound.

#### 1.4.1 The handles are not match state

Does anything WA.exe hashes or branches on depend on a handle, or on the
sound system's answer to "has it finished"? No, by two checks.

- **No handle is in the stream.** None of the handles the objects keep is among
  the values the sync stream writes for them.
- **Every "let go if finished" check only stops and clears the handle**: every
  entity's frame for its own sound, a worm's for its two restarted sounds (the
  first is also stopped by a test of the worm's state, whatever the answer), the
  match's charge loop (the bounds test after it reads only the worm), a
  projectile's flight loop, and a strike worm's two sounds.

The game does read the handles themselves to choose its next
**sound** call, in three patterns, and nothing else follows from them:

1. **Held loops** (a worm's two, the manager's ambient loops): an empty handle
   and a volume start the loop, a held handle takes the volume, a volume of 0
   stops it. Whether a start failed (0) decides whether the next tick tries
   again.
2. **Restarts** (a worm's sounds, a projectile's): stop what the handle holds,
   start, store.
3. **Silenced loops kept for later** (the projectile's): when a start gives -1
   (the silence gate), the projectile keeps minus the sample and its loop flag,
   and starts it again on message REPLAY_OVER. The engine posts REPLAY_OVER as the frame reaches
   the mark, and the sync point delivers it when Space cut the instant replay's
   slow motion short. Both are where the silence ends, so the director tries
   again at each step's end once it has ended.

So the answers only change which sound calls follow, never the match. wh-sim
tells what the object wants (section 5.1): `SoundHeld` each frame for pattern 1,
`SoundStarted` for pattern 2, with `retry_while_silent` for pattern 3. The
director keeps the handles and runs the three patterns on its own. In practice:
a replay's sync points are the same with a director attached or not (section 8).

[audio-emit-sites.md](audio-emit-sites.md) says where each cue is told.

### 1.5 Speech

Speech lines are ordinary samples (numbers from 127), found through a per-team
table of 60 categories, filled at the match's start. wh-assets reproduces that
loading (`load_team_speech`, `speech_banks.hh`), with the categories in
`ids::SpeechCategory`
([../formats/assets/sounds.md](../formats/assets/sounds.md)). The match picks a
line's category, often with its own random generator (for example `OW1 + random
% 3` for a worm's cry). The sound then plays like any other sample, queued or
tracked.

The board's "voice lines" are the message board's text, not sound.

### 1.6 Music and streams

The music player streams the tracks of `DATA\Streams` through a streaming buffer
fed by a timer. It cycles a playlist whose order the front end picks with the C
runtime's `rand() % 11 + 1`. Its volume is the master volume times the music
percentage.

wh-sim tells `MusicTurnStarted` where a turn's start asks the player to move on,
and `MusicTrackLooped` (13, or 12 when sudden death ends the round) where sudden
death begins. `MusicPlayer` (`music/music_player.hh`) keeps the playlist of at
most 32 tracks and opens a track as WA.exe does: the stream before it closes
first; the last 256 bytes never play; a loop starts again 4 bytes in; a file
that cannot be read, or that DirectSound would refuse, leaves silence. It maps
its 16.16 volume through the voices' millibel table (WA.exe keeps a second copy
of the same values for the music). The classic director hands it the cues at the
step's end and sets its level each frame to the master volume times
`AudioOptions::music_percent`. The mixer plays the stream beside the voices
(`MusicSink`).

### 1.7 Master volume, focus and pause

The master volume is the smaller of the engine's volume and `1 - fade`, and 0
while the window is suspended. The music gets the same, times its percentage.
The instant replay's slow motion retunes playing voices, by the replay's
slow-motion rate against the normal one.

### 1.8 The front end

The front end has its own DirectSound and buffers (the volume from a table
indexed by the effects percentage `* 64 / 100`, no pan, no priority):

- the 28 start-up samples (wh-assets' `frontend_sample_files`);
- the fanfare preview (the country's fanfare, or "Simple");
- the team editor's speech preview: a random one of the first 57 non-empty
  `.wav` files found in the bank's folder, picked with `rand()`.

`frontend/previews.hh` gives the fanfare's path for a country, the speech
preview's names from a listing of the bank's folder (the caller lists; at
most 57; empty files and folders left out; names without their extension),
the line a draw picks, and the front end's level for its effects
percentage. Playing them is the app's: the front end runs outside the match
and its director.

The menu's music is the 25th start-up sample, `fesfx\menu-loop.wav`. Nothing in
3.8.1 plays `Streams\title.wav`, which is only checksummed.

- It plays looped from its start when the main menu shows and again when a match
  is left.
- It is stopped and rewound as a match starts, with no fade.
- Its level is the effects percentage (the registry's Options\VolumeFX), which
  the Options slider changes while it plays.
- It is the one front-end buffer that is not heard in the background, so it
  is silent while the window is not the active one.

`frontend/menu_loop.hh` plays it on a sink.

The front end's buttons sound from the same start-up samples
(`frontend/button_sounds.hh`). A graphic button plays its hover sample,
`softclick.wav` (23), as its state goes from normal to hovered or pressed; its
click sample, `increaseiconnumber.wav` (12), on a left or right button press;
and `cantclickhere.wav` (27) when it is disabled. A message box gives its OK or
Yes `positive.wav` (26) and its No or Cancel `negative-soft.wav` (25), played on
the left button's press. Each is one buffer: played again, it starts over.

### 1.9 What the other libraries give

- wh-assets: every WAV the game plays, read by each of WA.exe's three
  readers; the effect table, the speech table and the front end's samples
  (`sound_tables.hh`); a team's bank loaded with WA.exe's fallbacks and
  sample numbering (`speech_banks.hh`); the country defaults; the music
  tracks.
- wh-ids: `EffectSample` and `SpeechCategory`, and `SpeechLine` and `Sound`
  (`wh/ids/sound.hh`).
- wh-sim: the `MatchObserver` and `MatchEvent`, told once where WA.exe does
  it. The random draws that pick sounds are the match's own.

## 2. The layers

```
wh-sim --MatchEvent (sound cues)--> Director --voice operations--> Mixer --PCM--> backend
           read-only match state ---^     ^
                        Listener ---+     +--- SoundBank (classic: the game's files)
```

- **SoundBank** resolves a `Sound` (an effect, or a team's speech line) to a
  sample and owns the decoded PCM. The classic bank loads the game's files
  exactly as WA.exe numbers them, so missing files and shared speech samples
  behave as in WA.exe. Another bank is another implementation.
- **Director** turns cues into voice operations. The classic director is
  WA.exe's rules from section 1. Its state (the voices, the handles, the
  followed channels, the queue, the slots objects own) lives in the
  director, never in the match. It reads the match only through a narrow
  `MatchView` (the frame counter, the replay flag, followed objects'
  positions, which objects exist), the front end's `Listener` (the camera's
  centre and the view's width) and `AudioOptions` (the volumes, the stereo
  width, mute, the replay's silence frame).
- **Mixer** plays voices: sample, start, loop, rate, level and pan, as
  DirectSound did, in integer arithmetic, so a mix is the same bit for bit
  on every compiler and the tests can hash it. Resampling is linear on a
  32.32 position.
- **Backend** pulls PCM: the app's audio stream, or a test's recorder. The
  library itself never sees a device.

Names follow the game, in its own and the player's words.

## 3. The interface

| Header | What |
|---|---|
| `bank/sound_bank.hh`, `bank/pcm.hh` | `SoundBank`: a sound's sample and its PCM |
| `bank/classic_bank.hh` | `ClassicBank`: the game's files, numbered 1 to 499 as WA.exe numbers them |
| `mixer/voice_sink.hh` | `VoiceSink`: start, stop, rate, level and pan of a voice; whether it still plays |
| `mixer/mixer.hh`, `mixer/levels.hh` | `Mixer`, a `VoiceSink` that renders stereo PCM; millibels to gains |
| `director/director.hh` | `Director`, the front door (below) |
| `director/listener.hh` | `Listener` and `AudioOptions` |
| `director/match_view.hh` | `MatchView`, and `SimView` over a `sim::MatchState` |
| `director/renumbering.hh` | the same objects under new numbers, after a state is read back |
| `classic/classic_director.hh` | `ClassicDirector`, the profile |
| `classic/voice_pool.hh` | `VoicePool`: the eight slots and 64 handles (section 1.1) on a `VoiceSink` |
| `classic/followed_sounds.hh` | `FollowedSounds`: the 64 sounds heard from points (section 1.2) |
| `classic/stereo.hh` | the stereo falloff |
| `classic/ambience.hh` | the ambient loops' levels |
| `music/`, `frontend/` | sections 1.6 and 1.8 |

A director is told, in this order:

- `on_event`, during a step: the cue is kept, not played;
- `end_step`, after the step: the cues play, then the queue;
- `frame`, once per presented frame, before the frame's steps;
- `master_volume`, before each step;
- `presentation`, once per presented frame, for the ambience;
- `reload`, when the instant replay rebuilt the match.

Levels and pans are DirectSound's millibels, which is what WA.exe computes.
The mixer turns them into linear gains once, by DirectSound's documented law
(`10^(mB / 2000)`, a pan attenuating the other side), in integers.

## 4. Where it lives

```
code/engine/audio/
  include/wh/audio/
    bank/        the bank's interface, the PCM, the classic bank
    mixer/       the voice sink, the levels, the mixer
    classic/     the voice pool, the stereo falloff, the followed sounds,
                 the ambience, the classic director
    director/    the director, the listener, the match view
    music/       the match's music
    frontend/    the previews, the menu's music, the buttons' sounds
  src/           the same areas
tests/audio/     the same areas
fuzz/audio/      director_fuzz (cue streams), mixer_fuzz, music_fuzz,
                 sample_fuzz (WAV bytes), voice_pool_fuzz
```

wh-audio links wh-sim (for the event types and the read-only state),
wh-assets and wh-ids. Nothing in wh-sim includes wh-audio
([../architecture.md](../architecture.md)).

## 5. From event to sound

### 5.1 The cues wh-sim tells

One header, `wh/sim/events/sound.hh`, part of `MatchEvent`:

| Event | Where WA.exe | Carries |
|---|---|---|
| `SoundQueued` | queues a sound (section 1.3) | the sound, priority, pitch, volume, where it is heard from (the screen, a point, or an object and its point now) |
| `SoundStarted` | plays one at once (section 1.4) | the slot (or none), the sound, loop, full volume, priority, volume, where from, `retry_while_silent` |
| `SoundHeld` | ticks a held loop | the slot, the sound, priority, volume (0: let it go), where from |
| `SoundLevelSet` | re-levels a sound | the slot, the volume |
| `SoundStopped` | stops one | the slot |
| `SoundSlotReleased` | lets one go if finished (section 1.4.1) | the slot |

A **slot** is the object that keeps the handle in WA.exe and which of its
handles, numbered per kind. wh-sim never uses an object id twice, so a slot
never outlives its object. The simulation never sees a handle.

The rules for the simulation's side:

- A cue is told where WA.exe makes the call, after any random draw WA.exe
  makes for it. The draw's result is in the cue (which line, which explosion
  sound). wh-audio never draws.
- A cue is told whether or not sound is on. The silence gates are
  wh-audio's, because they depend on the machine (a replay seeking, a muted
  session) and on the queue's own rules.
- The cue carries the arguments WA.exe passes, not the decisions its sound
  system makes: the priority and volume as WA.exe computes them, the point
  WA.exe stores. wh-audio reads a followed object's position from the match
  after the step, as WA.exe reads it once per engine frame.
- Where the game's object reads its own handle to choose a sound call
  (section 1.4.1), the simulation tells what the object wants and the director
  decides: `SoundHeld` every frame the object ticks its loop, `SoundStarted` for
  a restart, `SoundSlotReleased` where it checks for a finished sound.
- An object's destruction that stops its own sound tells `SoundStopped`. The
  followed sounds of a destroyed object need no event: wh-audio sees the object
  is gone and keeps the last position, as WA.exe does.

### 5.2 How the classic director answers

- During the step the director only collects the step's cues, in order. An
  observer must not read the match while it steps.
- `end_step`, with the match readable again, plays them in the order told, then
  the queue. Cues played at once see the frame the step ran as (the counter less
  one). The queue sees the counter after it, because WA.exe plays the queue
  after the step's increment. Both see the replay flag as the step left it,
  which is the flag the queue saw in WA.exe. For the cues played at once in the
  step in which Space cuts a replay short, this is one step early.
- A started sound is gated (section 1.4), resolved through the bank, and played
  through the voice pool or the followed sounds. What WA.exe would keep as the
  handle is kept under the slot: a voice handle, a followed serial, a dead -1
  (silenced), or the silenced loop kept for later. `SoundHeld`, `SoundLevelSet`,
  `SoundStopped` and `SoundSlotReleased` act on it as WA.exe's held loops,
  re-levels, stops and checks do.
- `frame` does what WA.exe's frame does before it steps the engine: it applies
  the master volume (section 1.7) and the rate scale, lets go of finished
  untracked voices and updates the followed sounds from the listener and the
  objects' positions. It applies the options' master volume too, as the Escape
  menu's slider sets it before the frame's upkeep.
- `master_volume` does what WA.exe does before each step: the master volume the
  step sets (the round's end fades it step by step), the voices re-levelled
  then, and the music's level.
- `presentation` does what the manager's message PRESENTATION does for sound (sent before
  the frame's steps, so it reads the state the last step left). It eases the
  water's gurgle toward a quarter for each drowning worm, the crowd toward 0.45
  during an instant replay or when the manager calls for it, and the morse while
  the board holds a long line. It holds their loops in four handles of its own,
  as the manager does. Their levels live outside the match's state, so the
  director keeps them (`classic::Ambience`). The earthquake's and the flash's
  rumbles follow hashed strengths during the step, so wh-sim tells them as
  `SoundHeld`.
- A sound heard from the cursor (`Heard::CURSOR`: a worm waiting to be placed
  says its opening line from the cursor) carries the cursor's point as the cue
  is told, as WA.exe reads the cursor then.
- The handle numbers, the ring's serials and the slot choice are WA.exe's,
  so stealing and "nothing plays" happen on the same frames as in WA.exe.

### 5.3 The instant replay

The instant replay reloads a snapshot and plays the turn again. WA.exe destroys
its objects and builds them again, so going they stop their own sounds and
detach the followed ones; the other handles' voices play on until they finish.
The manager goes first: it stops its loops one by one (the morse, the water, the
crowd's two). The new manager starts them again at its next message PRESENTATION: the water
and the morse at the levels the match kept, the crowd from nothing, since its
level and target were the old manager's. The app tells the director
(`reload()`), which does the same, so no slot or followed sound outlives the
objects it belonged to.

### 5.4 Another profile, later

The interfaces allow a second profile without changing the simulation: more
voices, priority by distance, a smoother falloff, panning by position on
screen. None is built.

## 6. The backend

The library's mixer gives PCM, and the app pulls it into an SDL3 audio
stream. This reproduces WA.exe exactly and runs wherever SDL does, and all
of it can be built with the sanitizers, measured for coverage and fuzzed.
Another backend, or an effects stage on the mixer's bus, fits behind
`VoiceSink` with no change to wh-sim, the director or the banks.

## 7. In the app

`wh-app-sound` (`code/app/sound`) holds the app's side. `wh::sound::MatchSound`
keeps a match's bank, director, music player and mixer. The app's thread
tells it of the match's steps and frames, and the audio stream's thread
pulls the frames. `MenuSound` plays the menu's music and the buttons'
sounds.

The teams' banks come from where the match's setup leaves them: a built-in bank
is read from `Data\user\speech`, any other from `user\speech`, and a missing
folder falls back to the default bank (`wh::match_setup`'s `team_speech.hh` and
`replay_speech.hh`).

A recording played fast, to its end after Space or to the frame M marked,
still tells `MatchSound` of every step. Each frame's options carry the
silence gate (`MatchSound::set_silence`), so the fast steps are silent and a
shot's loop started among them waits, then starts once the mark is past.

The match view's effects queue sounds of their own: an ember falling into the
water asks for its sizzle, queued at its point. They enter WA.exe's end-of-step
queue during message PRESENTATION, among the step's other sounds, so the view hands each on
as a `sim::SoundQueued` cue, heard from its point, and it takes its place in the
same queue of 16.

## 8. How it is checked

- **Unit tests** for every module, at full coverage like every library. The
  mixer's tests hash the PCM it renders: the integer mix gives the same hash
  on every compiler and under the sanitizers.
- **Against WA.exe's own arithmetic.** The stereo falloff was compared with
  WA.exe's on a grid and on random positions, widths and stereo settings, among
  them 0, negative widths and the 64-bit clamp. The voice rules were driven by
  random sequences of operations against a stand-in device whose buffers report
  "playing" from a script, with every DirectSound call (frequency, millibels,
  pan, play flags) and every return compared.
- **What WA.exe plays, frame by frame.** WA.exe was given a device that plays
  nothing and whose buffers advance on the match's own clock, so that "has it
  finished" has the same answer every run. Per engine frame it records every
  buffer operation. Beside it, wh-sim steps the same match and the classic
  director, fed by its cues, must make the same operations on the same sample
  with the same frequency, level, pan and loop, in the same order. One known
  gap: WA.exe retunes playing voices for the instant replay's slow motion inside
  the step, the director at its frame's upkeep, so a replay's first slowed frame
  may differ by one frame.
- **Replays.** `wh-sim-replay --sound-check` plays each replay twice,
  without sound and with the classic director and the mixer behind a
  counting sink. It reports the most voices live at once, the queued sounds
  dropped past a step's 16, voices finished but never let go, the effects
  the game's files lack and the lines the teams' banks lack. A missing line
  is not a failure, because WA.exe is silent there too. A missing effect, a
  leak, more than 8 voices or a match that plays differently with the
  director attached are.
- **Listening.** `wh-sim-replay --audio OUT.wav FILE.WAgame` writes what the
  classic director and the mixer make of a replay's cues. It is for
  listening, not a check.
- **Fuzzing.** A libFuzzer target on every input path: cue streams into the
  director, voice operations into the mixer and the voice pool, WAV bytes
  into the bank, and the music's file list ([../testing.md](../testing.md)).

The two checks against the running game were made while the code was
written. They need the original game running, so they are not among the repository's
tests and cannot be run again from it; the others are.

One thing no check removes: WA.exe asks DirectSound whether a sound has
finished, and that depends on real time. On a slower or faster machine
WA.exe itself does not play the same voices. In WORMHEAD the mixer's own
clock answers, which is what the player hears.
