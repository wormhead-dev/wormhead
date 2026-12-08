# Where wh-sim tells its sound cues

Each place where WA.exe plays, re-levels or stops a match sound, and where
wh-sim tells the cue for it (`code/engine/sim/include/wh/sim/events/sound.hh`).
A draw from the match's generator that picks a sound stays where it was; the cue
carries its result. The cues themselves, and how they become sound, are in
[audio.md](audio.md), section 5.

The second column names the function in wh-sim and, the first time, its file
under `code/engine/sim/src/`.

## 1. Worms

| what | wh-sim |
|---|---|
| footsteps 47/48 in the voice slot, priority 3 | `walk`, worm_frame.cc |
| into and out of state SWIMMING: 24 and 25 | `set_state`, worm_state.cc |
| a hard landing's twang, 8 + (draw & 0xFF) % 6 | `set_state` (LANDING_HARD) |
| a jump: JUMP1 forward, WORM_SPRING on a backflip, JUMP2 else | `set_state` (JUMPING) |
| a landing, 35 at \|speed y\| / 8 | `set_state` (LANDING) |
| a frozen worm's knock (106, own slot), except while an earthquake shakes the map | `landing_policy` |
| a bump of the head, OW1 + (draw & 0xFF) % 3 | `landing_policy` |
| the jet pack's thud, 35 at (\|vx\| + \|vy\|) / 10 | `landing_policy` (JET_PACK) |
| an impact cry, OOFF1 + (draw & 0xFF) % 6, then 12 frames' rest | `landing_policy` |
| a knocked worm's cry, OW1 + (draw & 0xFF) % 3 | `worm_respond_to_hit` |
| the scheme's bounce thud (111, own slot), `boing` | `worm_confirm_hit` |
| its arc into something, a wall on the rope: 35 at (\|vx\| + \|vy\|) / 16 before the rebound, voice slot, priority 3 (from logic 488, 0 unless it has the turn, counted from 489) | `worm_arc_hit`, worm_physics.cc |
| an explosion's cry, at most every 25 frames | `struck`, worm_death.cc |
| the jet pack switched off (27) | `jump_key`, worm.cc |
| the jet pack's two held loops (37, 36) | `worm_frame` |
| the action and voice slots let go | `worm_frame` |
| the own slot let go | `frame`, worm.cc |
| the pop after a hard landing (54) | `tick_state` (LANDING_HARD) |
| "Nooo" past the map's side, once | `worm_frame` |
| last words, queued: BYE_BYE or OH_DEAR by draw bit 16 | `worm_frame` (FALLEN) |
| a sick worm's cough, COUGH1 + (draw & 0xFF) % 6 | `worm_frame` from `pick_idle_animation` |
| every slot stopped when the worm goes | `destroy_worm` |

## 2. Every entity

| what | wh-sim |
|---|---|
| the own sound stopped as any entity goes, after its kind's own clean-up, a mine pushed out of the mines' registry by a new one too | `destroy_entity` with a delivery, entities.cc; `construct_mine` with a delivery |
| into or out of the water: SPLASH at (\|vx\| + \|vy\|) / 5 + 0.5 | `floating_changed`, entities.cc |
| the same for a projectile, unless its next change of floating moves no camera (a flying walking shot under the water) | `floating_changed` |
| skimming: SPLISH | `skimmed` |

## 3. The manager and the teams

Every line here is queued for the step's end on the screen at priority 8, in the
speaking team's voice, unless the row says otherwise. "The nearest other team"
is the one nearest to the turn's last explosion or worm, falling back to the
team itself (`nearest_other_team_or`, manager_sound.cc).

| what | wh-sim |
|---|---|
| the turn's time running out: TIMER_TICK at pitch 1 | `run_turn_clocks`, manager_update.cc |
| under five seconds, once: the turn's team says HURRY | `update_timer_box` |
| each new second after: TIMER_TICK at 1 - seconds / 20 | `update_timer_box` |
| time up without a retreat: BORING, the nearest other team | `time_up` |
| message END_TURN without a shot: COWARD, the nearest other team | `receive` (END_TURN), manager.cc |
| message SURRENDER, a team giving up: COWARD, the nearest team to it | `receive` (SURRENDER) |
| the turn's end, one line: a self-hurt team's STUPID / OI_NUTTER (nearest) or BUMMER by (draw >> 16) % 3; FIRST_BLOOD; TRAITOR; PERFECT, AMAZING, EXCELLENT, BRILLIANT by status band; REVENGE; FATALITY; the most hurt team's ILL_GET_YOU / JUST_YOU_WAIT / YOULL_REGRET_THAT by (draw >> 16) % 3; a miss: MISSED (nearest) or OOPS by draw bit 16 | `react_to_turn`, turn_end.cc |
| a standing team at the round's end: FLAWLESS when its worms took no damage, else VICTORY | `announce_standing_team` |
| a drawn round: the turn's speaker says BORING | `update_turn` |
| sudden death: SUDDEN_DEATH, before its line | `before_next_turn` |
| sudden death that ends the round, its nuclear test: step sound 7 (INDIAN_ANTHEM by the file table) on the screen, priority 8, after the flash | `before_next_turn` |
| the match's first turn: START_ROUND, after its line | `before_next_turn` |
| a team that starts to drop: TEAM_DROP, at the panel's next frame | `tick_standings_frame`, manager_frame.cc |
| a team that bounces (not a list's top one, not a built list): TEAM_BOUNCE at 4 times its speed | `tick_standings_frame` (`tick_standings`' result) |
| the earthquake's rumble: NUKE_PART1/2 held at its strength, priority 10, manager slots 1 and 2 | `tick_quake` |
| the flash's rumble: the same at the flash's strength, slots 3 and 4 | `tick_flash` |
| another worm takes the turn: WORM_SELECT | `switch_worm`, team.cc |
| the turn's opening line: YES_SIR, priority 3, kept by nobody, heard from the worm, or from the cursor (`Heard::CURSOR`) while it waits above -10000 to be placed | `turn_starts` (`say_yes_sir`) |
| a freed weapon (logic version 35 on): COLLECT and the team's DROP line, queued at the worm, instead of the opening line | `count_down_delays` |
| the same before version 35: the COLLECT line at once on the screen | `count_down_delays` |
| the ready countdown's last three seconds and its end: PAUSE_TICK at 1.2 - seconds / 24, not while a recording plays | `tick_ready_countdown` |

The ready ticks are heard in WA.exe only by the team's own machine in a network
game; wh-sim tells them for every team.

The ambient loops of the camera's command 5 (the water's gurgle, the crowd, the
morse) keep their levels outside the match's state, so the director eases them
itself as the manager takes message PRESENTATION, before the frame's steps
(`classic::Ambience`, `Director::presentation`); see [audio.md](audio.md),
section 5.2.

## 4. The music

| what | wh-sim |
|---|---|
| a turn starts: the playlist moves on if its track ended | `start_turn`, turn_start.cc (`MusicTurnStarted`) |
| sudden death: track 13 looped, 12 when it ends the round | `before_next_turn`, manager_update.cc (`MusicTrackLooped`) |

## 5. Objects

| what | wh-sim |
|---|---|
| a mine set off: MINE_ARM, queued at it, priority 5 | `frame`, mine.cc |
| its fuse's new quarter second: MINE_TICK | `burn_fuse` |
| a dud: MINE_DUD at pitch 2 | `burn_fuse` |
| a mine that starts to float, falling faster than a pixel a frame: SPLASH | `frame` |
| a gravestone's knock (CROSS_IMPACT, own slot) at (\|vx\| + \|vy\|) / 5, except while an earthquake shakes the map | `confirm_hit`, entities.cc |
| an explosion of kind 1: EXPLOSION1 + (draw & 0xFF) % 3 at its point, priority 7; kinds 3 to 5: RICOCHET one draw in sixteen, priority 6 | `explosion`, landscape_entity.cc |
| a pickup, in the collector's own slot (a worm, or a walking shot for its worm): DONOR_CARD_COLLECT for a team's weapons crate, else the COLLECT line | `collect_crate`, worm_pickup.cc |
| a crate's and an oil drum's knock (CRATE_IMPACT, OIL_DRUM_IMPACT, own slot) as the gravestone's | `confirm_hit`, entities.cc |
| a crate's arrival, queued at it: DONOR_CARD_APPEARS for a team's weapons crate (priority 8), TELEPORT dropped, AIR_STRIKE on its parachute (priority 2) | `spawn_crate`, crate.cc |
| a crate that goes off: PETROL as its four fires fly, priority 2 | `blow_up`, crate.cc |
| its weapon, after the whoosh, queued at the crate at priority 2: the sheep it lets loose bleats (SHEEP_BAA); a Homing Pigeon coos (PIGEON_COO), a Holy Grenade sings (HOLY_GRENADE), a Salvation Army (SALVATION_ARMY), a Mad Cow (COW_MOO), an Old Woman (OLD_WOMAN) and a Donkey (HOLY_DONKEY) cry, by the weapon's number. A sheep the weight in flight keeps in has no sound | `let_loose`, crate.cc |
| an oil drum that explodes: PETROL as its fires fly, priority 5 | `frame`, oil_drum.cc |

From logic version 35 a team whose speech is Russian queues the crate's chime
(COLLECT) and its COLLECT line at the worm, priority 8, instead. "Russian" is
the bank's name after its folder was looked for, so a team whose Russian folder
is missing has the default bank and takes the other branch. wh-sim reads it from
`MatchSetup::russian_speech`, which `wh::match_setup::set_up_match` fills from
the game's folders (`wh::match_setup::russian_speech`).

## 6. Projectiles

A weapon's table names a projectile's sounds by sample id; bit 16 asks for a
loop, and WA.exe's own built-in tables set it only on the sounds kept in a slot
(`table_sound`, projectile_sound.cc). The projectile keeps its loop in flight in
slot 1 and a burrowing shot's digging loop in slot 2, both started with
`retry_while_silent`.

| what | wh-sim |
|---|---|
| the first shot's launch sound at the launch point, priority 5 | `construct`, projectile.cc |
| its loop in flight in slot 1, priority 4 | `construct` |
| the fuse running out stops slot 1 | `frame` |
| a ticking fuse's last 800 ms: the worm nearest within twice the first shot's explosion (standing or moving) has its team call out RUN_AWAY, TAKE_COVER, WHAT_THE or (from logic version 35; from 44 for sprites 50 and 56) GRENADE by a match draw, at the shot, priority 3 | `call_out_fuse` |
| the delay after the fuse queues its sound once, priority 4 | `frame` |
| a fall into the water faster than a pixel a frame: SPLASH, priority 5 | `frame` |
| each frame slot 1 is let go once finished | `frame` |
| drowned, slot 1 stops | `frame` |
| gone: slots 1 and 2 stop | `destroy_projectile` |
| sprite 74's explosion: VASE_SMASH at the shot, priority 5 | `explode_shot` |
| fire fragments: PETROL at the explosion's point, priority 5 | `explode_shot` |
| a bouncing shot's bounce sound in its own slot at (\|vx\| + \|vy\|) / 5 | `projectile_confirm_hit` |
| a walking shot's jump sound (one at a drop, another when stuck) in its own slot, at most every 25 frames | `jump_sound`, walking_shot.cc |
| take-off: its take-off sound queued, priority 5, and its loop in the air in slot 1 | `take_off` |
| landing: slot 1 stops if it has a loop in the air | `land` |
| flying under the water: UNDER_WATER_LOOP in slot 1; back above it, the loop in the air | `fly` |
| a burrowing shot digging: its digging loop in slot 2, priority 4, unless the slot holds one; out of the ground the loop stops (`SoundStopped::keep_waiting`: a silenced loop under sample 127 stays kept, as WA.exe passes over its -id) | `hold_digging_sound`, `frame` |
| a homing shot locking on: WEAPON_HOMING at the shot, priority 8, once until the team's next weapon choice | `receive`, team.cc |

## 7. The worm's weapons

The worm keeps its weapons' sounds in its ACTION slot (`restart_action`,
priority 3) and its lines in its VOICE slot; a gun's or the Blow Torch's loop
starts only while the ACTION slot is empty (`SoundStarted::unless_held`). The
warning beep is WARNING_BEEP at priority 8, kept by nobody.

| what | wh-sim |
|---|---|
| a shot refused: the Teleport where the worm does not fit, a weapon that needs a target without one (rules 259): the beep at the target | `fire_from_aim`, worm_weapons.cc |
| a charged weapon: the worm says FIRE or WATCH_THIS (a match draw's bit 16), VOICE slot | `fire_from_aim` |
| an aimed weapon: THROW_POWERUP for the thrown ones, ROCKET_POWERUP for the launchers, ACTION slot | `fire_from_aim` |
| a full charge falling back: THROW_POWERDOWN or ROCKET_POWERDOWN | `tick_charge` |
| a targeted shot's start: INCOMING (priority 5) or ORDERS by a match draw | `enter_firing` |
| the Fire Punch's, Dragon Ball's, Kamikaze's and Suicide Bomber's lines at their start | `enter_firing` |
| the Teleport's COMMUNICATOR, from its target when the worm is above y = -10000 | `enter_firing` |
| the Jet Pack's JET_PACK_START, VOICE slot | `enter_firing` |
| the shot: THROW_RELEASE, ROCKET_RELEASE, LONGBOW_RELEASE (each stopping the ACTION slot), SHOTGUN_FIRE, HANDGUN_FIRE queued at the worm; UZI_FIRE, MINIGUN_FIRE, BLOW_TORCH looped unless held; a placed weapon's LAUGH at the first of a burst; BASEBALL_BAT_RELEASE; the Dragon Ball's and the Kamikaze's own sounds; TELEPORT unless a placement is owed | `shot_sound` (from `fire_from`) |
| the same lines and the communicator for a weapon used in place in flight | `use_in_place_in_flight` |
| the fire key in the air or hanging: the beep at the worm when the weapon does nothing (or nothing is in hand, rules 462), at the target when one is needed or the Teleport finds no place | `fire_in_air`, `fire_while_hanging`, worm_rope.cc |

## 8. Melee, the rope, the Bungee and the Teleport

| what | wh-sim |
|---|---|
| a strike's sound at the striker, priority 3, for each entity struck: FIRE_PUNCH_IMPACT, SIZZLE (the Blow Torch), VIKING_AXE_IMPACT; none for the guns' pellets | `strike`, melee.cc (`Strike::hit_sound`) |
| the Axe's swing: VIKING_AXE_RELEASE, ACTION slot | `tick_axe`, worm_axe.cc |
| the rope's shot: NINJA_ROPE_FIRE at the worm, priority 3 | `throw_rope`, worm_rope.cc |
| the rope's catch: NINJA_ROPE_IMPACT where it caught, priority 3 | `fly_rope` |
| a drop on the Bungee: the team's BUNGEE line at the worm, priority 3 | `bungee_off_ledge`, worm_bungee.cc |
| a worm placed by the Teleport: WORM_POP, VOICE slot | `teleport`, worm_teleport.cc |
| the shotgun's reload, due since its wind-up (`reload_sound_due`): SHOTGUN_RELOAD at the worm, priority 3 | `tick_firing`, worm_weapons.cc |
| a Teleport whose target is gone (rules 175): the beep at the target | `tick_firing` |
| the Baseball Bat's strike: BASEBALL_BAT_IMPACT; the Prod's none | `swing_bat`, baseball_bat.cc |
| a girder's landing at the target, priority 3: GIRDER_IMPACT, or CRATE_POP for a handle of 0 from logic version 33 | `lay_girder`, launch.cc |
| a girder that does not fit: the beep at the target, at the fire key, before it lands (rules 175) and while hanging | `fire_from_aim`, `tick_firing`, `fire_while_hanging` |

## 9. The strike, the Dragon Ball and fire

A sound "queued" goes into the end-of-step queue, which places it once the step
is over.

| what | wh-sim |
|---|---|
| a strike called in: its weapon's sound (`AirStrikeWeapon::sound`), priority 8, AIR_STRIKE heard from the strike as it flies, any other on the screen | `construct`, air_strike.cc |
| a Dragon Ball's hit: the weapon's parameter (`DragonBallBlock::hit_sound`) where the ball is, priority 5 | `reach`, dragon_ball.cc |
| a fire going out in the water: SIZZLE where it was, priority 1 | `frame`, fire.cc |

wh-audio's `SimView` places an object without an entity block (the strike, the ball, a fire)
by its own block's x and y, so a sound following one is heard where it is.

A falling spark that reaches the water sizzles at pitch 2 (SIZZLE, priority 1).
The spark is a presentation effect, the match view's (`wh-renderer-match-view`),
and its sound still takes a place in the queue of 16. The view's
`MatchView::take_sounds` hands it to the app as a `SoundQueued` cue, which the
app passes to the director, heard from its point, before the next step's own
sounds. The Earthquake's launch plays no sound beyond the manager's rumble.
Armageddon's rain has its own section below.

## 10. The drill, the Flame Thrower, the Kamikaze and the Nuclear Bomb

| what | wh-sim |
|---|---|
| the drill's loop: DRILL, ACTION slot, at volume 0, unless the slot holds a sound | `tick_drill`, worm_drill.cc |
| its level each frame: 1 while the worm's shape 8 pixels below the bite (below the worm when it did not bite) meets something, 0 otherwise (`SoundLevelSet`) | `tick_drill` |
| the drill's strike: DRILL_IMPACT; the Kamikaze's: FIRE_PUNCH_IMPACT | `tick_drill`, `tick_kamikaze` (`Strike::hit_sound`) |
| the Flame Thrower: FLAME_THROWER_ATTACK in the VOICE slot (priority 3) and FLAME_THROWER_LOOP looped in ACTION, both only while the ACTION slot is empty (`SoundStarted::unless_held_in`) | `launch_shot` (STREAM), launch.cc |
| the Nuclear Bomb: INDIAN_ANTHEM (the nuclear test, priority 8) after the flash, NUKE_FLASH (priority 5) after the poison, on the screen | `detonate_nuclear_bomb`, launch.cc |

WA.exe tests the drill's ground only while the ACTION slot holds a handle, which
with a sound device it always does there, since the restart just before leaves a
handle or -1. wh-sim makes the test every frame; it works the collision cache
out again as WA.exe's does. The Armageddon plays nothing itself; its rain has
its own section below.

## 11. Armageddon's rain

| what | wh-sim |
|---|---|
| each shot of the rain whose fourth match draw is not negative: ARMAGEDDON at priority 8, heard from where the shot starts (its x, and y = minus the rain's height, in pixels), before the shot is built | `rain`, manager_frame.cc |

The shot's puff is wh-sim's `RainPuffed`, which the match view's thrown effects
draw. The Armageddon and the scheme's weapon rains both use it.

## 12. The idle chatter

| what | where |
|---|---|
| a worm idle with its turn for 500 frames, whose aim or tag has faded out, says its team's HELLO while the match's frame / 31 is even, COME_ON_THEN while it is odd, priority 8, following it; nothing while its turn is ending or its charge is held | `present_worm`, worm_presentation.cc |

wh-sim tells the line as the step delivers message PRESENTATION. The match view eases the
worm on the same message (`ease_worm`) and does not queue the line, or it would
start twice. WA.exe also zeroes the worm's idle count there; the match view
keeps its own start of the count (`idle_from`) instead.

## 13. Through the sound helpers' other callers

Sounds that reach the queue or a slot in other ways.

| what | wh-sim |
|---|---|
| a Longbow arrow strikes: LONGBOW_IMPACT, priority 5, after its chips | `strike`, arrow.cc |
| an arrow's first frame afloat coming down faster than a pixel a frame: SPLASH, priority 5 | `frame`, arrow.cc |
| an arrow into or out of the water: SPLASH at priority 0, a twentieth of an entity's splash volume | `arrow_splash`, from `floating_changed` |
| a mine hits something: MINE_IMPACT in its own slot at (\|vx\| + \|vy\|) / 5, except while an earthquake shakes the map, or when that is 0 | `mine_confirm_hit` |
| a swimming worm struck by a close-combat weapon: FROZEN_WORM_IMPACT in its own slot at full volume, before the push | `struck`, worm_death.cc |
| a home run: BASEBALL_BAT_JINGLE on the screen, priority 3, in the match's home-run slot, before the line | the batted check, worm_frame.cc |
| every worm's frame lets the match's home-run slot go once it has played | `SoundSlotReleased`, worm_frame.cc |
| the Scales of Justice: SCALES_OF_JUSTICE on the screen, priority 5, once the message has passed on | `receive_base`, manager.cc |
| a dropped crate other than health, announced or not: SHOTGUN_RELOAD on the screen, priority 8, after the line | `drop_crate`, crate_drop.cc |
| a target not placed while the worm does not keep the cursor, from logic version 469: WARNING_BEEP at the cursor, priority 8, nobody's | `target_chosen`, team.cc |

## 14. Not yet told

- **Missions only, out of scope**: INDIAN_ANTHEM with the scheme's event queue,
  CRATE_POP for a crate placed on the ground (only the missions place one) and
  for a timed crate going off (a mission crate, message CRATE_BONUS).
- **Interface sounds** (the pause menu, the console, the input state) and the
  warning beep and cursor sounds of the commands' makers: wh-controls' and the
  app's. The chat line's KEY_CLICK and KEY_ERASE (full volume) and its refusal's
  WARNING_BEEP are wh-controls' `ChatSound` and `ChatRefused`, which the app
  plays.
