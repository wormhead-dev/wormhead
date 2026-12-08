// SPDX-License-Identifier: GPL-3.0-or-later
// The three flags the match decides from the participants' versions when
// the match world is built. Online, each flag is a vote over the participants whose build is
// below the flag's cut, which the local participant's own record overrides
// when the match plays a recording; offline, a recording's header decides.
#pragma once

#include <wh/sim/state/settings_block.hh>

namespace wh::sim::setup {

struct VersionCompatFlags {
    // The match holds peers older than build 560. Only the
    // landscape's art reads it (the landscape's construction: its empty pixels
    // take colour 0xFB), so wh-sim keeps it nowhere.
    bool peers_below_build_560 = false;
    // With the flag above, in playback, the local participant's
    // build is 560..1130. Only the art reads it.
    bool local_build_560_to_1130 = false;
    // The Select Worm counts among the super weapons
    // (MatchSetup::select_worm_super); only for logic versions below -2.
    bool select_worm_super = false;

    friend bool operator==(const VersionCompatFlags&, const VersionCompatFlags&) = default;
};

// The version flags on a settings block whose playback flag
// (SettingsBlock::plays_recording, which the landscape's load copies to just
// before) says whether a recording is played.
[[nodiscard]] VersionCompatFlags version_compat_flags(const SettingsBlock& settings);

}  // namespace wh::sim::setup
