// SPDX-License-Identifier: GPL-3.0-or-later
// The look a frame's bloom is drawn with. The passes themselves are checked
// through the presenter (presenter_tests.cc), which needs a GPU.
#include <colour/bloom_pass.hh>

#include <wh/renderer/gpu/bloom.hh>

#include <catch2/catch_test_macros.hpp>

#include <optional>

using wh::gpu::bloom_look;
using wh::renderer::gpu::Bloom;

TEST_CASE("a style without bloom, or with a bloom of no strength, draws none", "[gpu]") {
    CHECK_FALSE(bloom_look(std::nullopt).has_value());
    CHECK_FALSE(bloom_look(Bloom{.threshold = 200, .cell = 4, .radius = 3, .strength = 0}).has_value());
}

TEST_CASE("a bloom is drawn as asked within its limits, and held to them past them", "[gpu]") {
    const Bloom asked{.threshold = 200, .cell = 4, .radius = 3, .strength = 224};
    CHECK(bloom_look(asked) == std::optional(asked));

    const std::optional<Bloom> high = bloom_look(Bloom{.threshold = 999, .cell = 99, .radius = 99, .strength = 9999});
    CHECK(high == std::optional(Bloom{.threshold = wh::renderer::gpu::MOST_BLOOM_THRESHOLD,
                                      .cell = wh::renderer::gpu::MOST_BLOOM_CELL,
                                      .radius = wh::renderer::gpu::MOST_GLOW_RADIUS,
                                      .strength = wh::renderer::gpu::MOST_BLOOM_STRENGTH}));

    const std::optional<Bloom> low = bloom_look(Bloom{.threshold = 0, .cell = 0, .radius = -5, .strength = 1});
    CHECK(low == std::optional(Bloom{.threshold = 0, .cell = 1, .radius = 0, .strength = 1}));
}
