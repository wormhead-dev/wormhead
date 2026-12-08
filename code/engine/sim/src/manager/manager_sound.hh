// SPDX-License-Identifier: GPL-3.0-or-later
// The sounds the manager asks for (docs/design/audio.md, section 5.1): the
// turn's lines and ticks, queued for the step's end on the screen, and the
// team whose voice a line is said in.
#pragma once

#include <match/handlers.hh>

#include <wh/ids/sound.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

inline constexpr std::int32_t MANAGER_SOUND_PRIORITY = 8;

// The manager's sound fields, as slot numbers: the earthquake's rumble,
// the flash's, and the match's home-run jingle,
// which every worm plays into.
enum class ManagerSound : std::uint8_t {
    QUAKE_LOW = 1,
    QUAKE_HIGH = 2,
    FLASH_LOW = 3,
    FLASH_HIGH = 4,
    HOME_RUN = HOME_RUN_FIELD,
};

[[nodiscard]] SoundSlot manager_slot(ObjectId manager, ManagerSound field);

// The step's sound queue: `sound` for the step's end, heard on the screen.
void queue_screen_sound(MatchDelivery& delivery, ids::Sound sound, std::int32_t priority = MANAGER_SOUND_PRIORITY,
                        std::int32_t pitch = math::Fixed::ONE_RAW, std::int32_t volume = math::Fixed::ONE_RAW);

// A line in team `team`'s voice (1-based), queued as the manager queues its
// lines.
void queue_team_line(MatchDelivery& delivery, std::uint32_t team, ids::SpeechCategory line);

// The turn timer's tick, a little lower for each
// second left.
void queue_countdown_tick(MatchDelivery& delivery, std::int32_t seconds);

// The team of the standing worm (world layer 2) nearest to (x, y) by the
// sum of the distances along each axis, among the teams other than `team`;
// the first in the world's list wins a tie. 0 when there is none.
[[nodiscard]] std::uint32_t nearest_other_team(const MatchState& match, std::uint32_t team, math::Fixed x,
                                               math::Fixed y);

// The nearest other team, or `team` itself when there is none, as every
// caller of falls back.
[[nodiscard]] std::uint32_t nearest_other_team_or(const MatchState& match, std::uint32_t team, math::Fixed x,
                                                  math::Fixed y);

}  // namespace wh::sim
