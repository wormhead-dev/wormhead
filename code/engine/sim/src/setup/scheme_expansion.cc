// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/scheme_expansion.hh>

#include <setup/block_bytes.hh>
#include <setup/scheme_expansion_stores.hh>
#include <setup/scheme_tables_data.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>

namespace wh::sim::setup {

namespace {

using expansion::Source;
using expansion::Store;
using expansion::Tier;

constexpr SetupStop STRENGTH_OUTSIDE{SetupBlocker::UNPORTED, "a weapon strength index past the strength tables"};

// The strength tables of the match's logic version.
class Strengths {
public:
    explicit Strengths(std::int32_t logic)
        : logic_29_(logic == 29)
        , stops_past_(logic == 34 || logic == 41 || logic == 42) {}

    // The table's entry `index` (a scheme byte, read signed): 0 before the
    // tables and, for most versions, past them. Logic 29's tiers start 8
    // apart, so an index between them, or past its last, has none. Logic 34,
    // 41 and 42 read other data past the tables, which WORMHEAD doesn't
    // carry: none there either.
    [[nodiscard]] std::optional<std::int32_t> at(Tier tier, std::int8_t index) const {
        if (logic_29_) {
            return logic_29_at(LOGIC_29_BASES[std::to_underlying(tier)] + index);
        }

        const std::ptrdiff_t position = BASES[std::to_underlying(tier)] + index;
        const auto table = scheme_tables::strengths();
        if (position < 0) {
            return 0;
        }

        if (position < std::ssize(table)) {
            return table[static_cast<std::size_t>(position)];
        }

        if (stops_past_) {
            return std::nullopt;
        }

        return 0;
    }

private:
    static constexpr std::ptrdiff_t TIER_SIZE = 5;
    static constexpr std::ptrdiff_t LOGIC_29_TIER_STEP = 8;
    static constexpr std::array<std::ptrdiff_t, 4> BASES{0, 5, 10, 15};
    static constexpr std::array<std::ptrdiff_t, 4> LOGIC_29_BASES{0, 0, 8, 16};

    [[nodiscard]] static std::optional<std::int32_t> logic_29_at(std::ptrdiff_t position) {
        if (position < 0) {
            return 0;
        }

        const auto table = scheme_tables::logic_29_strengths();
        const std::ptrdiff_t tier = position / LOGIC_29_TIER_STEP;
        const std::ptrdiff_t entry = position % LOGIC_29_TIER_STEP;
        if (entry >= TIER_SIZE || tier * TIER_SIZE >= std::ssize(table)) {
            return std::nullopt;
        }

        return table[static_cast<std::size_t>(tier * TIER_SIZE + entry)];
    }

    bool logic_29_ = false;
    bool stops_past_ = false;
};

class Expansion {
public:
    Expansion(const MatchRequest& request, PreMatch& match)
        : request_(request)
        , scheme_(match.scheme)
        , block_(match.settings)
        , strengths_(match.settings.logic_version) {}

    void apply(std::span<const Store> run) {
        for (const Store& store : run) {
            std::int32_t value = store.value;

            switch (store.source) {
            case Source::CONSTANT:
                break;
            case Source::COPY:
                value = scheme_[store.scheme];
                break;
            case Source::TIMES_20:
                value = 20 * scheme_[store.scheme];
                break;
            default:  // Source::SCALED
                value = strength(store.tier, scheme_[store.scheme], store.value);
                break;
            }

            block_.put(weapon_parameter(store.parameter), static_cast<std::uint32_t>(value), store.width);
        }
    }

    // The scaled value of and on: the strength the scheme byte indexes
    // (signed), times a percentage, divided by 100 truncating (the
    // quotient's low bytes are stored, not the product's). Past the tables carried it notes
    // the stop and gives 0.
    [[nodiscard]] std::int32_t strength(Tier tier, std::uint8_t index, std::int32_t percent) {
        const auto entry = strengths_.at(tier, static_cast<std::int8_t>(index));
        if (!entry) {
            outside_ = true;
            return 0;
        }

        return percent * *entry / 100;
    }

    [[nodiscard]] bool outside() const { return outside_; }

    [[nodiscard]] std::uint8_t scheme(std::size_t offset) const { return scheme_[offset]; }

    [[nodiscard]] std::uint16_t scheme_word(std::size_t offset) const { return scheme_u16(scheme_, offset); }

    [[nodiscard]] std::uint32_t scheme_dword(std::size_t offset) const { return scheme_u32(scheme_, offset); }

    [[nodiscard]] BlockBytes& block() { return block_; }

    [[nodiscard]] std::int32_t logic() const { return block_.s32(offsetof(SettingsBlock, logic_version)); }

    [[nodiscard]] Rules rules() const { return Rules{logic()}; }

    [[nodiscard]] const MatchRequest& request() const { return request_; }

private:
    const MatchRequest& request_;
    const SchemeBytes& scheme_;
    BlockBytes block_;
    Strengths strengths_;
    bool outside_ = false;
};

// The emulation family of a build.
std::int32_t build_family(std::int32_t build) {
    switch (build) {
    case 29:
        return 1;
    case 57:
        return 2;
    case 148:
        return 3;
    case 150:
        return 4;
    case 152:
        return 5;
    case 165:
        return 6;
    case 354:
        return 7;
    case 446:
    case 447:
        return 8;
    default:
        return 0;
    }
}

// The family of the build that recorded the replay: the local participant's
// record online, the header's build otherwise, the logic version when the
// header has none.
std::int32_t recording_family(const PreMatch& match) {
    const SettingsBlock& settings = match.settings;
    if (settings.plays_recording == 0) {
        return 0;
    }

    if (settings.participant_count != 0) {
        if (settings.local_participant < 0) {
            return 0;
        }

        return build_family(settings.participants[static_cast<std::size_t>(settings.local_participant)].build);
    }

    if (settings.build != -1) {
        return build_family(settings.build);
    }

    const Rules rules{settings.logic_version};
    if (rules.headerless_recording_family_1()) {
        return 1;
    }

    return rules.headerless_recording_family_2() ? 2 : 0;
}

struct Ladder {
    std::uint32_t first = 0;  // below it, no bucket
    std::uint8_t first_bucket = 0;
    std::span<const std::uint32_t> thresholds;  // each starts the next bucket
    std::uint16_t newest_logic = 0;             // the clamp's limit
};

constexpr std::array<std::uint32_t, 8> FAMILY_5{0x4CD67227, 0x4CDC1901, 0x4CDC4A6B, 0x4CDC5C87,
                                                0x4CDC9407, 0x4CDDB6A8, 0x4CE0604A, 0x4CE1EB37};
constexpr std::array<std::uint32_t, 12> FAMILY_6{0x4CE44835, 0x4D1E334C, 0x4D1E334D, 0x4D1FA4DF,
                                                 0x4D23B85B, 0x4D641EC8, 0x4DFC6CEE, 0x4DFD1C6D,
                                                 0x4E04EF75, 0x4E29CCC0, 0x4F4BA48F, 0x5079B5C9};
constexpr std::array<std::uint32_t, 8> FAMILY_7{0x50ED650D, 0x50EEAA61, 0x50EEDF6B, 0x50F2F2EC,
                                                0x50F3F043, 0x50F41866, 0x50F48C78, 0x50F48E26};
constexpr std::array<std::uint32_t, 1> FAMILY_8{0x520D2139};

// The playback's emulation bucket and the logic version the scheme asks
// for. `stamp` is the switch's value, or the recording's time when the
// switch is 1.
void classify_bucket(Expansion& expansion, std::int32_t family, std::uint64_t stamp) {
    BlockBytes& block = expansion.block();
    const Rules rules = expansion.rules();
    std::uint16_t newest = 0;
    std::uint8_t bucket = 0;
    const auto ladder = [&](const Ladder& rungs) -> bool {
        newest = rungs.newest_logic;
        const auto high = static_cast<std::int32_t>(stamp >> 32);
        const auto low = static_cast<std::uint32_t>(stamp);
        if (high > 0) {
            bucket = static_cast<std::uint8_t>(rungs.first_bucket + rungs.thresholds.size());
            return true;
        }

        if (high < 0 || low < rungs.first) {
            return false;
        }

        bucket = rungs.first_bucket;

        for (const std::uint32_t threshold : rungs.thresholds) {
            if (low >= threshold) {
                ++bucket;
            }
        }

        return true;
    };

    switch (family) {
    case 1:
        newest = 76;
        bucket = 1;
        break;
    case 2:
        newest = 82;
        bucket = 2;
        break;
    case 3:
        newest = 151;
        bucket = static_cast<std::uint8_t>((rules.family_3_second_bucket() ? 1 : 0) + 1);
        block.put8(offsetof(SettingsBlock, early_emulation), 1);
        break;
    case 4:
        newest = 152;
        bucket = static_cast<std::uint8_t>((rules.family_4_second_bucket() ? 1 : 0) + 1);
        block.put8(offsetof(SettingsBlock, early_emulation), 1);
        break;
    case 5:
        if (!ladder({.first = 0x4CD5871A, .first_bucket = 3, .thresholds = FAMILY_5, .newest_logic = 159})) {
            block.put8(offsetof(SettingsBlock, emulation_bucket), 0);
            return;
        }

        if (bucket == 3) {  // The oldest bucket skips the clamp
            block.put8(offsetof(SettingsBlock, emulation_bucket), bucket);
            return;
        }

        break;
    case 6:
        if (!ladder({.first = 0x4CE2D6EE, .first_bucket = 12, .thresholds = FAMILY_6, .newest_logic = 167})) {
            block.put8(offsetof(SettingsBlock, emulation_bucket), 0);
            return;
        }

        break;
    case 7:
        if (!ladder({.first = 0x50ED40B8, .first_bucket = 25, .thresholds = FAMILY_7, .newest_logic = 251})) {
            block.put8(offsetof(SettingsBlock, emulation_bucket), 0);
            return;
        }

        break;
    case 8:
        if (!ladder({.first = 0x51488EE1, .first_bucket = 33, .thresholds = FAMILY_8, .newest_logic = 300})) {
            block.put8(offsetof(SettingsBlock, emulation_bucket), 0);
            return;
        }

        break;
    default:
        block.put8(offsetof(SettingsBlock, emulation_bucket), 0);
        return;
    }

    block.put8(offsetof(SettingsBlock, emulation_bucket), bucket);
    // The logic version scheme byte 0x103 asks for (with byte 0xDB above it
    // from family 8), when it is one the family had.
    std::uint32_t asked = expansion.scheme(0x103);

    if (family >= 8) {
        asked |= static_cast<std::uint32_t>(expansion.scheme(0xDB)) << 8;

        if (asked - 1 <= static_cast<std::uint32_t>(newest) - 1) {
            block.put32(offsetof(SettingsBlock, logic_version), asked);
            block.put8(offsetof(SettingsBlock, version_from_scheme), 1);
        } else {
            block.put8(offsetof(SettingsBlock, version_from_scheme), 0);
        }

        return;
    }

    if (asked == 0) {
        block.put8(offsetof(SettingsBlock, version_from_scheme), 0);
        return;
    }

    block.put32(offsetof(SettingsBlock, logic_version), std::min(asked, std::uint32_t{newest}));
    block.put8(offsetof(SettingsBlock, version_from_scheme), 1);
}

void classify_emulation(Expansion& expansion, const PreMatch& match) {
    std::uint64_t stamp = expansion.request().host.rubberworm_emulation;
    if (stamp == 0) {
        expansion.block().put8(offsetof(SettingsBlock, emulation_bucket), 0);
        return;
    }

    const std::int32_t family = recording_family(match);
    // With the switch at 1, the recording's own time (the front of the time
    // records). WA.exe also tests the playback flag, which a family already
    // implies.
    const auto& history = expansion.request().history;
    if (stamp == 1 && family != 0 && !history.empty()) {
        stamp = history.front().time;
    }

    classify_bucket(expansion, family, stamp);
}

// The pixel-bug emulation, for build 165 recordings.
void classify_pixel_bug(Expansion& expansion, const PreMatch& match) {
    const SettingsBlock& settings = match.settings;
    bool emulate = false;
    if (expansion.request().host.px_bug_emulation != 0 && settings.plays_recording != 0) {
        if (settings.participant_count != 0) {
            emulate = settings.local_participant >= 0 &&
                      settings.participants[static_cast<std::size_t>(settings.local_participant)].build == 165;
        } else {
            emulate = settings.build == 165;
        }
    }

    expansion.block().put8(offsetof(SettingsBlock, pixel_bug), emulate ? 1 : 0);
}

// With team weapons (scheme byte 0x22), four bytes for each of eight
// weapons, four more before the rules drop them.
void apply_team_weapons(SchemeBytes& scheme, Rules rules) {
    if (scheme[0x22] == 0) {
        return;
    }

    struct SchemeStore {
        std::uint8_t offset;
        std::uint8_t value;
    };

    constexpr std::array<SchemeStore, 32> STORES{{
        {0xB9, 2}, {0xB8, 0}, {0xBA, 7}, {0xBB, 1}, {0xAD, 2}, {0xAC, 0}, {0xAE, 4}, {0xAF, 1},
        {0xB5, 2}, {0xB4, 0}, {0xB6, 1}, {0xB7, 1}, {0xB1, 2}, {0xB0, 0}, {0xB2, 1}, {0xB3, 1},
        {0xA1, 2}, {0xA0, 0}, {0xA2, 1}, {0xA3, 1}, {0xA5, 2}, {0xA4, 0}, {0xA6, 2}, {0xA7, 1},
        {0xA9, 2}, {0xA8, 0}, {0xAA, 1}, {0xAB, 1}, {0xBD, 3}, {0xBC, 0}, {0xBE, 0}, {0xBF, 1},
    }};

    for (const SchemeStore& store : STORES) {
        scheme[store.offset] = store.value;
    }

    if (!rules.team_weapons_four_stores_dropped()) {
        scheme[0xB6] = 2;
        scheme[0xB2] = 2;
        scheme[0xA6] = 0;
        scheme[0xBD] = 2;
    }
}

// A strength times 15, by the rules 10, divided by 50.
std::int32_t pre_split_strength(Expansion& expansion, std::uint8_t index) {
    return expansion.strength(Tier::A, index, expansion.rules().strengths_by_ten() ? 20 : 30);
}

// The rules after the weapons.
void expand_rules(Expansion& expansion) {
    BlockBytes& block = expansion.block();
    const auto scheme = [&](std::size_t offset) { return expansion.scheme(offset); };
    const auto signed_scheme = [&](std::size_t offset) { return static_cast<std::int8_t>(scheme(offset)); };
    const Rules rules = expansion.rules();

    block.put16(offsetof(SettingsBlock, max_wind), expansion.scheme_word(0x129));
    block.put8(offsetof(SettingsBlock, fixed_wind), scheme(0x128));
    const std::uint32_t friction = expansion.scheme_dword(0x130);
    block.put32(offsetof(SettingsBlock, entity_friction), friction);
    const auto percent = static_cast<std::uint8_t>((100 * friction + 99) >> 16);
    block.put8(offsetof(SettingsBlock, friction_percent), percent);
    block.put8(offsetof(SettingsBlock, friction_from_percent),
               (static_cast<std::uint32_t>(percent) << 16) / 100 == friction ? 1 : 0);
    block.put16(offsetof(SettingsBlock, start_wait_seconds), 150);
    block.put16(offsetof(SettingsBlock, lag_wait_seconds), 150);
    block.put8(offsetof(SettingsBlock, worm_placement), scheme(0x14));
    block.put8(offsetof(SettingsBlock, worm_select),
               rules.worm_select_modes()
                   ? scheme(0x09)
                   : std::to_underlying(scheme(0x09) != 0 ? WormSelect::CHOSEN : WormSelect::IN_ORDER));
    block.put8(offsetof(SettingsBlock, fall_damage), 50U * scheme(0x05));  // a byte multiply that wraps
    block.put8(offsetof(SettingsBlock, sudden_death_clock), scheme(0x03));
    block.put8(offsetof(SettingsBlock, dud_mines), scheme(0x13));
    block.put8(offsetof(SettingsBlock, timer_waits_for_worm), scheme(0x14D));
    block.put16(offsetof(SettingsBlock, replay_damage), scheme(0x04) != 0 ? 350 : 25000);
    block.put8(offsetof(SettingsBlock, replay_kills), scheme(0x04) != 0 ? 3 : 20);
    block.put8(offsetof(SettingsBlock, retreat_seconds), scheme(0x01));
    block.put8(offsetof(SettingsBlock, min_retreat_seconds), scheme(0x02));
    const std::int32_t wind = signed_scheme(0x17);
    block.put16(offsetof(SettingsBlock, round_seconds), static_cast<std::uint32_t>(wind < 0 ? -wind : 60 * wind));
    block.put16(offsetof(SettingsBlock, turn_seconds),
                static_cast<std::uint32_t>(std::int32_t{signed_scheme(0x16)}));  // read signed
    block.put8(offsetof(SettingsBlock, last_worm_leaves_weapons), scheme(0x0D));
    block.put8(offsetof(SettingsBlock, hurt_keeps_turn), scheme(0x14E));
    block.put8(offsetof(SettingsBlock, shots_keep_turn), scheme(0x14F));

    // Scheme byte 0x11, a switch, or a turn time in its upper bits.
    const std::uint8_t mode = scheme(0x11);
    const std::uint8_t retreat = scheme(0x12);
    const std::uint32_t retreat_or_none = retreat == 4 ? 0xFFU : std::uint32_t{retreat};
    const auto keep_retreat = [&] {
        block.put8(offsetof(SettingsBlock, placed_mine_fuse), retreat_or_none);
        block.put8(offsetof(SettingsBlock, dud_mines), scheme(0x13));
    };
    const auto no_turn_time = [&](std::uint32_t retreat_byte) {
        block.put8(offsetof(SettingsBlock, placed_mine_fuse), retreat_byte);
        block.put8(offsetof(SettingsBlock, dud_mines), 0);
    };

    switch (mode) {
    case 0:
        block.put8(offsetof(SettingsBlock, placed_objects), 0);
        block.put8(offsetof(SettingsBlock, placed_object_kind), std::to_underlying(PlacedObjects::MINES));
        no_turn_time(retreat_or_none);
        break;
    case 1:
    case 5:
        block.put8(offsetof(SettingsBlock, placed_objects), 8);
        block.put8(offsetof(SettingsBlock, placed_object_kind),
                   std::to_underlying(mode == 1 ? PlacedObjects::MINES : PlacedObjects::BOTH));
        keep_retreat();
        break;
    case 2:
        block.put8(offsetof(SettingsBlock, placed_objects), 8);
        block.put8(offsetof(SettingsBlock, placed_object_kind), std::to_underlying(PlacedObjects::DRUMS));
        no_turn_time(3);
        break;
    default:
        if (rules.placed_object_counts() && (mode & 3) != 0 && (mode & 0xFC) >= 8) {
            const std::int32_t units = mode >> 2;
            std::int32_t seconds = units - 2;
            if (seconds >= 30) {
                seconds = seconds >= 44 ? 2 * (5 * units - 180) : 5 * units - 130;
            }

            block.put8(offsetof(SettingsBlock, placed_objects), static_cast<std::uint32_t>(std::min(seconds, 250)));
            block.put8(offsetof(SettingsBlock, placed_object_kind), static_cast<std::uint32_t>((mode & 3) - 1));
            keep_retreat();
        } else {
            block.put8(offsetof(SettingsBlock, placed_objects), 0);
            block.put8(offsetof(SettingsBlock, placed_object_kind), std::to_underlying(PlacedObjects::MINES));
            no_turn_time(3);
        }

        break;
    }

    // The crates' chances, shared with a fourth kind by the rules.
    block.put8(offsetof(SettingsBlock, spawn_keys_in_order), scheme(0x137));
    const std::uint8_t fourth = scheme(0x138);
    block.put8(offsetof(SettingsBlock, crate_other_percent_kept), fourth != 0xFF ? 1 : 0);
    std::int32_t kinds =
        (signed_scheme(0x10) > 0 ? 1 : 0) + (signed_scheme(0x0E) > 0 ? 1 : 0) + (signed_scheme(0x0C) > 0 ? 1 : 0);

    if (fourth != 0xFF) {
        block.put8(offsetof(SettingsBlock, crate_other_percent), fourth);

        if (rules.fourth_crate_kind_shares() && fourth != 0) {
            ++kinds;
            block.put8(offsetof(SettingsBlock, crate_other_percent), static_cast<std::uint32_t>(fourth / kinds));
        }
    }

    const std::int32_t divisor = kinds == 0 ? 1 : kinds;  // only the low byte is set: kinds <= 4
    block.put8(offsetof(SettingsBlock, crate_weapon_percent),
               static_cast<std::uint32_t>(signed_scheme(0x0C) / divisor));
    block.put8(offsetof(SettingsBlock, crate_health_percent),
               static_cast<std::uint32_t>(signed_scheme(0x0E) / divisor));
    block.put8(offsetof(SettingsBlock, crate_utility_percent),
               static_cast<std::uint32_t>(signed_scheme(0x10) / divisor));
    block.put8(offsetof(SettingsBlock, crate_health), scheme(0x0F));
    block.put8(offsetof(SettingsBlock, super_weapons_available), scheme(0x23));

    // Sudden death.
    switch (signed_scheme(0x0A)) {
    case 1:
        block.put8(offsetof(SettingsBlock, no_team_draw_after_delay), 0);
        block.put16(offsetof(SettingsBlock, sudden_death_health_drop), scheme(0x13C));
        block.put8(offsetof(SettingsBlock, sudden_death_ends_round), 1);
        break;
    case 2:
        block.put8(offsetof(SettingsBlock, no_team_draw_after_delay), 0);
        block.put16(offsetof(SettingsBlock, sudden_death_health_drop), 0xFFFF);
        block.put8(offsetof(SettingsBlock, sudden_death_ends_round), 0);
        break;
    default:
        block.put8(offsetof(SettingsBlock, no_team_draw_after_delay), signed_scheme(0x0A) != 3 ? 1 : 0);
        block.put16(offsetof(SettingsBlock, sudden_death_health_drop), 0);
        block.put8(offsetof(SettingsBlock, sudden_death_ends_round), 0);
        break;
    }

    const std::uint8_t rise = scheme(0x0B);
    block.put8(offsetof(SettingsBlock, water_rise_per_turn),
               5U * static_cast<std::uint8_t>(rise * rise));  // byte multiplies that wrap
    block.put8(offsetof(SettingsBlock, drop_excludes_super_sheep), scheme(0x1B));
    block.put8(offsetof(SettingsBlock, withholds_super_sheep), scheme(0x1A));
    block.put8(offsetof(SettingsBlock, particle_event_variant), scheme(0x19));
    block.put8(offsetof(SettingsBlock, score_spending_blocked), scheme(0x1C));
    block.put8(offsetof(SettingsBlock, worm_select_until_sudden_death), scheme(0x13B));
    const MatchRequest& request = expansion.request();
    block.put8(offsetof(SettingsBlock, hit_particles),
               scheme(0x135) == 0xFF ? 25U * request.blood_default : scheme(0x135));
    block.put8(offsetof(SettingsBlock, worm_push_percent),
               scheme(0x134) == 0xFF ? 20U * request.rope_knock_default : scheme(0x134));
    block.put8(offsetof(SettingsBlock, fall_damage_shown_whole), 1);
    block.put8(offsetof(SettingsBlock, indestructible_terrain), scheme(0x1D));
    block.put8(offsetof(SettingsBlock, ready_seconds), scheme(0x00));
    block.put8(offsetof(SettingsBlock, rounds_to_win), scheme(0x18));
    block.put8(offsetof(SettingsBlock, undefined_weapons_cleared), scheme(0x08));
}

}  // namespace

std::expected<void, SetupStop> expand_scheme(const MatchRequest& request, PreMatch& match) {
    {
        BlockBytes block(match.settings);
        block.put8(offsetof(SettingsBlock, early_emulation), 0);
        block.put8(offsetof(SettingsBlock, version_from_scheme), 0);
    }

    // The emulation may change the logic version the strengths follow.
    {
        Expansion classify(request, match);
        classify_emulation(classify, match);
        classify_pixel_bug(classify, match);
    }

    apply_team_weapons(match.scheme, Rules{match.settings.logic_version});
    Expansion expansion(request, match);
    const expansion::Runs& runs = expansion::runs();
    BlockBytes& block = expansion.block();
    expansion.apply(runs.opening);

    if (expansion.scheme(0x1E) != 0) {
        expansion.apply(runs.upgraded_grenade_1);
    }

    expansion.apply(runs.before_logic_split);
    block.put16(weapon_parameter(0x03C),
                static_cast<std::uint8_t>(pre_split_strength(expansion, expansion.scheme(0x35))));
    block.put8(weapon_parameter(0x03E), 0);

    if (!expansion.rules().strength_bytes_unset()) {
        const auto full = expansion.strength(Tier::A, expansion.scheme(0x35), 100);
        const auto tenth = expansion.strength(Tier::A, expansion.scheme(0x35), 10);
        block.put8(weapon_parameter(0x03D), static_cast<std::uint32_t>(full));
        block.put8(weapon_parameter(0x03E), static_cast<std::uint32_t>(tenth));
    }

    expansion.apply(runs.after_logic_split);
    block.put8(weapon_parameter(0x047),
               static_cast<std::uint32_t>(pre_split_strength(expansion, expansion.scheme(0x35))));
    expansion.apply(runs.after_second_split);

    if (expansion.scheme(0x1E) != 0) {
        expansion.apply(runs.upgraded_grenade_2);
    }

    expansion.apply(runs.before_upgraded_banana);

    if (expansion.scheme(0x20) != 0) {
        expansion.apply(runs.upgraded_banana);
    }

    expansion.apply(runs.before_upgraded_shotgun);

    if (expansion.scheme(0x1F) != 0) {
        expansion.apply(runs.upgraded_shotgun);
    }

    expansion.apply(runs.before_drop_word);
    // The byte is read signed.
    block.put16(offsetof(SettingsBlock, girder_reach),
                static_cast<std::uint32_t>(200 * (static_cast<std::int8_t>(expansion.scheme(0x81)) + 1)));
    expansion.apply(runs.before_strength_switch);

    // Scheme byte 0x85.
    std::uint32_t tier_byte = 0xFF;
    std::uint32_t base = 110;
    std::uint32_t flag = 1;

    switch (expansion.scheme(0x85)) {
    case 0:
        tier_byte = 0;
        base = 70;
        flag = 2;
        break;
    case 1:
        tier_byte = 1;
        base = 80;
        flag = 2;
        break;
    case 2:
        tier_byte = 1;
        base = 90;
        break;
    case 3:
        tier_byte = 3;
        base = 100;
        break;
    default:
        break;
    }

    block.put8(weapon_parameter(0x116), tier_byte);
    block.put8(weapon_parameter(0x117), base);
    block.put8(weapon_parameter(0x118), expansion.scheme(0x136) != 0 ? 0 : flag);
    expansion.apply(runs.before_strength_clamp);
    // Scheme byte 0xAD, at most 2 (compared signed).
    const auto clamped =
        static_cast<std::uint8_t>(std::min<std::int8_t>(static_cast<std::int8_t>(expansion.scheme(0xAD)), 2));
    block.put8(weapon_parameter(0x12A), static_cast<std::uint32_t>(expansion.strength(Tier::A, clamped, 100)));
    expansion.apply(runs.before_upgraded_longbow);

    if (expansion.scheme(0x21) != 0) {
        expansion.apply(runs.upgraded_longbow);
    }

    expansion.apply(runs.before_fuse_minimum);
    // Scheme byte 0xC1 less 5 by the rules, 30 before them or when the byte
    // is under 5.
    const std::uint8_t fuse = expansion.scheme(0xC1);
    block.put8(weapon_parameter(0x164), !expansion.rules().fuse_minimum_from_scheme() || fuse < 5 ? 30U : fuse - 5U);
    expansion.apply(runs.closing);

    if (expansion.outside()) {
        return std::unexpected(STRENGTH_OUTSIDE);
    }

    expand_rules(expansion);
    apply_compat_overrides(match);
    return {};
}

}  // namespace wh::sim::setup
