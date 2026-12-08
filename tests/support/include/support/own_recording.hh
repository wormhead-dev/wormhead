// SPDX-License-Identifier: GPL-3.0-or-later
// A recording of a match the test plays itself, in the form of the matches
// recorded inside WA.exe (wh::sim::recording): its start, then step by step
// the commands and the digests of the state after the step. It lets a test
// that plays a recording run where the recorded matches are not, as on CI.
// What it shows is that wh-sim agrees with itself; the recorded matches show
// that it agrees with WA.exe.
#pragma once

#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/command.hh>
#include <wh/sim/match.hh>
#include <wh/sim/recording/recording.hh>
#include <wh/sim/state/match_setup.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/scheme.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/setup_fields.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/transient_image.hh>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::testing {

// The state as a recording's snapshot carries it.
inline sim::recording::Snapshot snapshot_of(const sim::MatchState& state) {
    const sim::TransientImage image = sim::transient_of(state);
    return {.image = sim::write_state(state),
            .values = sim::describe(image),
            .cache_entity = image.cache_entity,
            .overlaps = image.overlaps,
            .team_count = static_cast<std::uint32_t>(image.teams.size()),
            .landscape = state.landscape,
            .spawn_keys = state.spawn_keys};
}

// The setup's plain fields as a recording carries them, at their places in
// the run of the match's data they come from.
inline std::vector<std::uint8_t> setup_field_bytes(const sim::MatchSetup& setup) {
    sim::SetupFields fields;
    fields.weapon_rules_version = setup.weapon_rules_version;
    fields.local_player = setup.local_player;
    fields.worm_placement = setup.worm_placement;
    fields.sheep_copy = setup.sheep_copy;
    fields.has_border = setup.has_border ? 1U : 0U;
    fields.water_bottom_percent = setup.water_bottom_percent;
    fields.map_left = setup.map_left.raw();
    fields.map_right = setup.map_right.raw();
    fields.map_top = setup.map_top.raw();
    fields.map_width = setup.map_width;
    fields.map_height = setup.map_height;
    fields.side_limit = setup.side_limit;
    fields.rain_height = setup.rain_height;
    fields.participant_builds_57_to_72 = setup.participant_builds_57_to_72;
    fields.no_checksum_resync = setup.no_checksum_resync;
    fields.checksum_glyph_mode = setup.checksum_glyph_mode;
    fields.loose_worm_order = setup.loose_worm_order;
    fields.standings_weigh_health = setup.standings_weigh_health;
    fields.step_notifies_turn = setup.step_notifies_turn;
    fields.checks_command_sizes = setup.checks_command_sizes;
    fields.withholds_a_sheep = setup.withholds_a_sheep;
    fields.announce_events = setup.announce_events;
    fields.plural_speech = setup.plural_speech;
    fields.mirrored_scatter = setup.mirrored_scatter;
    fields.team_state_rule = setup.team_state_rule;
    fields.cluster_drop_keeps_countdown = setup.cluster_drop_keeps_countdown;
    fields.plain_team_names = setup.plain_team_names;
    fields.message_set = setup.message_set;
    fields.pickups_after_damage = setup.pickups_after_damage;
    fields.participant_below_build_583 = setup.participant_below_build_583;
    fields.snapshot_rule = setup.snapshot_rule;
    fields.snapshot_layout = setup.snapshot_layout;
    fields.select_worm_super = setup.select_worm_super;
    fields.control_rules = setup.control_rules;
    fields.checksum_log_count = setup.checksum_log_count;
    fields.has_display = setup.has_display ? 1U : 0U;
    const auto bytes = std::as_bytes(std::span(&fields, 1));
    std::vector<std::uint8_t> out(bytes.size());
    std::ranges::transform(bytes, out.begin(), [](std::byte byte) { return std::to_integer<std::uint8_t>(byte); });
    return out;
}

// A recording that starts where `start` does, set up from `settings`, with no
// steps yet.
inline sim::recording::Recording recording_from(const sim::MatchState& start, const sim::SettingsBlock& settings,
                                                std::uint32_t start_checksum) {
    sim::recording::Recording recording;
    recording.origin.name = "own";
    const auto block = std::as_bytes(std::span(&settings, 1));
    recording.scheme.resize(block.size());
    std::ranges::transform(block, recording.scheme.begin(),
                           [](std::byte byte) { return std::to_integer<std::uint8_t>(byte); });
    recording.setup_fields = setup_field_bytes(start.setup);
    recording.glyphs = start.setup.glyphs;
    recording.shapes = start.setup.shapes;
    recording.landscape_cuts = start.setup.landscape_cuts;
    recording.target_images = start.setup.target_images;
    recording.arrow_images = start.setup.arrow_images;
    recording.weapons = start.setup.weapons;
    recording.initial = snapshot_of(start);
    for (const sim::NamedValue& value : recording.initial.values) {
        recording.digest_names.push_back(value.first);
    }

    recording.start_checksum = start_checksum;
    return recording;
}

// The step `state` takes with `commands` and `input` added to the recording,
// with the digests of the state after it and the sync point it passed, if
// it passed one.
inline void record_step(sim::recording::Recording& recording, sim::MatchState& state,
                        std::vector<sim::Command> commands, sim::LocalInput input = {}) {
    static_cast<void>(sim::step(state, commands, input));
    const sim::StateImage image = sim::write_state(state);
    sim::recording::Step step{
        .before = std::nullopt,
        .commands = std::move(commands),
        .input = input,
        .hashed = sim::recording::digest(image.hashed),
        .unhashed = sim::recording::digest(image.unhashed),
        .landscape = sim::recording::landscape_digest(state.landscape),
        .transient = sim::recording::transient_digest(sim::transient_of(state), recording.digest_names),
        .sync = std::nullopt,
        .screen = std::nullopt};
    if (sim::took_sync_point(state)) {
        step.sync = sim::recording::SyncPoint{.frame = state.data.frame.frame, .hash = sim::match_checksum(state)};
    }

    recording.steps.push_back(std::move(step));
}

// `frames` steps, in each the frame and, while a team has a worm in play,
// that team's keys: the worm walks to the right for a while, then fires its
// weapon with the fire key held a moment, then walks to the left. The shot
// makes the turn's sync point. As in a match WA.exe records, the machine's
// own command 8 for a sync point comes in the step after it.
inline void record_turns(sim::recording::Recording& recording, sim::MatchState& state, std::size_t frames) {
    constexpr std::size_t PACE = 40;
    constexpr std::size_t HELD = 10;
    constexpr std::int32_t SYNC_CHECKSUM_SIZE = 8;

    for (std::size_t frame = 0; frame < frames; ++frame) {
        std::vector<sim::Command> commands;
        const std::optional<sim::recording::SyncPoint> passed =
            recording.steps.empty() ? std::nullopt : recording.steps.back().sync;
        if (passed) {
            const sim::recording::SyncPoint& sync = *passed;
            commands.push_back(
                sim::Command{.id = sim::MessageId::SYNC_CHECKSUM,
                             .payload = {static_cast<std::int32_t>(sync.frame), static_cast<std::int32_t>(sync.hash)},
                             .size = SYNC_CHECKSUM_SIZE});
        }

        const std::int32_t team = state.transient.active_teams.last_team;
        if (state.transient.active_teams.count > 0 && team > 0) {
            const std::size_t beat = frame % (2 * PACE);
            const sim::MessageId key = beat == PACE          ? sim::MessageId::FIRE
                                       : beat == PACE + HELD ? sim::MessageId::FIRE_RELEASED
                                       : beat < PACE         ? sim::MessageId::WALK_RIGHT
                                                             : sim::MessageId::WALK_LEFT;
            commands.push_back(sim::Command{.id = key, .payload = {team}, .size = 4});
        }

        commands.push_back(sim::Command{.id = sim::MessageId::FRAME});
        record_step(recording, state, std::move(commands));
    }
}

// A recording of `frames` steps of record_turns from `start`.
inline sim::recording::Recording recorded_turns(const sim::MatchState& start, const sim::SettingsBlock& settings,
                                                std::uint32_t start_checksum, std::size_t frames) {
    sim::recording::Recording recording = recording_from(start, settings, start_checksum);
    // A match's state is large: a copy on the stack is too much on Windows.
    const auto state = std::make_unique<sim::MatchState>(start);
    record_turns(recording, *state, frames);
    return recording;
}

}  // namespace wh::testing
