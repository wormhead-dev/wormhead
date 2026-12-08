// SPDX-License-Identifier: GPL-3.0-or-later
// The match at a setup checkpoint of a recording (docs/design/setup.md,
// 6.2): S3 (`before_tree`) as a BuiltMatch the construction can take, and
// what the tests compare a built match's tree with.
#pragma once

#include <wh/sim/recording/recording.hh>
#include <wh/sim/setup/built_match.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/setup_fields.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace wh::sim::testing {

// A named region of a checkpoint, or none.
inline const recording::NamedBytes* region_of(const recording::Checkpoint& checkpoint, std::string_view name) {
    const auto found = std::ranges::find(checkpoint.regions, name, &recording::NamedBytes::name);
    return found == checkpoint.regions.end() ? nullptr : &*found;
}

// A struct with WA.exe's layout from a region of exactly its size.
template <typename T>
bool copy_region(const recording::Checkpoint& checkpoint, std::string_view name, T& value) {
    const recording::NamedBytes* region = region_of(checkpoint, name);
    if (region == nullptr || region->bytes.size() != sizeof(T)) {
        return false;
    }

    std::memcpy(&value, region->bytes.data(), sizeof(T));
    return true;
}

// The match as WA.exe had it at S3, as the game's manager is built: the
// settings block, the setup's plain fields, the match data's stream regions,
// the world's two blocks, the weapon table, the state outside the stream, the
// landscape and the spawn keys; the game data the recording keeps for S4, which
// the construction does not change. The tree is empty.
inline std::optional<setup::BuiltMatch> match_before_tree(const recording::Recording& match) {
    if (!match.before_tree) {
        return std::nullopt;
    }

    const recording::Checkpoint& checkpoint = *match.before_tree;
    const recording::NamedBytes* settings = region_of(checkpoint, recording::regions::SETTINGS);
    const recording::NamedBytes* fields = region_of(checkpoint, recording::regions::SETUP_FIELDS);
    if (settings == nullptr || settings->bytes.size() != sizeof(SettingsBlock) || fields == nullptr ||
        fields->bytes.size() != sizeof(SetupFields) || !checkpoint.landscape) {
        return std::nullopt;
    }

    setup::BuiltMatch built;
    built.settings = settings_block_of(std::span(settings->bytes).first<sizeof(SettingsBlock)>());
    MatchState& state = built.state;
    state.settings = settings_of(built.settings);
    read_setup_fields(state.setup, fields->bytes);
    state.setup.glyphs = match.glyphs;
    state.setup.shapes = match.shapes;
    state.setup.landscape_cuts = match.landscape_cuts;
    state.setup.target_images = match.target_images;
    state.setup.arrow_images = match.arrow_images;

    if (!copy_region(checkpoint, recording::regions::WEAPON_TABLE, state.setup.weapons) ||
        !copy_region(checkpoint, recording::regions::FRAME_BLOCK, state.data.frame) ||
        !copy_region(checkpoint, recording::regions::HANDLES, state.data.handles) ||
        !copy_region(checkpoint, recording::regions::RANDOM_BLOCK, state.data.random) ||
        !copy_region(checkpoint, recording::regions::TEAM_REGION, state.data.teams) ||
        !copy_region(checkpoint, recording::regions::ALLIANCE_TURNS, state.data.alliance_turns) ||
        !copy_region(checkpoint, recording::regions::WORLD_WIND, state.world.water) ||
        !copy_region(checkpoint, recording::regions::WORLD_SETTLE, state.world.settling)) {
        return std::nullopt;
    }

    state.landscape = *checkpoint.landscape;
    state.spawn_keys = checkpoint.spawn_keys;
    // The transient values by name; the effects' generator is not one wh-sim
    // keeps (match_transient.hh).
    TransientImage image = transient_of(state);
    std::vector<NamedValue> values;
    std::ranges::copy_if(checkpoint.values, std::back_inserter(values),
                         [](const NamedValue& value) { return value.first != "effects random"; });

    if (!assign(image, values).empty()) {
        return std::nullopt;
    }

    apply_transient(state, image);
    return built;
}

// A parity match's S3 (<name>.wasim in WH_RECORDINGS_DIR), for tests that change
// it before building.
inline std::optional<setup::BuiltMatch> parity_match_before_tree(std::string_view name = "bazooka") {
    const auto match = recording::decode(file_bytes(wh::testing::recordings() / (std::string(name) + ".wasim")));
    if (!match) {
        return std::nullopt;
    }

    return match_before_tree(*match);
}

// The tree's shape, depth first: each object's kind tag and keys, with its
// empty child slots, then each world list by the objects' places in that
// walk. Two states with the same shape have the same tree, whatever their
// objects' ids.
inline std::vector<std::string> tree_shape(const MatchState& state) {
    std::vector<std::string> lines;
    std::vector<ObjectId> order;
    const auto walk = [&](const auto& self, ObjectId id, int depth) -> void {
        const auto& node = state.objects.at(id);
        order.push_back(id);
        lines.push_back(std::visit(
            [&](const auto& kind) {
                return std::format("{} tag {} keys ({}, {})", depth, static_cast<int>(kind.KIND_TAG), kind.keys.first,
                                   kind.keys.second);
            },
            node.kind));

        for (std::size_t index = 0; index < node.children.size(); ++index) {
            if (node.children[index] == NO_OBJECT) {
                lines.push_back(std::format("{} empty slot", depth + 1));
            } else {
                self(self, node.children[index], depth + 1);
            }
        }
    };

    if (state.objects.size() != 0) {
        walk(walk, state.objects.root(), 0);
    }

    const auto place_of = [&](ObjectId id) {
        const auto found = std::ranges::find(order, id);
        return found == order.end() ? std::string("-") : std::to_string(found - order.begin());
    };
    const auto list_line = [&](std::string_view name, const SlotList& list) {
        std::string line(name);

        for (std::size_t index = 0; index < list.size(); ++index) {
            line += " " + place_of(list[index]);
        }

        return line;
    };
    lines.push_back(list_line("all entities:", state.world.entities));

    for (std::size_t layer = 0; layer < state.world.layers.size(); ++layer) {
        lines.push_back(list_line(std::format("layer {}:", layer), state.world.layers[layer]));
    }

    return lines;
}

// The first place two records differ, named from the layout of `ours`.
inline std::string first_difference(const StateImage& ours, const StateImage& theirs, const StateLayout& layout) {
    for (const bool hashed : {true, false}) {
        const auto& mine = hashed ? ours.hashed : ours.unhashed;
        const auto& wanted = hashed ? theirs.hashed : theirs.unhashed;
        const auto [at_mine, at_wanted] = std::ranges::mismatch(mine, wanted);

        if (at_mine == mine.end() && at_wanted == wanted.end()) {
            continue;
        }

        const auto offset = static_cast<std::size_t>(at_mine - mine.begin());
        std::string what = "past every value";

        for (const StateSpan& span : layout) {
            if (span.hashed == hashed && offset >= span.offset && offset < span.offset + span.size) {
                what = std::format("{} of {} at +{:#x}", span.what, span.object, offset - span.offset);
            }
        }

        return std::format("record {} differs at {:#x} ({} bytes vs {}): {}", hashed ? 0 : 1, offset, mine.size(),
                           wanted.size(), what);
    }

    return "the records are equal";
}

}  // namespace wh::sim::testing
