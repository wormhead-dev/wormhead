// SPDX-License-Identifier: GPL-3.0-or-later
// The marks a team named with '!' speaks its reactions by
// (manager/reaction_marks.cc).
#include <manager/reaction_marks.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using namespace wh::sim;

namespace {

std::vector<std::uint8_t> marks_of(std::uint8_t set, std::int32_t version, bool short_marks, std::size_t kind) {
    const ReactionMarks marks = reaction_marks(set, Rules{version}, short_marks, kind);
    const auto made = std::span(marks.marks).first(marks.count);
    return {made.begin(), made.end()};
}

}  // namespace

TEST_CASE("every reaction of every set has a mark to pick", "[reaction marks]") {
    for (std::uint8_t set = 0; set < 9; ++set) {
        for (std::size_t kind = 0; kind < REACTION_KINDS; ++kind) {
            for (const std::int32_t version : {34, 35}) {
                for (const bool short_marks : {false, true}) {
                    CAPTURE(set, kind, version, short_marks);
                    CHECK(reaction_marks(set, Rules{version}, short_marks, kind).count > 0);
                }
            }
        }
    }
}

TEST_CASE("codes 1 and 2 are marks of 0 and 1", "[reaction marks]") {
    CHECK(marks_of(0, 400, false, 0) == std::vector<std::uint8_t>{0, 1, 0, 0});
}

TEST_CASE("from logic version 35 code 3 takes the byte after it as a mark, before it skips it", "[reaction marks]") {
    // Fourteen 2s, then 3 2, then 2 2: every mark is 1.
    const std::vector<std::uint8_t> newer(17, 1);
    const std::vector<std::uint8_t> older(16, 1);
    CHECK(marks_of(0, 35, false, 21) == newer);
    CHECK(marks_of(0, 34, false, 21) == older);
}

TEST_CASE("codes 4 and 5 skip to their 7 on either side of logic version 35, else the byte after them",
          "[reaction marks]") {
    CHECK(marks_of(3, 35, false, 2) == std::vector<std::uint8_t>{1, 1, 1, 1, 1, 0, 0, 1, 1, 0, 1, 1, 1,
                                                                 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 1, 1,
                                                                 1, 1, 1, 1, 1, 1, 0, 0, 0, 1, 1, 0, 0});
    CHECK(marks_of(3, 34, false, 2) == std::vector<std::uint8_t>{1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 0, 1, 1,
                                                                 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 1, 1,
                                                                 1, 1, 1, 1, 1, 1, 0, 0, 0, 1, 1});
}

TEST_CASE("code 6 takes the byte after it unless the marks are short", "[reaction marks]") {
    const std::vector<std::uint8_t> full = marks_of(8, 400, false, 2);
    const std::vector<std::uint8_t> short_marks = marks_of(8, 400, true, 2);
    REQUIRE(full.size() == short_marks.size() + 1);
    CHECK(full[19] == 0);
    CHECK(std::vector(full.begin() + 20, full.end()) == std::vector(short_marks.begin() + 19, short_marks.end()));
}

TEST_CASE("a set or a reaction past the tables takes the last", "[reaction marks]") {
    CHECK(reaction_marks(200, Rules{400}, false, 3) == reaction_marks(8, Rules{400}, false, 3));
    CHECK(reaction_marks(2, Rules{400}, false, 99) == reaction_marks(2, Rules{400}, false, REACTION_KINDS - 1));
}
