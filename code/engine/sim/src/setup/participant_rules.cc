// SPDX-License-Identifier: GPL-3.0-or-later
// The first of participant_rules.hh's two functions; the second,
// classify_participants, is in participant_traits.cc.
#include <wh/sim/setup/participant_rules.hh>

#include <wh/sim/setup/version_compat_flags.hh>

namespace wh::sim::setup {

// Of its three flags the simulation reads only the last; the other two decide how the landscape's art is drawn
// (version_compat_flags.hh).
void apply_version_compat_flags(const SettingsBlock& settings, MatchSetup& setup) {
    setup.select_worm_super = version_compat_flags(settings).select_worm_super ? 1 : 0;
}

}  // namespace wh::sim::setup
