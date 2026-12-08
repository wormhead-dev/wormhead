// SPDX-License-Identifier: GPL-3.0-or-later
// The land generator's gates (setup/land_limits.hh). They were checked
// against WA.exe's clamp and spawn gate on every replay and on
// fuzzed headers.
#include <wh/sim/setup/land_limits.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

struct Case {
    std::unique_ptr<MatchRequest> request = std::make_unique<MatchRequest>();
    std::unique_ptr<PreMatch> match = std::make_unique<PreMatch>();

    explicit Case(std::int32_t logic) {
        match->settings.logic_version = logic;
        match->settings.header_format = 20;
        match->settings.build = 500;
    }

    void teams(std::initializer_list<std::int8_t> worms) const {
        std::size_t slot = 0;

        for (const std::int8_t count : worms) {
            request->teams[slot].emplace().worm_count = count;
            ++slot;
        }
    }

    void participants(std::initializer_list<std::int32_t> builds) const {
        std::size_t slot = 0;

        for (const std::int32_t build : builds) {
            match->settings.participants[slot++].build = build;
        }

        match->settings.participant_count = static_cast<std::uint8_t>(builds.size());
    }

    [[nodiscard]] LandLimits limits() const { return land_limits(*request, *match); }

    [[nodiscard]] std::optional<std::int32_t> cap() const { return limits().water_percent_cap; }
};

}  // namespace

TEST_CASE("the water cap applies below logic 72 for a recording of an old peer", "[setup][land]") {
    // Without participants: the header format below 15 or the build below 29,
    // the build compared unsigned.
    CHECK(Case(71).cap() == std::nullopt);
    const Case old_format(71);
    old_format.match->settings.header_format = 14;
    CHECK(old_format.cap() == 50);
    const Case old_build(71);
    old_build.match->settings.build = 28;
    CHECK(old_build.cap() == 50);
    const Case no_build(71);
    no_build.match->settings.build = -1;
    CHECK(no_build.cap() == std::nullopt);
    const Case newest(72);
    newest.match->settings.header_format = 14;
    CHECK(newest.cap() == std::nullopt);

    // With participants, a live match: the first one's build, signed.
    const Case live(71);
    live.participants({28, 500});
    CHECK(live.cap() == 50);
    live.participants({-1});
    CHECK(live.cap() == 50);
    live.participants({29, 1});
    CHECK(live.cap() == std::nullopt);

    // A played recording: no local participant clamps; a local one below
    // build 0x1B3 decides, from it the first one does.
    const Case played(71);
    played.match->settings.plays_recording = 1;
    played.participants({500, 28});
    played.match->settings.local_participant = -1;
    CHECK(played.cap() == 50);
    played.match->settings.local_participant = 1;
    CHECK(played.cap() == 50);
    played.participants({28, 29});
    CHECK(played.cap() == std::nullopt);
    played.participants({28, 0x1B3});
    CHECK(played.cap() == 50);
    played.participants({29, 0x1B3});
    CHECK(played.cap() == std::nullopt);
}

TEST_CASE("the spawn limit is 300 for many worms or placed objects", "[setup][land]") {
    CHECK(Case(500).limits() ==
          LandLimits{.water_percent_cap = std::nullopt, .spawn_limit = 32, .quota_raises_spawn_limit = true});
    CHECK(Case(71).limits() == LandLimits{});

    // More than 18 worms in the selectors, from logic 59.
    const Case worms(59);
    worms.teams({8, 8, 2});
    CHECK(worms.limits().spawn_limit == 32);
    worms.teams({8, 8, 3});
    CHECK(worms.limits().spawn_limit == 300);
    worms.request->teams[1].reset();
    CHECK(worms.limits().spawn_limit == 32);
    const Case older(58);
    older.teams({8, 8, 8});
    CHECK(older.limits().spawn_limit == 32);

    // Scheme byte 0x11 of 8 and up, from logic 58.
    const Case scheme(58);
    scheme.match->scheme[0x11] = 7;
    CHECK(scheme.limits().spawn_limit == 32);
    scheme.match->scheme[0x11] = 8;
    CHECK(scheme.limits().spawn_limit == 300);
    const Case scheme_old(57);
    scheme_old.match->scheme[0x11] = 8;
    CHECK(scheme_old.limits().spawn_limit == 32);

    // Settings SettingsBlock::placed_objects neither 0 nor 8, from logic 58.
    struct Placed {
        std::uint8_t placed;
        std::uint16_t limit;
    };

    for (const Placed expected : {Placed{0, 32}, Placed{8, 32}, Placed{3, 300}}) {
        const Case objects(58);
        objects.match->settings.placed_objects = expected.placed;
        CHECK(objects.limits().spawn_limit == expected.limit);
    }
}
