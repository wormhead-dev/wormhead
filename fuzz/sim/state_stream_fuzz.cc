// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::sim's state stream. Each input is a scheme choice
// and a pair of records: the first byte picks the logic version and the two
// scheme switches the reader follows, the next three say where the hashed
// record ends, and the rest are the records. A pair that reads writes a
// stream that reads again; when every entity found its place in the world's
// lists, it also writes the same bytes again: the reader skips alignment
// padding, so the first write is the canonical form.
#include <wh/sim/state/state_stream.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <utility>
#include <variant>

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

// Around the versions the layout changes at.
constexpr std::array<std::int32_t, 16> VERSIONS{wh::sim::FIRST_STREAM_VERSION - 1,
                                                wh::sim::FIRST_STREAM_VERSION,
                                                29,
                                                30,
                                                40,
                                                41,
                                                51,
                                                52,
                                                wh::sim::BIG_REGISTRY_VERSION - 1,
                                                wh::sim::BIG_REGISTRY_VERSION,
                                                400,
                                                wh::sim::FRAME_TIME_SCALE_VERSION - 1,
                                                wh::sim::FRAME_TIME_SCALE_VERSION,
                                                503,
                                                0x7FFF,
                                                -1};

// Whether every entity is in the world's list and in its layer's. Like WA.exe's
// reload, the reader leaves an entity out of a list whose slot another took
// first; the stream written then saves it as -1, and the next read appends it,
// so only such a state writes the same bytes again.
bool every_entity_listed(const wh::sim::MatchState& state) {
    for (const auto& node : state.objects) {
        const bool listed = std::visit(
            [&](const auto& object) {
                if constexpr (requires { object.entity.block.layer; }) {
                    const auto layer = std::to_underlying(object.entity.block.layer);
                    return state.world.entities.index_of(node.id).has_value() && layer < state.world.layers.size() &&
                           state.world.layers[layer].index_of(node.id).has_value();
                } else {
                    return true;
                }
            },
            node.kind);

        if (!listed) {
            return false;
        }
    }

    return true;
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    constexpr std::size_t HEADER = 4;

    if (size < HEADER) {
        return 0;
    }

    wh::sim::Settings settings;
    settings.logic_version = VERSIONS[data[0] % VERSIONS.size()];
    settings.weapon_drop_flags_hidden = (data[0] & 0x08) != 0;
    settings.tracked_objects = (data[0] & 0x10) != 0;
    const std::size_t split = (static_cast<std::size_t>(data[1]) | static_cast<std::size_t>(data[2]) << 8 |
                               static_cast<std::size_t>(data[3]) << 16) %
                              (size - HEADER + 1);
    const std::uint8_t* const records = data + HEADER;
    const wh::sim::StateImage image{.hashed = {records, records + split},
                                    .unhashed = {records + split, data + size},
                                    .simultaneous_turns = std::nullopt};

    const auto state = wh::sim::read_state(image, settings);
    if (!state) {
        return 0;
    }

    const wh::sim::StateImage written = wh::sim::write_state(*state);
    const auto again = wh::sim::read_state(written, settings);
    require(again.has_value());

    if (every_entity_listed(*state)) {
        require(wh::sim::write_state(*again) == written);
    }

    return 0;
}
