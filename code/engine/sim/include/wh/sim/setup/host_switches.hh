// SPDX-License-Identifier: GPL-3.0-or-later
// What the machine setting a match up decides, which neither the scheme nor
// a replay's header says. Each either equals WA.exe's default on every peer
// or reaches no hashed byte; checks inside WA.exe settle which
// (docs/design/setup.md, 4.5).
#pragma once

#include <cstdint>
#include <optional>

namespace wh::sim::setup {

struct HostSwitches {
    // /rwemu= (a 64-bit value): read by the scheme's expansion in playback
    // only (gated). Also the registry option RubberWorm's emulation, which
    // the engine's options write at start-up with default 1: 1 is what /play
    // has on a default install.
    std::uint64_t rubberworm_emulation = 1;
    // /pxbugemu=: read in playback only (gated).
    std::int32_t px_bug_emulation = 0;
    // The match was set up through WormNET: the match's teams and scheme
    // setup then copies a byte of each player slot into its roster record.
    bool from_wormnet = false;
    // The match is drawn, as under /play and on every peer.
    bool has_display = true;
    // The match runs over a network, which gives it an event sink. /play
    // never has one, so the recordings (.wasim) do not carry it.
    bool network = false;
    // In playback, whether the recording says its match ran over a network.
    // WORMHEAD's own say it, WA.exe's don't.
    std::optional<bool> recorded_over_network{};

    friend bool operator==(const HostSwitches&, const HostSwitches&) = default;
};

}  // namespace wh::sim::setup
