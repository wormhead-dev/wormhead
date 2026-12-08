// SPDX-License-Identifier: GPL-3.0-or-later
// The line queue, and the speech that fills it. Every line a worm or the
// manager says goes through the manager's message STATUS_LINE into the queue; the
// turn's end waits for the queue to empty, so a line said is as much the
// simulation as the match's random draws it makes. WA.exe draws the queue
// as the message board at the top of the screen; the frontend draws it
// from LineQueued and MatchState::transient.lines.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/messages/status_line.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::sim {

// Message STATUS_LINE's handler: a line of `kind` joins the queue unless it is full;
// `clear` empties the queue first. A negative kind is held three times as
// long.
std::optional<std::uint32_t> post_line(MatchState& match, std::int32_t kind, bool clear);

// The queue's frame: the line shown fades in, is held, fades out, and the
// next follows.
void tick_lines(Manager& manager, MatchState& match);

// The queue is empty: every line said has faded out.
[[nodiscard]] bool no_lines_queued(const MatchState& match);

// A line's kind (StatusLine word 4): the match's own lines', or a team's
// speech bank's, past it from 17.
inline constexpr std::int32_t MATCH_LINE = 23;
inline constexpr std::int32_t FIRST_TEAM_LINE = 17;

[[nodiscard]] inline std::int32_t team_line_kind(std::int32_t speech_bank) { return speech_bank + FIRST_TEAM_LINE; }

// A line of `kind` said to the manager, its words
// given as keys.
void say(MatchDelivery& delivery, std::int32_t kind, std::int32_t clear, const LineText& text = {});

// One of language list `list`, picked with the
// match's generator; list 0 is WA.exe's own empty line.
void say_random_line(MatchDelivery& delivery, std::int32_t kind, std::int32_t list);

// The team's reaction and the team's reaction: a reaction from
// language list `list`, picked with the match's generator, in the voice of
// a team or worm named `name` (and with `number`, which only
// the team's reaction's lines take). A positive trigger empties the queue
// first.
void say_reaction(MatchDelivery& delivery, std::int32_t trigger, std::int32_t kind, std::span<const std::uint8_t> name,
                  std::int32_t list, std::int32_t number = 0);

// The language lists the lines are picked from (the text lookup
// at each sender).
inline constexpr std::int32_t WEAPONS_FREED_LIST = 1692;
inline constexpr std::int32_t TURN_START_LIST = 1693;
inline constexpr std::int32_t VICTORY_LIST = 1694;
inline constexpr std::int32_t DEATH_LIST = 1695;
inline constexpr std::int32_t QUEUED_TEAM_LIST = 1696;
inline constexpr std::int32_t DRAW_LIST = 1697;
inline constexpr std::int32_t DROWNED_LIST = 1698;
inline constexpr std::int32_t SUDDEN_DEATH_LIST = 1699;
inline constexpr std::int32_t QUEUED_REACTION_LISTS = 1700;  // Plus the reaction's table
inline constexpr std::int32_t ROUND_ENDING_LIST = 1714;
inline constexpr std::int32_t WEAPONS_LEFT_LIST = 1736;
inline constexpr std::int32_t MATCH_START_LIST = 1737;
inline constexpr std::int32_t FLASH_LIST = 1738;
inline constexpr std::int32_t SCALES_LIST = 1739;
inline constexpr std::int32_t HOME_RUN_LIST = 1740;
inline constexpr std::int32_t UTILITY_CRATE_LIST = 1741;
inline constexpr std::int32_t HEALTH_CRATE_LIST = 1742;
inline constexpr std::int32_t WEAPON_CRATE_LIST = 1691;
inline constexpr std::int32_t POISONED_LIST = 1743;
// The single strings: a team that left, and none, one, or a number of
// shots or ropes left.
inline constexpr std::int32_t SURRENDER_STRING = 1719;
inline constexpr std::int32_t NONE_LEFT_STRING = 1715;
inline constexpr std::int32_t ONE_LEFT_STRING = 1716;
inline constexpr std::int32_t SOME_LEFT_STRING = 1717;

// "None left", "one left", or how many, the number in its plural form when
// the plural lines are on.
[[nodiscard]] LineText count_left_text(std::int32_t left, bool plural);

// The name argument of a line: the first 20 bytes of `name`.
[[nodiscard]] std::array<std::uint8_t, 20> line_name(std::span<const std::uint8_t> name);

}  // namespace wh::sim
