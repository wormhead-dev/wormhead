// SPDX-License-Identifier: GPL-3.0-or-later
// Message STATUS_LINE: a line for the line queue. Both of WA.exe's senders put five
// words in 1032 bytes for (0, 20): the speech line {0, 0, clear, text,
// kind}; the weapon status {team, 1, 1, text, 23}. wh-sim's say sends 20
// bytes.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/weapon_setting.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct StatusLine {
    static constexpr MessageId ID = MessageId::STATUS_LINE;
    std::int32_t team = 0;         // [0] the worm's team for a weapon status, else 0
    std::int32_t team_only = 0;  // [1] 1 for a weapon status, else 0
    std::int32_t clear = 0;        // [2] nonzero: the queue empties first
    std::int32_t text_key =
        0;  // [3] WA.exe passes the address of the text it formatted; wh-sim leaves it 0 (the words are in LineText)
    std::int32_t kind = 0;  // [4] the match's line or a team's speech bank's; negative: held three times as long
    friend bool operator==(const StatusLine&, const StatusLine&) = default;
};

static_assert(sizeof(StatusLine) == 20 && offsetof(StatusLine, team_only) == 4 && offsetof(StatusLine, clear) == 8 &&
              offsetof(StatusLine, text_key) == 12 && offsetof(StatusLine, kind) == 16);
static_assert(WordLayout<StatusLine> && MessageType<StatusLine>);

// Where a line's words come from. wh-sim keeps no text: a frontend
// formats the line from these keys with the match's language, as WA.exe's
// the status line does from the text it looked up.
enum class LineTextKind : std::int32_t {
    NONE = 0,  // no words: WA.exe's empty line (the Earthquake and the rain)
    // A line picked from language list `id`: its (draw % its length)th,
    // formatted with the name and then the number.
    LIST = 1,
    // Language string `id`, with the name or the number.
    STRING = 2,
    // "+number", the health a crate gave (WA.exe's own text).
    HEALTH_GAIN = 3,
    // Weapon `id`'s name and its settings: " (number)" when number is
    // above 0, then each setting `shown` names.
    WEAPON_STATUS = 4,
    // The weapons a crate gave: `number` of weapon `id`, or its name alone
    // when `shown` is 0.
    WEAPONS_TAKEN = 5,
};

// How the status line writes a line's number: as digits, or as the
// plural form of its text.
enum class NumberStyle : std::int32_t {
    DIGITS = 0,
    PLURAL = 3,
};

// The settings a weapon status shows, as bits of LineText::shown.
inline constexpr std::int32_t SHOWS_FUSE = 1;  // ", fuse seconds" (string 1735)
inline constexpr std::int32_t SHOWS_BOUNCE = 2;  // ", bounce" low (1732) or high (1733)
inline constexpr std::int32_t SHOWS_PARAMETER = 4;  // ", parameter" (string 1734)

struct LineText {
    LineTextKind kind = LineTextKind::NONE;
    std::int32_t id = 0;
    std::uint32_t draw = 0;  // LIST: the match draw's low byte
    std::int32_t number = 0;  // the number argument
    NumberStyle number_style = NumberStyle::DIGITS;  // the status line's kind for it
    // WEAPON_STATUS: shows_fuse, shows_bounce, shows_parameter; WEAPONS_TAKEN:
    // 1 with the count.
    std::int32_t shown = 0;
    std::int32_t fuse_seconds = 0;  // WEAPON_STATUS
    Bounce bounce = Bounce::LOW;  // WEAPON_STATUS
    std::int32_t parameter = 0;  // WEAPON_STATUS
    std::array<std::uint8_t, 20> name{};  // the name argument: a worm's or a team's
    friend bool operator==(const LineText&, const LineText&) = default;
};

static_assert(WordLayout<LineText>);

// Message STATUS_LINE as wh-sim sends it: WA.exe's five words, then the line's words
// as keys in the words past them, which WA.exe's handler never reads.
struct StatusLineWords {
    StatusLine line;
    LineText text;
};

static_assert(WordLayout<StatusLineWords> && offsetof(StatusLineWords, text) == sizeof(StatusLine));

}  // namespace wh::sim
