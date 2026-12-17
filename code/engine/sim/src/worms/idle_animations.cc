// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/idle_animations.hh>

#include <match/draws.hh>
#include <match/handles.hh>
#include <match/realtime.hh>
#include <teams/team_records.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>

#include <wh/math/wrapping.hh>

#include <array>
#include <cstddef>

namespace wh::sim {

namespace {

// An animation, its idle version, and when the pair counts (bit 0: the
// animation is a weapon's, centred before it is replaced; bit 1: only from
// logic version 95).
struct IdlePair {
    std::int32_t from;
    std::int32_t to;
    std::int32_t flags;
};

constexpr std::array IDLE_PAIRS{
    IdlePair{478, 0x8001DB, 0}, IdlePair{480, 0x8001DB, 0}, IdlePair{479, 0x8001DB, 0}, IdlePair{481, 0x8001DB, 0},
    IdlePair{472, 0x8001DB, 0}, IdlePair{475, 0x8001DB, 0}, IdlePair{362, 0x80016A, 0}, IdlePair{365, 368, 0},
    IdlePair{361, 0x800166, 0}, IdlePair{263, 0x800187, 0}, IdlePair{266, 0x80018A, 0}, IdlePair{242, 0x8001C0, 0},
    IdlePair{415, 0x80019C, 0}, IdlePair{381, 0x800199, 0}, IdlePair{284, 0x800199, 0}, IdlePair{409, 0x800199, 0},
    IdlePair{385, 0x800199, 0}, IdlePair{412, 0x80019C, 0}, IdlePair{424, 0x8001A2, 0}, IdlePair{418, 0x8001A2, 0},
    IdlePair{334, 0x80014E, 0}, IdlePair{167, 0x80014B, 0}, IdlePair{168, 0x80014B, 0}, IdlePair{169, 0x80014B, 0},
    IdlePair{170, 0x80014B, 0}, IdlePair{388, 0x800184, 0}, IdlePair{340, 0x800154, 0}, IdlePair{343, 0x800157, 0},
    IdlePair{346, 0x80015A, 0}, IdlePair{349, 0x80015D, 0}, IdlePair{352, 0x800160, 0}, IdlePair{358, 0x800166, 0},
    IdlePair{337, 0x800151, 0}, IdlePair{307, 0x800133, 0}, IdlePair{310, 0x800136, 0}, IdlePair{406, 0x80018D, 0},
    IdlePair{397, 0x80018D, 0}, IdlePair{400, 0x80018D, 0}, IdlePair{328, 0x800148, 0}, IdlePair{516, 0x8001EE, 1},
    IdlePair{564, 0x8001E8, 1}, IdlePair{525, 0x8001B4, 1}, IdlePair{528, 0x8001B7, 1}, IdlePair{531, 0x8001BA, 1},
    IdlePair{534, 0x8001BD, 1}, IdlePair{685, 0x8002B3, 1}, IdlePair{688, 0x8002B6, 1}, IdlePair{543, 0x8001EB, 1},
    IdlePair{558, 0x8001F4, 1}, IdlePair{570, 0x8001F7, 1}, IdlePair{591, 427, 1},      IdlePair{522, 433, 1},
    IdlePair{519, 0x8001AE, 1}, IdlePair{537, 0x8001E2, 1}, IdlePair{540, 485, 1},      IdlePair{576, 0x800139, 1},
    IdlePair{579, 0x80013C, 1}, IdlePair{582, 0x80013F, 1}, IdlePair{585, 0x800142, 1}, IdlePair{588, 0x800145, 1},
    IdlePair{143, 0x800130, 1}, IdlePair{179, 0x80012D, 2}, IdlePair{469, 0x8001D5, 2},
};

bool counts(const IdlePair& pair, Rules rules) { return (pair.flags & 2) == 0 || rules.marked_idle_pairs(); }

// The fidgets: an idle worm whose animation is one of them leaves it be.
bool is_fidget(std::int32_t glyph) {
    switch (glyph) {
    case 182:
    case 191:
    case 194:
    case 197:
    case 200:
    case 203:
    case 206:
    case 209:
    case 212:
    case 215:
    case 218:
    case 226:
    case 229:
    case 232:
    case 235:
    case 238:
        return true;
    default:
        return false;
    }
}

}  // namespace

IdleAnimations idle_animations(const Worm& worm, MatchState& match) {
    const WormBlock& block = worm.block;
    if (block.celebrating != 0) {
        return {.main = 241, .alternate = 0};
    }

    if (team_record(match, block.team).eliminated != 0) {
        return {.main = 242, .alternate = 448};
    }

    const RosterTeam& roster = match.settings.roster[block.team - 1];
    if (roster.passive != 0) {
        return {.main = roster.speech_bank + 245, .alternate = roster.speech_bank + 451};
    }

    if (block.poison != 0) {
        return {.main = 179, .alternate = 301};
    }

    return {.main = worm_record(match, block.team, block.slot).health < 30 ? 188 : 185, .alternate = 0};
}

std::optional<std::uint32_t> pick_idle_animation(Worm& worm, MatchState& match) {
    const AnimationFrame frame = animation_frame(worm.animation);
    WormBlock& block = worm.block;
    if (block.has_turn != 0 || block.turn_ending != 0) {
        return std::nullopt;
    }

    const WormState state = state_of(worm);
    if (state != WormState::IDLE && state != WormState::IDLE_BLOCKED) {
        return std::nullopt;
    }

    if (frame.glyph != 179 && frame.glyph != 185 && frame.glyph != 188) {
        return std::nullopt;
    }

    if (block.idle_animation_cooldown != 0) {
        --block.idle_animation_cooldown;
        return std::nullopt;
    }

    if (math::Fixed::ONE_RAW - (frame.value & 0xFFFF) > 0x1999) {
        return std::nullopt;
    }

    block.idle_animation_cooldown = static_cast<std::uint16_t>(draw_team_random(match, worm.block.team)) % 100 + 200;

    struct Choice {
        std::int32_t glyph;
        std::int32_t weight;
    };

    std::array<Choice, 32> choices{};
    std::size_t count = 0;
    // WA.exe's list skips a glyph it holds already; these lists name each
    // glyph once.
    const auto add = [&](std::int32_t glyph, std::int32_t weight) {
        choices[count++] = {.glyph = glyph, .weight = weight};
    };

    if (frame.glyph == 179) {
        if (block.poison != 0) {
            add(0xB6, 10);
        }
    } else if (frame.glyph == 185) {
        if (block.recent_hits != 0) {
            add(block.recent_hits <= 25 ? 0xE5 : 0xCE, 10);
            block.recent_hits = 0;
        } else {
            add(0xBF, 50);
            add(0xC2, 20);
            add(0xC5, 50);
            add(0xC8, 20);
            add(0xCB, 20);
            add(0xD1, 30);
            add(0xD4, 50);
            add(0xD7, 20);
            add(0xE2, 30);
            add(0xEB, 20);
            add(0xE8, 5);
            add(0xEE, 5);
            add(0xDA, 5);
        }
    }

    // The first choice whose share of the weights passes the roll; the roll
    // is drawn even when there is nothing to choose.
    const auto roll =
        static_cast<std::int32_t>(static_cast<std::uint16_t>(draw_team_random(match, worm.block.team) >> 8));
    std::int32_t total = 0;

    for (std::size_t index = 0; index < count; ++index) {
        total = math::wrapping_add(total, choices[index].weight);
    }

    std::int32_t cumulative = 0;

    for (std::size_t index = 0; index < count; ++index) {
        cumulative = math::wrapping_add(cumulative, choices[index].weight);

        if (roll >= math::wrapping_mul(cumulative, math::Fixed::ONE_RAW) / total) {
            continue;
        }

        const std::int32_t fidget = choices[index].glyph;
        queue_animation(worm.animation, fidget, match);
        queue_animation(worm.animation, idle_animations(worm, match).main, match);
        touch_handle(match, block.handle_slot);

        if (fidget == 0xB6) {
            return draw_team_random(match, worm.block.team);  // the cough's sound
        }

        return std::nullopt;
    }

    return std::nullopt;
}

void keep_idle_animation(Worm& worm, MatchState& match) {
    const AnimationFrame frame = animation_frame(worm.animation);
    const IdleAnimations animations = idle_animations(worm, match);
    if (animations.alternate != 0 && frame.glyph == animations.alternate) {
        return;
    }

    if (frame.glyph == animations.main) {
        return;
    }

    const Rules rules = match.settings.rules();

    // Already an idle version: once it has played, the worm's own idle one.
    for (const IdlePair& pair : IDLE_PAIRS) {
        if (pair.to == frame.glyph && counts(pair, rules)) {
            if (static_cast<std::int32_t>(static_cast<std::uint32_t>(frame.value) & 0xFFFF0000) >=
                math::Fixed::ONE_RAW) {
                queue_animation(worm.animation, animations.main, match);
            }

            return;
        }
    }

    // A weapon's animation is first centred, then replaced.
    for (const IdlePair& pair : IDLE_PAIRS) {
        // A weapon's pair always counts (only idle pairs wait for logic
        // version 95).
        if (pair.from == frame.glyph && (pair.flags & 1) != 0) {
            if (frame.value == 0x8000) {
                queue_animation(worm.animation, pair.to, match);
            } else {
                std::int32_t centred = 0x8000;

                if (math::wrapping_abs(math::wrapping_sub(frame.value, 0x8000)) >= 0x71C) {
                    centred =
                        static_cast<std::int32_t>((static_cast<std::int64_t>(frame.value) * 0xB333) >> 16) + 0x2666;
                }

                set_animation_value(worm.animation, centred);
            }

            return;
        }
    }

    for (const IdlePair& pair : IDLE_PAIRS) {
        if (pair.from == frame.glyph && counts(pair, rules)) {
            return;
        }
    }

    if (is_fidget(frame.glyph)) {
        return;
    }

    reset_animation(worm.animation);

    if (animations.alternate != 0) {
        queue_animation(worm.animation, animations.alternate, match);
    }

    queue_animation(worm.animation, animations.main, match);
}

void play_idle_version(Worm& worm, std::int32_t previous_glyph, MatchState& match) {
    const Rules rules = match.settings.rules();

    for (const IdlePair& pair : IDLE_PAIRS) {
        if (pair.from != previous_glyph) {
            continue;
        }

        if ((pair.flags & 1) == 0 && counts(pair, rules)) {
            reset_animation(worm.animation);
            queue_animation(worm.animation, pair.to, match);
        }
    }
}

}  // namespace wh::sim
