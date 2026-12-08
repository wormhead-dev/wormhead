// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's reading of a worm from a wh-sim match: what its
// message-3 handler draws it from, and what the view keeps for it between
// frames that WA.exe keeps in the worm past the stream. Its message PRESENTATION eases the
// values wh-sim writes (Worm::shown) toward their targets: that easing is a
// frontend's, so the view runs it on its own copy, which takes each value the
// match writes.
#pragma once

#include <wh/ids/sound_ids.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/match_view/effects/debris_pool.hh>
#include <wh/renderer/match_view/hud/hud_binding.hh>
#include <wh/renderer/match_view/objects/objects_binding.hh>
#include <wh/renderer/match_view/worms/crosshair.hh>
#include <wh/renderer/match_view/worms/rope_draw.hh>
#include <wh/renderer/match_view/worms/weapon_icon.hh>
#include <wh/renderer/match_view/worms/worm_draw.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/sim/look_ahead.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/worm.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::renderer::match_view {

// What the view keeps for a worm between frames.
struct WormLook {
    // The eased values as the display ticks leave them, and the match's own
    // after the last step: a value that differs from it was written by the step
    // and replaces the view's.
    sim::WormShown shown{};
    sim::WormShown written{};
    // The tags' switch the worm last saw.
    std::int32_t tags_seen = 0;
    // The match's idle count when message PRESENTATION last re-armed the values. WA.exe
    // zeroes the count there; wh-sim does not run message PRESENTATION, so the view counts
    // from where it was.
    std::int32_t idle_from = 0;
    CrosshairLook crosshair{};
    // The crosshair's ramp and shown angle as the last step left them, which
    // the next step keeps before easing them.
    std::int32_t ramp_before = 0;
    std::int32_t angle_before = 0;
    IconBoxState icon_box{};
};

// A worm's look when the view first sees it.
[[nodiscard]] WormLook start_worm_look(const sim::Worm& worm, std::int32_t tags_left_off);

// After each step: the match's writes to the eased values, and what the step
// keeps for the crosshair while the worm aims with a weapon.
void after_worm_step(WormLook& look, const sim::Worm& worm);

// Message PRESENTATION: the three smoothers, the idle re-arm while the worm waits with its
// turn, and the tags' switch. Returns the team's line the idle worm says, if it
// says one; wh-sim's present_worm queues that line, not the view.
std::optional<ids::SpeechCategory> ease_worm(WormLook& look, const sim::Worm& worm, const sim::MatchState& match,
                                             std::int32_t tags_left_off);

// Whether message RENDER draws it: not in state AWAITING_SPAWN, and not hidden (a team
// that is invisible, unseen here and still in the match, unless the worm
// has lost control).
[[nodiscard]] bool worm_drawn(const sim::MatchState& match, const sim::Worm& worm, std::span<const bool> team_seen);

// What a drawn worm adds to the frame's lean: 100 with its turn, else 1, while
// its place as the step left it is left of the view's centre, the same taken
// away otherwise.
[[nodiscard]] std::int32_t worm_lean(const sim::Worm& worm, math::Fixed view_x);

// Where message RENDER draws it: a held worm in state KAMIKAZE nudged a step's part along
// its snapped speed, a targetable one not held a part of a step ahead, any
// other where it is.
[[nodiscard]] sim::EntityBase worm_drawn_at(const sim::Worm& worm, sim::ObjectId id, sim::LookAhead& ahead,
                                            std::int32_t between_steps);

// Its texts as drawn (and the damage).
struct WormStrings {
    std::string name;
    std::string team;
    std::string health;
    std::string damage;
};

[[nodiscard]] WormStrings worm_strings(const sim::Worm& worm);

// What the worm's sprites and tags read (`strings` outlive the scene).
struct WormFrame {
    const sim::SettingsBlock& settings;
    const HudLook& look;
    const LabelSwitches& switches;
    std::int32_t drawn_part = 0;
};

[[nodiscard]] WormScene worm_scene(const sim::MatchState& match, const sim::Worm& worm, const sim::EntityBlock& drawn,
                                   const WormLook& view, const WormStrings& strings, const WormFrame& frame);

[[nodiscard]] CrosshairScene crosshair_scene(const sim::MatchState& match, const sim::Worm& worm,
                                             const sim::EntityBlock& drawn, const HudLook& look,
                                             std::span<const bool> team_seen);

// The icon's box over the worm; nothing while it is hidden, no weapon shows or
// the worm is not active. `icons` are the weapons' small icons by kind.
[[nodiscard]] std::optional<WeaponIconScene> weapon_icon_scene(
    const sim::MatchState& match, const sim::Worm& worm, const sim::EntityBlock& drawn, const WormLook& view,
    std::span<const std::optional<renderer::ImageView>> icons, const HudLook& look, std::int32_t drawn_part,
    renderer::ImageId box_image);

[[nodiscard]] RopeShotScene rope_shot_scene(const sim::MatchState& match, const sim::Worm& worm,
                                            const sim::EntityBlock& drawn, const HudLook& look);

// The rope it hangs on; nothing while it holds none. `turns` receives each
// link's turn and outlives the scene.
[[nodiscard]] std::optional<RopeScene> rope_scene(const sim::EntityBase& drawn, const HudLook& look,
                                                  std::vector<std::int32_t>& turns);

// The landscape's pixel test over the match's collision mask: 1 where it is
// solid (wh-sim keeps no colours), 0 elsewhere and outside the map.
class MatchLand final : public LandProbe {
public:
    explicit MatchLand(const sim::MatchState& match) : match_(match) {}

    [[nodiscard]] std::int32_t solid_at(std::int32_t x, std::int32_t y) const override;

private:
    const sim::MatchState& match_;
};

}  // namespace wh::renderer::match_view
