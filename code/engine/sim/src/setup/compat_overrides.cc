// SPDX-License-Identifier: GPL-3.0-or-later
// The logic version's compatibility overrides on the settings block: what
// the version, the emulation bucket and the scheme's extended options change
// before the match starts.
#include <setup/block_bytes.hh>
#include <setup/scheme_tables_data.hh>

#include <wh/ids/version_mode.hh>
#include <wh/sim/setup/scheme_expansion.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::sim::setup {

namespace {

// What the logic version changes in the rules.
void apply_version_mode(BlockBytes& block, ids::VersionMode mode) {
    using enum ids::VersionMode;
    const auto add8 = [&](std::size_t offset, std::uint32_t value) { block.put8(offset, block.u8(offset) + value); };
    const auto add32 = [&](std::size_t offset, std::uint32_t value) { block.put32(offset, block.u32(offset) + value); };

    switch (mode) {
    case ROPE_PUSH_BATTY_ROPE_3:
    case ROPE_PUSH_BATTY_ROPE_5:
    case ROPE_PUSH_BATTY_ROPE_6:
    case ROPE_PUSH_BATTY_ROPE_7:
    case ROPE_PUSH_BATTY_ROPE_8:
    case ROPE_PUSH_BATTY_ROPE_9:
        block.put8(offsetof(SettingsBlock, worm_push_percent), 100);
        [[fallthrough]];
    case BATTY_ROPE_1:
    case BATTY_ROPE_2:
        block.put8(offsetof(SettingsBlock, control_rules), ids::batty_rope(mode));
        return;
    case ONE_AND_A_HALF_SPEED:
        block.put32(offsetof(SettingsBlock, frame_time_scale), 0x18000);
        return;
    case PHASING_2:
        block.put8(offsetof(SettingsBlock, friendly_phasing), 2);
        block.put8(offsetof(SettingsBlock, enemy_phasing), 2);
        block.put8(offsetof(SettingsBlock, worm_choice_keeps_wait), 1);
        return;
    case PHASING_1:
        block.put8(offsetof(SettingsBlock, friendly_phasing), 1);
        block.put8(offsetof(SettingsBlock, enemy_phasing), 1);
        block.put8(offsetof(SettingsBlock, worm_choice_keeps_wait), 1);
        return;
    case ENEMY_PHASING_3:
        block.put8(offsetof(SettingsBlock, enemy_phasing), 3);
        block.put8(offsetof(SettingsBlock, worm_choice_keeps_wait), 1);
        return;
    case RUBBERWORM_FASTER_ROPE_6:
    case RUBBERWORM_FASTER_ROPE_7:
    case RUBBERWORM_FASTER_ROPE_8:
    case RUBBERWORM_FASTER_ROPE_9:
        add8(offsetof(SettingsBlock, girder_cursor_kept_close), 1);
        [[fallthrough]];
    case RUBBERWORM_FASTER_ROPE:
        add32(offsetof(SettingsBlock, max_speed), 0xFFC00000);
        [[fallthrough]];
    case RUBBERWORM_FASTER:
        add8(offsetof(SettingsBlock, girder_cursor_kept_close), 0xFF);
        // 64.0 in 16.16.
        add32(offsetof(SettingsBlock, max_speed), 0x400000);
        add32(offsetof(SettingsBlock, max_rope_speed), 0x200000);
        add32(offsetof(SettingsBlock, jet_pack_speed_limit), 0x50000);
        block.put8(offsetof(SettingsBlock, aim_wraps), 1);
        block.put8(offsetof(SettingsBlock, charge_falls_back), 1);
        [[fallthrough]];
    case RUBBERWORM_SLOWER:
        add32(offsetof(SettingsBlock, max_speed), 0xFFE00000);
        add32(offsetof(SettingsBlock, max_rope_speed), 0xFFF00000);
        [[fallthrough]];
    case RUBBERWORM_BATTY_ROPE:
        add8(offsetof(SettingsBlock, super_weapons), 1);
        block.put8(offsetof(SettingsBlock, control_rules), ids::batty_rope(mode));
        block.put8(offsetof(SettingsBlock, impact_slide_threshold), 0xFF);
        [[fallthrough]];
    case RUBBERWORM:
        add8(offsetof(SettingsBlock, girder_cursor_kept_close), 1);
        add8(offsetof(SettingsBlock, super_weapons), 1);
        block.put8(offsetof(SettingsBlock, worm_push_percent), 100);
        block.put8(offsetof(SettingsBlock, impact_on_floor), 1);
        block.put8(offsetof(SettingsBlock, skim_policy), std::to_underlying(SkimPolicy::KEEPS_GOING));
        block.put8(offsetof(SettingsBlock, hit_refreshes_fall_damage), 1);
        block.put8(offsetof(SettingsBlock, walk_pause), 1);
        block.put8(offsetof(SettingsBlock, rope_aim_unlimited), 1);
        block.put8(offsetof(SettingsBlock, worm_choice_keeps_wait), 1);
        return;
    default:
        return;
    }
}

// Scheme byte 0x11F, a wind or speed setting in one of two encodings.
void apply_encoded_setting(BlockBytes& block, std::uint8_t encoded, std::int32_t bucket) {
    if ((encoded & 0x80) != 0 && bucket != 9) {
        const auto units = static_cast<std::int8_t>((encoded & 0x20) != 0 ? encoded | 0xE0 : encoded & 0x1F);
        const bool large = (encoded & 0x40) != 0;
        block.put8(offsetof(SettingsBlock, wind_delivery),
                   std::to_underlying(large ? WindDelivery::RADIAL_BY_DISTANCE : WindDelivery::RADIAL));
        block.put32(offsetof(SettingsBlock, field_gravity),
                    static_cast<std::uint32_t>(large ? units * 0xC0000 : units * 0x2000));
        const std::uint8_t mask = bucket >= 3 ? 0x20 : 0x01;
        block.put8(offsetof(SettingsBlock, centre_pushes), (encoded & mask) != 0 ? 1 : 0);
        return;
    }

    const auto units = static_cast<std::int8_t>((encoded & 0x40) != 0 ? static_cast<std::uint8_t>((encoded | 0x80) + 1)
                                                                      : encoded & 0x3F);
    block.put8(offsetof(SettingsBlock, wind_delivery), std::to_underlying(WindDelivery::PLAIN));
    block.put32(offsetof(SettingsBlock, field_gravity),
                static_cast<std::uint32_t>((units * 0x4000 + (units >= 0 ? 1 : -1)) / 3));
}

// A fixed-point value from a byte: the byte times 65793, rounded up for the buckets
// outside 3..13, shifted down by 8.
std::uint32_t scaled_byte(std::uint8_t value, std::int32_t bucket) {
    const std::int32_t round = static_cast<std::uint32_t>(bucket - 3) >= 11 ? 1 : 0;
    return static_cast<std::uint32_t>((value * 0x10101 + round) >> 8);
}

// The overrides the emulation bucket takes from the scheme's RubberWorm
// bytes, the newer buckets taking the older ones' too.
void apply_bucket_overrides(BlockBytes& block, const SchemeBytes& scheme) {
    const std::int32_t bucket = block.s8(offsetof(SettingsBlock, emulation_bucket));
    bool overridden = block.u8(offsetof(SettingsBlock, version_from_scheme)) != 0;
    const std::uint8_t object_flags = scheme[0xEB];
    const std::uint8_t rule_flags = scheme[0x10B];
    const auto set = [&](std::size_t offset, std::uint32_t value) {
        overridden = true;
        block.put8(offset, value);
    };
    // Each bucket starts at its own step and takes every later one.
    int step = 0;

    if (bucket >= 24 && bucket <= 34) {
        step = 1;
    } else if (bucket == 23) {
        step = 2;
    } else if (bucket == 22) {
        step = 3;
    } else if (bucket >= 19 && bucket <= 21) {
        step = 4;
    } else if (bucket >= 17 && bucket <= 18) {
        step = 5;
    } else if (bucket >= 15 && bucket <= 16) {
        step = 6;
    } else if (bucket >= 13 && bucket <= 14) {
        step = 7;
    } else if (bucket == 1 || bucket == 2 || (bucket >= 9 && bucket <= 12)) {
        step = 8;
    } else if (bucket == 8) {
        step = 9;
    } else if (bucket == 7) {
        step = 10;
    } else if (bucket == 6) {
        step = 11;
    } else if (bucket == 4 || bucket == 5) {
        step = 12;
    } else if (bucket == 3) {
        step = 13;
    } else {
        return;
    }

    if (step <= 1 && scheme[0xDF] != 0) {
        set(offsetof(SettingsBlock, worm_push_percent), scheme[0xDF]);
    }

    if (step <= 2 && (scheme[0x10F] & 1) != 0) {
        set(offsetof(SettingsBlock, worm_select_after_moving), 1);
    }

    if (step <= 3 && static_cast<std::uint32_t>(bucket - 25) >= 2 && (rule_flags & 0x80) != 0) {
        set(offsetof(SettingsBlock, long_fuses), 1);
    }

    if (step <= 4) {
        if (scheme[0xE3] != 0) {
            overridden = true;
            block.put32(offsetof(SettingsBlock, max_rope_speed),
                        scheme[0xE3] == 0xFF ? 0 : static_cast<std::uint32_t>(scheme[0xE3]) << 16);
        }

        if ((object_flags & 8) != 0) {
            set(offsetof(SettingsBlock, world_weapons_kept), 1);
        }

        if ((object_flags & 4) != 0) {
            set(offsetof(SettingsBlock, charge_falls_back), 1);
        }

        if ((object_flags & 2) != 0) {
            set(offsetof(SettingsBlock, aim_wraps), 1);
        }

        if ((object_flags & 1) != 0) {
            set(offsetof(SettingsBlock, anti_lock_aim), 1);
        }
    }

    if (step <= 5 && (rule_flags & 0x40) != 0) {
        set(offsetof(SettingsBlock, weapons_kept), 1);
    }

    if (step <= 6 && (rule_flags & 0x20) != 0) {
        set(offsetof(SettingsBlock, explosions_push_projectiles), 1);
    }

    if (step <= 7) {
        if (scheme[0xEF] != 0) {
            overridden = true;
            block.put32(offsetof(SettingsBlock, max_fires), 100U * scheme[0xEF]);
        }

        if ((object_flags & 0x10) != 0) {
            auto selector = static_cast<std::uint8_t>(object_flags >> 5);

            if (bucket < 16) {
                selector = 0;
            } else if (bucket < 18) {
                selector &= 1;
            } else if (bucket < 21) {
                selector &= 3;

                if (selector > 2) {
                    selector = 0;
                }
            }

            set(offsetof(SettingsBlock, round_rules), selector + 1U);
        }
    }

    if (step <= 8 && scheme[0x11F] != 0) {
        overridden = true;
        apply_encoded_setting(block, scheme[0x11F], bucket);
    }

    if (step <= 9 && (rule_flags & 0x10) != 0) {
        set(offsetof(SettingsBlock, periodic_weapon_drops), 1);
    }

    if (step <= 10 && scheme[0x123] != 0) {
        overridden = true;
        block.put32(offsetof(SettingsBlock, bounce), scaled_byte(scheme[0x123], bucket));
    }

    if (step <= 11) {
        if (scheme[0x113] != 0) {
            overridden = true;
            block.put32(offsetof(SettingsBlock, air_drag), (static_cast<std::uint32_t>(scheme[0x113]) << 16) / 1530);
            block.put8(offsetof(SettingsBlock, air_drag_on_worms), scheme[0x113] & 1U);
        }

        if (scheme[0x117] != 0) {
            overridden = true;
            block.put32(offsetof(SettingsBlock, wind_push), scaled_byte(scheme[0x117], bucket));
            block.put8(offsetof(SettingsBlock, wind_push_on_worms), scheme[0x117] & 1U);
        }

        if (scheme[0x11B] != 0) {
            set(offsetof(SettingsBlock, capture_idle_position), 1);
        }
    }

    if (step <= 12) {
        if (scheme[0xFB] != 0) {
            overridden = true;
            block.put16(offsetof(SettingsBlock, crate_limit), scheme[0xFB]);
        }

        if (scheme[0x107] != 0) {
            overridden = true;
            block.put8(offsetof(SettingsBlock, friction_percent), scheme[0x107]);
            block.put32(offsetof(SettingsBlock, entity_friction),
                        (static_cast<std::uint32_t>(scheme[0x107]) << 16) / 100);
            block.put8(offsetof(SettingsBlock, friction_from_percent), 1);
        }

        if (scheme[0xFF] != 0) {
            set(offsetof(SettingsBlock, drops_after_shot), scheme[0xFF]);
        }
    }

    if ((rule_flags & 1) != 0) {
        set(offsetof(SettingsBlock, shots_keep_turn), 1);
    }

    if ((rule_flags & 2) != 0) {
        set(offsetof(SettingsBlock, hurt_keeps_turn), 1);
    }

    if ((rule_flags & 4) != 0) {
        set(offsetof(SettingsBlock, timer_waits_for_worm), 0);
    }

    if ((rule_flags & 8) != 0) {
        set(weapon_parameter(0x118), 0);
    }

    if (block.u8(offsetof(SettingsBlock, early_emulation)) != 0) {
        block.put8(offsetof(SettingsBlock, wind_delivery), std::to_underlying(WindDelivery::NONE));
    } else if (bucket == 9 || bucket == 25) {
        block.put32(offsetof(SettingsBlock, bounce), 0);
    }

    if (!overridden) {
        block.put8(offsetof(SettingsBlock, emulation_bucket), 0);
        block.put8(offsetof(SettingsBlock, early_emulation), 0);
    }
}

// The round rules scheme byte 0x16D's selector picks.
void apply_round_rules(BlockBytes& block) {
    const std::uint8_t selector = block.u8(offsetof(SettingsBlock, round_rules));
    if (selector == 0) {
        return;
    }

    // Rules 3 to 5 set seven weapon parameters, four bytes apart, and two more.
    constexpr std::size_t FIRST_SET = 0x148;
    constexpr std::size_t SET_STRIDE = 4;
    const auto set_rules = [&](const std::array<std::uint8_t, 7>& values) {
        for (std::size_t index = 0; index < values.size(); ++index) {
            block.put8(weapon_parameter(FIRST_SET + SET_STRIDE * index), values[index]);
        }

        block.put8(weapon_parameter(0x165), 5);
        block.put8(weapon_parameter(0x169), 0);
    };

    switch (selector) {
    case 2:
        block.put8(weapon_parameter(0x14C), 15);
        block.put8(weapon_parameter(0x150), 10);
        block.put8(weapon_parameter(0x165), 10);
        block.put8(weapon_parameter(0x169), 0);
        return;
    case 3:
        set_rules({25, 15, 5, 0, 20, 20, 10});
        return;
    case 4:
        set_rules({25, 25, 0, 5, 20, 10, 10});
        return;
    case 5:
        set_rules({25, 15, 5, 5, 25, 10, 10});
        return;
    default:
        block.put8(weapon_parameter(0x150), 10);
        block.put8(weapon_parameter(0x165), 12);
        return;
    }
}

}  // namespace

void apply_compat_overrides(PreMatch& match) {
    BlockBytes block(match.settings);
    const SchemeBytes& scheme = match.scheme;
    const std::int32_t logic = block.s32(offsetof(SettingsBlock, logic_version));
    const Rules rules{logic};
    const auto byte_or_default = [&](std::size_t offset, bool otherwise) {
        return scheme[offset] == 0x80 ? (otherwise ? 1U : 0U) : scheme[offset];
    };

    // The extended options.
    block.put8(offsetof(SettingsBlock, teams_stock_alliance),
               !rules.alliance_rows_not_afresh() ? 0xFFU : (!rules.first_team_adds_ammunition() ? 1U : 0U));
    block.put8(offsetof(SettingsBlock, name_hiding), 0);
    block.put8(offsetof(SettingsBlock, girders_overlap), 0);
    block.put32(offsetof(SettingsBlock, max_mines), rules.many_mines_kept() ? 250 : 24);
    block.put16(offsetof(SettingsBlock, crate_limit), scheme_u16(scheme, 0x139));

    for (std::size_t byte = 0; byte < 4; ++byte) {
        block.put8(offsetof(SettingsBlock, friendly_phasing) + byte, scheme[0x13D + byte]);
    }

    block.put8(offsetof(SettingsBlock, charge_falls_back), scheme[0x141]);
    block.put8(offsetof(SettingsBlock, worm_choice_keeps_wait), scheme[0x142]);
    block.put8(offsetof(SettingsBlock, worm_select_after_moving), scheme[0x143]);
    block.put8(offsetof(SettingsBlock, control_rules), scheme[0x144] != 0 ? (rules.control_rules_10() ? 10U : 9U) : 0U);

    for (std::size_t byte = 0; byte < 4; ++byte) {
        block.put8(offsetof(SettingsBlock, super_weapons) + byte, scheme[0x145 + byte]);
    }

    block.put8(offsetof(SettingsBlock, hit_refreshes_fall_damage), scheme[0x149]);
    block.put8(offsetof(SettingsBlock, explosions_push_projectiles),
               byte_or_default(0x14A, rules.explosions_push_projectiles_by_default()));
    block.put8(offsetof(SettingsBlock, hidden_crates), byte_or_default(0x14B, rules.hidden_crates_by_default()));
    block.put8(offsetof(SettingsBlock, late_mine_fuse), byte_or_default(0x14C, rules.hidden_crates_by_default()));
    block.put8(offsetof(SettingsBlock, world_weapons_kept), scheme[0x150]);
    block.put8(offsetof(SettingsBlock, round_time_exact), scheme[0x18A]);
    block.put8(offsetof(SettingsBlock, retreat_on_timeout), scheme[0x18B]);
    block.put8(offsetof(SettingsBlock, cure_scope), scheme[0x18C]);
    block.put8(offsetof(SettingsBlock, weapon_options), scheme[0x18E]);
    block.put8(offsetof(SettingsBlock, drill_push_carries_speed),
               byte_or_default(0x151, rules.drill_push_carries_speed_by_default()));
    block.put8(offsetof(SettingsBlock, girder_cursor_kept_close), scheme[0x152]);
    block.put32(offsetof(SettingsBlock, fire_turn_cooling),
                static_cast<std::uint32_t>(scheme_u16(scheme, 0x153) >> (rules.fire_cooling_whole() ? 0 : 1)));
    block.put8(offsetof(SettingsBlock, fire_burn_cooling), scheme[0x155]);
    block.put32(offsetof(SettingsBlock, max_fires), scheme_u16(scheme, 0x156));
    block.put8(offsetof(SettingsBlock, wind_bias), scheme[0x12B]);
    block.put32(offsetof(SettingsBlock, gravity), scheme_u32(scheme, 0x12C));
    block.put8(offsetof(SettingsBlock, utilities_stack), scheme[0x18F]);
    block.put8(offsetof(SettingsBlock, instant_utilities), scheme[0x190]);
    block.put8(offsetof(SettingsBlock, utility_turn_limit), scheme[0x191]);
    block.put32(offsetof(SettingsBlock, max_speed), scheme_u32(scheme, 0x158));
    block.put32(offsetof(SettingsBlock, max_rope_speed), scheme_u32(scheme, 0x15C));
    block.put32(offsetof(SettingsBlock, jet_pack_speed_limit), scheme_u32(scheme, 0x160));
    block.put32(offsetof(SettingsBlock, frame_time_scale), scheme_u32(scheme, 0x164));
    block.put8(offsetof(SettingsBlock, rope_aim_unlimited),
               byte_or_default(0x168, !rules.rope_aim_limited_by_default()));
    block.put8(offsetof(SettingsBlock, drops_past_shot_limit),
               byte_or_default(0x169, !rules.drops_kept_to_shot_limit_by_default()));

    for (std::size_t byte = 0; byte < 6; ++byte) {
        block.put8(offsetof(SettingsBlock, jet_pack_release_stands) + byte, scheme[0x16A + byte]);
    }

    block.put8(offsetof(SettingsBlock, terrain_overlap_phasing),
               byte_or_default(0x189, !rules.terrain_overlap_solid_by_default()));

    if (block.u8(offsetof(SettingsBlock, emulation_bucket)) == 0 && rules.unset_emulation_bucket_newest()) {
        block.put8(offsetof(SettingsBlock, emulation_bucket), 35);
    }

    block.put32(offsetof(SettingsBlock, bounce), scheme_u32(scheme, 0x170));
    block.put32(offsetof(SettingsBlock, air_drag), scheme_u32(scheme, 0x174));
    block.put8(offsetof(SettingsBlock, air_drag_on_worms), scheme[0x178]);
    block.put32(offsetof(SettingsBlock, wind_push), scheme_u32(scheme, 0x179));
    block.put8(offsetof(SettingsBlock, wind_push_on_worms), scheme[0x17D]);
    block.put8(offsetof(SettingsBlock, wind_delivery), scheme[0x17E]);
    block.put32(offsetof(SettingsBlock, field_gravity), scheme_u32(scheme, 0x17F));

    for (std::size_t byte = 0; byte < 4; ++byte) {
        block.put8(offsetof(SettingsBlock, drops_after_shot) + byte, scheme[0x183 + byte]);
    }

    block.put8(offsetof(SettingsBlock, long_fuses), scheme[0x187]);
    block.put8(offsetof(SettingsBlock, anti_lock_aim), scheme[0x188]);
    block.put8(offsetof(SettingsBlock, round_rules), scheme[0x18D]);

    apply_version_mode(block, ids::version_mode(logic));

    apply_bucket_overrides(block, scheme);

    // With SettingsBlock::drops_after_shot set, SettingsBlock::hud_lowered is
    // set too.
    if (block.u8(offsetof(SettingsBlock, drops_after_shot)) != 0) {
        block.put8(offsetof(SettingsBlock, hud_lowered), 1);
    }

    apply_round_rules(block);
    // A loop over the roster when SettingsBlock::name_hiding is 2 or more,
    // which the store of 0 above never lets run.
}

}  // namespace wh::sim::setup
