// SPDX-License-Identifier: GPL-3.0-or-later
// wh::app::FallbackNotices: the player is told once of palette rendering and
// once of ordinary lighting in place of global illumination, each after any
// notice on the screen, and each is logged once.
#include <overlays/fallback_notices.hh>
#include <overlays/toast.hh>

#include <support/captured_logs.hh>

#include <catch2/catch_test_macros.hpp>

#include <spdlog/common.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

using wh::app::FallbackNotices;
using wh::app::PictureFallbacks;
using wh::app::Toast;
using wh::testing::CapturedLogs;
using wh::testing::Logged;

namespace {

constexpr std::string_view PALETTE_HEADING = "Switched to palette rendering";
constexpr std::string_view ILLUMINATION_HEADING = "Global illumination is off";
constexpr std::string_view PALETTE_WARNING = "using palette rendering for the GPU picture: no colour target";
constexpr std::string_view ILLUMINATION_WARNING = "using ordinary lighting for global illumination: no cascades";

const PictureFallbacks AS_ASKED{.palette = std::nullopt, .global_illumination = std::nullopt};
const PictureFallbacks PALETTE{.palette = "no colour target", .global_illumination = std::nullopt};
const PictureFallbacks NO_ILLUMINATION{.palette = std::nullopt, .global_illumination = "no cascades"};
// A picture drawn with the palette whose global illumination failed too.
const PictureFallbacks BOTH{.palette = "no colour target", .global_illumination = "no cascades"};

// How many warnings say `text`.
std::ptrdiff_t warned(const CapturedLogs& logs, std::string_view text) {
    return std::ranges::count(logs.warnings(), Logged{.level = spdlog::level::warn, .text = std::string(text)});
}

// The heading of the notice that is due, none when nothing is.
std::optional<std::string> heading(const std::optional<Toast::Words>& notice) {
    return notice ? std::optional(notice->heading) : std::nullopt;
}

}  // namespace

TEST_CASE("a picture drawn as asked brings no notice and no warning", "[app][overlays]") {
    const CapturedLogs logs;
    FallbackNotices notices;
    notices.drawn(AS_ASKED);
    CHECK_FALSE(notices.due(false, AS_ASKED).has_value());
    CHECK(logs.warnings().empty());
}

TEST_CASE("palette rendering is logged once and told once, after the notice on the screen", "[app][overlays]") {
    const CapturedLogs logs;
    FallbackNotices notices;
    notices.drawn(PALETTE);
    CHECK(warned(logs, PALETTE_WARNING) == 1);

    // Another toast is shown: the notice waits, however many pictures are
    // drawn meanwhile.
    CHECK_FALSE(notices.due(true, PALETTE).has_value());
    notices.drawn(PALETTE);
    CHECK_FALSE(notices.due(true, PALETTE).has_value());

    const std::optional<Toast::Words> notice = notices.due(false, PALETTE);
    REQUIRE(notice.has_value());
    const Toast::Words& said = notice.value();
    CHECK(said.heading == PALETTE_HEADING);
    CHECK(said.name.empty());
    CHECK(said.reason == "The GPU couldn't set up full-colour rendering. You can keep playing.");

    // Told once: not for the next picture, nor for another screen's.
    CHECK_FALSE(notices.due(false, PALETTE).has_value());
    notices.drawn(PALETTE);
    notices.drawn(AS_ASKED);
    notices.drawn(PALETTE);
    CHECK_FALSE(notices.due(false, PALETTE).has_value());
    CHECK(warned(logs, PALETTE_WARNING) == 1);
}

TEST_CASE("a palette notice that waits is told even once the picture is as asked again", "[app][overlays]") {
    const CapturedLogs logs;
    FallbackNotices notices;
    notices.drawn(PALETTE);
    notices.drawn(AS_ASKED);
    CHECK(heading(notices.due(false, AS_ASKED)) == PALETTE_HEADING);
    CHECK(warned(logs, PALETTE_WARNING) == 1);
}

TEST_CASE("ordinary lighting in place of global illumination is logged once and told once", "[app][overlays]") {
    const CapturedLogs logs;
    FallbackNotices notices;
    notices.drawn(NO_ILLUMINATION);
    CHECK(warned(logs, ILLUMINATION_WARNING) == 1);
    CHECK_FALSE(notices.due(true, NO_ILLUMINATION).has_value());

    const std::optional<Toast::Words> notice = notices.due(false, NO_ILLUMINATION);
    REQUIRE(notice.has_value());
    const Toast::Words& said = notice.value();
    CHECK(said.heading == ILLUMINATION_HEADING);
    CHECK(said.name.empty());
    CHECK(said.reason ==
          "The GPU couldn't set up radiance cascades, so the match uses its ordinary lighting. "
          "Your setting is kept for later.");

    for (int picture = 0; picture < 3; ++picture) {
        notices.drawn(NO_ILLUMINATION);
        CHECK_FALSE(notices.due(false, NO_ILLUMINATION).has_value());
    }

    CHECK(warned(logs, ILLUMINATION_WARNING) == 1);
}

TEST_CASE("a notice of global illumination that waits is dropped where the next screen's works", "[app][overlays]") {
    const CapturedLogs logs;
    FallbackNotices notices;
    notices.drawn(NO_ILLUMINATION);

    SECTION("before that screen draws") {
        CHECK_FALSE(notices.due(true, AS_ASKED).has_value());
        CHECK_FALSE(notices.due(false, NO_ILLUMINATION).has_value());
    }

    SECTION("when that screen has drawn") {
        CHECK_FALSE(notices.due(true, NO_ILLUMINATION).has_value());
        notices.drawn(AS_ASKED);
        CHECK_FALSE(notices.due(false, NO_ILLUMINATION).has_value());
    }

    // A later screen where it fails again is told, since nobody was yet, and
    // is not logged a second time.
    notices.drawn(NO_ILLUMINATION);
    CHECK(heading(notices.due(false, NO_ILLUMINATION)) == ILLUMINATION_HEADING);
    CHECK(warned(logs, ILLUMINATION_WARNING) == 1);
}

TEST_CASE("palette rendering says nothing of global illumination and keeps its warning", "[app][overlays]") {
    const CapturedLogs logs;
    FallbackNotices notices;

    SECTION("a picture drawn with the palette from the start") {
        notices.drawn(BOTH);
        CHECK(warned(logs, PALETTE_WARNING) == 1);
        CHECK(warned(logs, ILLUMINATION_WARNING) == 0);
        CHECK(heading(notices.due(false, BOTH)) == PALETTE_HEADING);
        CHECK_FALSE(notices.due(false, BOTH).has_value());

        // The next match draws in full colour without its cascades: its one
        // warning and its notice are still to come.
        notices.drawn(NO_ILLUMINATION);
        CHECK(warned(logs, ILLUMINATION_WARNING) == 1);
        CHECK(heading(notices.due(false, NO_ILLUMINATION)) == ILLUMINATION_HEADING);
    }

    SECTION("a notice of global illumination that waits when the picture turns to the palette") {
        notices.drawn(NO_ILLUMINATION);
        CHECK_FALSE(notices.due(true, NO_ILLUMINATION).has_value());
        notices.drawn(PALETTE);
        CHECK(heading(notices.due(false, PALETTE)) == PALETTE_HEADING);
        CHECK_FALSE(notices.due(false, PALETTE).has_value());
        CHECK(warned(logs, ILLUMINATION_WARNING) == 1);
        CHECK(warned(logs, PALETTE_WARNING) == 1);
    }

    SECTION("the screen turns to the palette before it draws") {
        notices.drawn(NO_ILLUMINATION);
        CHECK_FALSE(notices.due(false, PALETTE).has_value());
        CHECK_FALSE(notices.due(false, NO_ILLUMINATION).has_value());
    }
}

TEST_CASE("with both notices waiting the palette's is told first, and the other after it", "[app][overlays]") {
    const CapturedLogs logs;
    FallbackNotices notices;
    // One screen fell back to the palette while a toast was shown; the next
    // draws in full colour without its cascades.
    notices.drawn(PALETTE);
    CHECK_FALSE(notices.due(true, PALETTE).has_value());
    notices.drawn(NO_ILLUMINATION);
    CHECK_FALSE(notices.due(true, NO_ILLUMINATION).has_value());

    CHECK(heading(notices.due(false, NO_ILLUMINATION)) == PALETTE_HEADING);
    // The palette's toast is on the screen now.
    CHECK_FALSE(notices.due(true, NO_ILLUMINATION).has_value());
    CHECK(heading(notices.due(false, NO_ILLUMINATION)) == ILLUMINATION_HEADING);
    CHECK_FALSE(notices.due(false, NO_ILLUMINATION).has_value());
    CHECK(warned(logs, PALETTE_WARNING) == 1);
    CHECK(warned(logs, ILLUMINATION_WARNING) == 1);
}
