// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's stream state: the entity base, the worm's own block, its
// animation, and the twelve bytes it writes to the unhashed record.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/messages/weapon_setting.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>
#include <wh/sim/state/worm_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace wh::sim {

// How a worm lies down once it comes to rest, from messages COLLAPSE and COLLAPSE_DEAD: it falls
// (state FALLEN), or it lands dead (state LANDED_DEAD).
enum class LandingKind : std::uint32_t {
    NONE = 0,
    FALLEN = 1,
    DEAD = 2,
};

// A worm's stream block (from logic version 392; shorter blocks before it).
// Names follow what the code does with each field; the unknown_<n> ones
// travel through the stream unread.
struct WormBlock {
    std::uint32_t team;                  // 1-based
    std::uint32_t slot;                  // 1-based within the team
    std::uint32_t has_turn;              // set by message TURN_STARTS (its turn starts), cleared by TURN_ENDS
    std::uint32_t turn_ending;  // set by message WORM_DONE (the turn's time is up), cleared by WORM_FREE and TURN_ENDS
    std::int32_t speech_bank;  // its team's voice; also the colour of its damage figures
    std::array<std::uint8_t, 0x1A> roster_copy;  // bytes of the scheme's roster record
    std::uint8_t cannot_walk;  // a roster byte; while set the worm does not walk
    std::array<std::uint8_t, 0xD> roster_tail;
    std::int32_t no_player;
    std::uint32_t drowning_counted;  // its drowning has been counted in the match data
    std::uint32_t lost_control;  // set entering states FALLEN, OFF_SIDE and DROWNING, and by message CELEBRATE
    std::uint32_t
        poisoned_by;  // the poison bits that have hit it (message POISONED); TURN_STARTED and WORM_TURN_OVER clear them
    std::uint32_t poison;  // health it loses at each turn's end (message POISON); a poisoned worm idles sick
    std::uint32_t celebrating;  // set by message CELEBRATE at the round's end
    std::uint32_t knocked_into_flight;  // set when a flying worm lands from state KNOCKED
    std::uint32_t pickup_scan_pending;  // the crate pickup scan runs again while set
    std::int32_t handle_slot;  // its slot in the entity-handle registry
    std::uint32_t fall_damage;  // the scheme's fall damage factor, refreshed in some states
    std::uint32_t struck_this_frame;  // cleared every frame
    std::int32_t idle_ticks;  // frames idle with its turn; at 25 a stuck state is undone
    std::uint32_t turn_start_ms;  // the turn clock when its turn began
    std::uint32_t turn_end_ms;  // the turn clock when its turn ended
    std::uint32_t weapon;  // the selected weapon's kind, 0 for none
    std::int32_t weapon_ammo;  // its team's count of it when selected
    math::Fixed shown_health;  // eases toward health_target
    std::int32_t health_target;  // health << 16
    std::int32_t health_popup_progress;  // +0x395 a frame while the damage figure shows
    std::int32_t health_popup_active;
    std::int32_t damage_taken;  // the damage figure to show
    std::int32_t
        teleport_progress;  // +0x28F a frame in state TELEPORTING; the worm arrives at 0.5, the state ends at 1.0
    std::uint32_t probe_layers;
    std::uint32_t unknown_1;
    std::int32_t ground_slope;  // the slope under it after its last move
    std::uint32_t probe_ground;  // the slope is measured once it stops
    std::int32_t voice_cooldown;  // frames until the next impact voice
    std::int32_t facing_frame;  // the frame its facing last changed on a bounce
    std::int32_t facing;  // -1 left, 1 right
    SlopeStance slope_direction;  // from the slope it faces
    std::int32_t smoothed_facing;  // eases toward facing << 16
    std::uint32_t aim_up_cooldown;
    std::uint32_t aim_down_cooldown;
    std::uint32_t turn_counted;
    std::uint32_t charge_suspended;  // set by message RETREAT_STARTS, cleared by RETREAT_ENDS
    PositionLock position_lock_state;
    std::int32_t position_lock_progress;  // +1310 a frame while locking
    std::int32_t position_lock_x;
    std::int32_t position_lock_y;
    std::uint32_t up_held;  // message AIM_UP this frame
    std::uint32_t down_held;  // message AIM_DOWN
    std::uint32_t left_held;  // message WALK_LEFT
    std::uint32_t right_held;  // message WALK_RIGHT
    std::int32_t bungee_rest_length;  // the length the Bungee's line pulls toward
    std::int32_t bungee_stretch;  // how fast its length changes, 16.16 a frame
    std::int32_t walk_cycle;  // the integer part of walk_phase at the last footstep
    std::uint32_t walk_phase;  // the walk animation's phase
    std::int32_t walk_start_x;
    std::int32_t walk_speed;  // 1.0, up to 2.0 while a team flag hurries it
    std::int32_t walk_steps;  // whole steps are taken from it
    std::int32_t last_words_said;  // a fallen worm has drawn its last words
    std::int32_t recent_hits;  // explosion hits since its idle animation last showed one
    std::int32_t placement_owed;  // a placement weapon to give back (message ROUND_END_BEGINS)
    std::int32_t walk_dust;  // a puff each time it passes 1.0
    std::int32_t walk_dust_rate;
    std::int32_t run_dust;
    std::int32_t run_dust_rate;
    std::int32_t splash_spray;  // a splash each time it passes 1.0, while drowning
    std::int32_t jet_pack_fuel;
    std::int32_t jet_pack_lean;  // eases toward its target by at least 1.0 a frame
    std::int32_t jet_pack_lean_target;  // 3.5 toward where the worm faces
    std::int32_t thrust_x;  // the jet pack's flame sizes
    std::int32_t thrust_y;
    std::int32_t unknown_2;
    std::int32_t unknown_3;
    std::int32_t hard_landing;  // set when it lands too fast
    std::int32_t max_impact_x;  // the hardest hits since it was knocked flying
    std::int32_t max_impact_y;
    math::Fixed weapon_power;  // a charged shot's power, up to 1.0
    std::int32_t aim_angle;
    std::int32_t rope_used;  // a rope held this turn; the first one counted as the shot
    std::int32_t ropes_left;  // ropes the worm may still throw; negative for no limit
    std::int32_t rope_flying;  // a rope flies out
    std::int32_t rope_reach;  // how far it has flown, in pixels
    std::int32_t rope_max_reach;  // how far it flies before it falls, in pixels
    std::int32_t rope_angle;  // where it flies
    std::uint32_t aim_shown;
    std::int32_t aim_ease_ramp;
    std::int32_t shown_aim_angle;  // eases toward aim_angle
    std::uint32_t saved_collides_with;  // its collision layers outside states KAMIKAZE and SUICIDE_BOMBER
    std::int32_t flight_ms;  // the Kamikaze's flight left, from the weapon's options in ms
    std::int32_t tool_ms;  // the Blow Torch's or the Pneumatic Drill's time left
    LandingKind landing_kind;  // set by messages COLLAPSE and COLLAPSE_DEAD
    std::int32_t shots;  // shots of the weapon this turn
    std::int32_t shot_limit;
    std::uint32_t active;
    std::int32_t burst_shots;  // shots of the burst so far
    std::int32_t burst_length;  // shots in the burst
    std::int32_t burst_delay_ms;  // until the burst's next shot
    std::int32_t jump_direction;  // positive forward, negative backward, 0 the backspace jump
    std::int32_t backflip;  // the backspace jump was pressed twice
    std::int32_t fire_delay;  // frames until the shot leaves, then until the worm recovers
    std::int32_t off_map;  // set while it is past the map's sides
    std::uint32_t last_ow_frame;
    std::int32_t burst_strikes;
    std::int32_t idle_animation_cooldown;  // frames until the next idle animation
    std::int32_t reload_sound_due;  // the shotgun's reload sounds at the next firing frame
    std::int32_t fuse_setting;  // the fuse in seconds, less one (message SET_FUSE)
    Bounce bounce_setting;  // message SET_BOUNCE
    std::int32_t count_setting;  // how many, for the weapons that ask (message SET_COUNT)
    // A repeated placed weapon's burst, which the worm fires by
    // itself every 500 ms: the next shot's number, the shots in all (0 for
    // none going on), the time to the next, the weapon.
    std::int32_t repeat_number;
    std::uint32_t repeat_count;
    std::int32_t repeat_delay_ms;
    ids::Weapon repeat_weapon;
    std::int32_t thrusting;  // a movement key pushed it this frame
    std::uint32_t batted;  // the Baseball Bat struck it (message PUSH kind 6) this turn
    std::int32_t target_x;  // the cursor's target (message SET_TARGET)
    std::int32_t target_y;
    std::int32_t target_direction;
    std::int32_t target_handle;  // the cursor's fourth word (message SET_TARGET)
    std::array<std::uint8_t, 0x11> name_text;  // the worm's name as drawn
    std::array<std::uint8_t, 0x11> team_name_text;
    std::array<std::uint8_t, 0x12> health_text;  // its health as drawn, and at +9 the damage figure
    std::int32_t rope_reach_fixed;  // rope_reach in 16.16
    std::int32_t walked;  // how far it walked since the walk began
    std::uint32_t walk_start_frame;
    std::uint32_t facing_locked;  // set by message LOCK_FACING; a walk keeps the facing
    std::int32_t walk_direction;  // right_held - left_held when it last walked
    std::uint8_t facing_right;  // 0 left, 1 right
    std::uint8_t weapon_retracting;
    std::uint8_t aim_snap;
    std::uint8_t unknown_4;
    std::int32_t last_hit_frame;  // the frame the drill last struck; -1 strikes at once
    std::uint32_t poison_applied;  // the poison already taken at a turn's end
};

static_assert(sizeof(WormBlock) == 0x248);
static_assert(offsetof(WormBlock, cannot_walk) == 0x2E);
static_assert(offsetof(WormBlock, weapon) == 0x74);
static_assert(offsetof(WormBlock, up_held) == 0xD8);
static_assert(offsetof(WormBlock, walk_dust) == 0x110);
static_assert(offsetof(WormBlock, weapon_power) == 0x14C);
static_assert(offsetof(WormBlock, active) == 0x190);
static_assert(offsetof(WormBlock, name_text) == 0x1F4);
static_assert(offsetof(WormBlock, walked) == 0x22C);
static_assert(StreamBlock<WormBlock>);

// One queued animation step (0x14 bytes).
struct AnimationStep {
    std::int32_t target;
    std::int32_t glyph;
    std::int32_t speed;
    std::int32_t wraps;
    std::int32_t divisor;
};

// Written after tag 0x20: the sprite animation a worm's body
// plays, a ring of 16 queued steps.
struct AnimationBlock {
    std::int32_t glyph;  // the current glyph; 0 when idle
    std::int32_t value;  // the interpolated 16.16 value
    std::int32_t speed;  // the interpolation step's numerator
    std::int32_t wraps;  // stops the advance near a 16-bit wrap
    std::int32_t divisor;  // the interpolation step's divisor
    std::int32_t tail;  // the next free step (0..15)
    std::int32_t head;  // the next step to play (0..15)
    std::array<AnimationStep, 16> queue;
};

static_assert(sizeof(AnimationBlock) == 0x15C);
static_assert(StreamBlock<AnimationBlock>);

// Written to the unhashed record.
struct WormUnhashed {
    // Under the scheme's idle-position rule: where the worm last stood idle,
    // and whether a drowning has already sent it back there once.
    std::int32_t idle_x;
    std::int32_t idle_y;
    std::int8_t captured;
    std::array<std::uint8_t, 3> unknown_1;
};

static_assert(sizeof(WormUnhashed) == 0xC);
static_assert(StreamBlock<WormUnhashed>);

// A worm (tag 18, registry key (16 * team + slot, 2)). One of the values a
// worm's drawings ease (past the stream): message PRESENTATION, a
// frontend's, moves `value` toward `target`; the match's messages set
// them.
struct EasedValue {
    std::int32_t value = 0;
    std::int32_t target = 0;

    friend bool operator==(const EasedValue&, const EasedValue&) = default;
};

// The eased values of WormShown, in its order.
enum class ShownValue : std::uint8_t {
    AIM_FADE,
    AIM_GROW,
    TAG_FADE,
    TAG_GROW,
    ICON_POP,
};
inline constexpr std::size_t SHOWN_VALUE_COUNT = 5;

// What a worm's drawings read that its messages write.
struct WormShown {
    // The weapon whose icon shows over the worm, 0 for none (WA.exe
    // keeps the icon's picture by weapon).
    ids::Weapon icon_weapon = ids::Weapon::NONE;
    EasedValue aim_fade;
    EasedValue aim_grow;
    EasedValue tag_fade{.value = 0x10000, .target = 0x10000};
    EasedValue tag_grow{.value = 0x10000, .target = 0x10000};
    EasedValue icon_pop;
    // How many times the match has written each value and each target (by
    // ShownValue), so that a frontend easing its own copy also takes a write
    // that sets the value or the target it already had: a key that fades the
    // name tag out again after the frontend's own message PRESENTATION grew it back.
    std::array<std::uint32_t, SHOWN_VALUE_COUNT> value_writes{};
    std::array<std::uint32_t, SHOWN_VALUE_COUNT> target_writes{};

    friend bool operator==(const WormShown&, const WormShown&) = default;
};

// The match writes `which`'s value.
constexpr void write_value(WormShown& shown, ShownValue which, EasedValue& eased, std::int32_t value) {
    eased.value = value;
    ++shown.value_writes.at(static_cast<std::size_t>(which));
}

// The match writes `which`'s target.
constexpr void write_target(WormShown& shown, ShownValue which, EasedValue& eased, std::int32_t target) {
    eased.target = target;
    ++shown.target_writes.at(static_cast<std::size_t>(which));
}

// The match writes the aim display's targets.
constexpr void aim_toward(WormShown& shown, std::int32_t target) {
    write_target(shown, ShownValue::AIM_FADE, shown.aim_fade, target);
    write_target(shown, ShownValue::AIM_GROW, shown.aim_grow, target);
}

// The match writes the name tag's targets.
constexpr void tag_toward(WormShown& shown, std::int32_t target) {
    write_target(shown, ShownValue::TAG_FADE, shown.tag_fade, target);
    write_target(shown, ShownValue::TAG_GROW, shown.tag_grow, target);
}

// The aim display's and the name tag's values and targets all at `value`.
constexpr void show_all(WormShown& shown, std::int32_t value) {
    write_value(shown, ShownValue::AIM_FADE, shown.aim_fade, value);
    write_value(shown, ShownValue::AIM_GROW, shown.aim_grow, value);
    write_value(shown, ShownValue::TAG_FADE, shown.tag_fade, value);
    write_value(shown, ShownValue::TAG_GROW, shown.tag_grow, value);
    aim_toward(shown, value);
    tag_toward(shown, value);
}

struct Worm {
    static constexpr KindTag KIND_TAG = KindTag::WORM;
    StreamKeys keys;
    EntityBase entity;
    WormBlock block;
    AnimationBlock animation;
    WormUnhashed unhashed;
    WormShown shown;
    // Message PRESENTATION found the worm idle with its turn and no weapon in
    // hand that aims at a point or with a direction; at its next frame the
    // camera looks at it.
    std::uint8_t look_requested = 0;
};

}  // namespace wh::sim
