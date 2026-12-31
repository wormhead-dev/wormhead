// SPDX-License-Identifier: GPL-3.0-or-later
// The match state as WA.exe's state stream: the two records
// the start state's writer writes at the start of a match and at every
// sync point. The hashed record is what the sync checksum hashes; the unhashed
// one carries the rest of what the instant replay needs. Both use the layout
// of logic version first_stream_version and later. write_state writes the
// bytes WA.exe writes for the same state, and read_state reads them back the
// way the reload does, so a match can be taken over from WA.exe at any step
// and compared with it byte for byte.
#pragma once

#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace wh::sim {

struct StateImage {
    std::vector<std::uint8_t> hashed;    // record 0
    std::vector<std::uint8_t> unhashed;  // record 1
    // What WORMHEAD's own turn rules keep, saved alongside the two records,
    // outside the original game's stream.
    std::optional<SimultaneousTurnState> simultaneous_turns;
    ImmediateShots immediate_shots{};
    RoundGate round_gate{};
    std::uint32_t scheduled_rises = 0;
    // Each object's own random numbers, in the order the records hold the
    // objects; none for a match that doesn't wait between its rounds.
    std::vector<std::optional<std::uint32_t>> object_random{};

    friend bool operator==(const StateImage&, const StateImage&) = default;
};

enum class StateError {
    UNSUPPORTED_VERSION,  // a logic version older than first_stream_version
    TRUNCATED,           // a record ends before its data
    TRAILING_BYTES,       // a record goes on after its data
    BAD_MARKER,           // a byte with a fixed value has another
    UNSUPPORTED_KIND,     // an object whose kind wh-sim does not have yet
    BAD_LAYER,            // an entity in a world list that does not exist
    BAD_INDEX,            // an entity's saved index is past any real list
    BAD_ARC,              // a projectile's planned arc is longer than WA.exe keeps
    TOO_DEEP,             // objects nested deeper than WA.exe's tree ever goes
};

struct StateLoadError {
    StateError error{};
    std::size_t position = 0;  // where in the hashed record it was found
    KindTag kind_tag{};        // the kind, for UNSUPPORTED_KIND
};

// Where a value landed in the stream, for reports that name what differs.
struct StateSpan {
    std::size_t offset = 0;
    std::size_t size = 0;
    bool hashed = true;  // which record
    std::string what;    // the value: "worm block", "frame block", ...
    std::string object;  // its object: "worm 1.2", "team 1", "match", ...
};

using StateLayout = std::vector<StateSpan>;

// The stream for `state`; with a layout, also where every value landed.
[[nodiscard]] StateImage write_state(const MatchState& state, StateLayout* layout = nullptr);

[[nodiscard]] std::expected<MatchState, StateLoadError> read_state(const StateImage& image, const Settings& settings);

}  // namespace wh::sim
