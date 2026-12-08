// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::ScreenFade: the flash's fractions after each step
// and the fade to black at each display tick.
#include <wh/renderer/match_view/effects/screen_fade.hh>

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <stdexcept>
#include <variant>

using wh::renderer::match_view::ScreenFade;

namespace {

std::unique_ptr<wh::sim::MatchState> match_with_manager() {
    auto match = std::make_unique<wh::sim::MatchState>();
    static_cast<void>(match->objects.add_root(wh::sim::Manager{}));
    return match;
}

wh::sim::Manager& manager_of(wh::sim::MatchState& match) {
    for (auto& node : match.objects) {
        if (auto* manager = std::get_if<wh::sim::Manager>(&node.kind)) {
            return *manager;
        }
    }

    throw std::logic_error("no manager");
}

}  // namespace

TEST_CASE("the match starts black and fades in by 3932 a tick", "[screen-fade]") {
    ScreenFade fade;
    CHECK(fade.state().to_black == 0x10000);
    CHECK(fade.state().water_flash == 0);
    fade.tick(false);
    CHECK(fade.state().to_black == 0x10000 - 3932);

    for (int tick = 0; tick < 20; ++tick) {
        fade.tick(false);
    }

    CHECK(fade.state().to_black == 0);
    fade.tick(true);
    CHECK(fade.state().to_black == 3932);

    for (int tick = 0; tick < 20; ++tick) {
        fade.tick(true);
    }

    CHECK(fade.state().to_black == 0x10000);
}

TEST_CASE("a flash's step gives the water its strength and the screen 1 less three times its progress",
          "[screen-fade]") {
    auto match = match_with_manager();
    ScreenFade fade;
    // No manager, or a step without a flash: nothing changes.
    const auto empty = std::make_unique<wh::sim::MatchState>();
    fade.after_step(*empty);
    fade.after_step(*match);
    CHECK(fade.state().water_flash == 0);
    auto& frame = manager_of(*match).frame;
    // A one-second flash read at progress 0x2000 and moved on by 0x10000 / 50.
    frame.flash_seconds = 1;
    frame.flash_progress = 0x2000 + (0x10000 / 50);
    frame.flash_target = (2 * 0x2000) + 13107;
    fade.after_step(*match);
    CHECK(fade.state().water_flash == 0x4000);
    CHECK(fade.state().screen_flash == 0x10000 - (3 * 0x2000));
    // Late in the flash the screen's is 0.
    frame.flash_progress = 0x9000;
    fade.after_step(*match);
    CHECK(fade.state().screen_flash == 0);
    // The flash's last step: the screen's goes back to 0.
    frame.flash_progress = -1;
    frame.flash_target = 13107 + 10;
    fade.after_step(*match);
    CHECK(fade.state().water_flash == 10);
    CHECK(fade.state().screen_flash == 0);
    // A flash of no length (WA.exe divides by zero) reads its progress as is.
    frame.flash_seconds = 0;
    frame.flash_progress = 0x1000;
    fade.after_step(*match);
    CHECK(fade.state().screen_flash == 0x10000 - (3 * 0x1000));
}
