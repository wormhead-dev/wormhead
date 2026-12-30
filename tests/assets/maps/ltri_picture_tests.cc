// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::ltri: pictures this test encodes with the codec's own models
// (the arithmetic coder run the other way), every mode, and every refusal.
#include <wh/assets/maps/ltri_picture.hh>

#include <support/ltri_encoder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace ltri = wh::assets::ltri;
using wh::assets::test::Encoder;
using Bytes = std::vector<std::uint8_t>;

namespace {

std::vector<std::uint8_t> row_of(const ltri::Picture& picture, std::size_t y) {
    const auto start = picture.pixels.begin() + static_cast<std::ptrdiff_t>(y * picture.width);
    return {start, start + picture.width};
}

struct Run {
    int colour;
    int length;
};

std::vector<std::uint8_t> pixels(std::initializer_list<Run> runs) {
    std::vector<std::uint8_t> row;

    for (const Run& run : runs) {
        row.insert(row.end(), static_cast<std::size_t>(run.length), static_cast<std::uint8_t>(run.colour));
    }

    return row;
}

// `rows`, one under another, as encode() writes them and decode() reads them
// back.
void read_back(std::initializer_list<std::vector<std::uint8_t>> rows) {
    std::vector<std::uint8_t> drawn;

    for (const std::vector<std::uint8_t>& row : rows) {
        drawn.insert(drawn.end(), row.begin(), row.end());
    }

    const std::size_t width = rows.begin()->size();
    const std::vector<std::uint8_t> file = ltri::encode(static_cast<std::uint16_t>(width), drawn);
    const ltri::Picture picture = ltri::decode(file).value();
    CHECK(picture.width == width);
    CHECK(picture.height == rows.size());
    CHECK(picture.pixels == drawn);
}

}  // namespace

TEST_CASE("a pair of runs draws white then black, or black then white", "[lead]") {
    Encoder encoder;
    // Row 0: 3 white, 5 black, then 4 white, 4 black: 16 wide.
    encoder.runs(0, 3, 5);
    encoder.runs(0, 4, 4);
    // Row 1: a black pair after the white start: the colour is still white,
    // so its first run is white again.
    encoder.runs(0, 0, 2);
    encoder.runs(0, 14, 0);
    const auto picture = ltri::decode(encoder.finish(16, 2));
    REQUIRE(picture.has_value());
    CHECK(picture->width == 16);
    CHECK(picture->height == 2);
    CHECK(row_of(*picture, 0) == pixels({{0, 3}, {1, 5}, {0, 4}, {1, 4}}));
    CHECK(row_of(*picture, 1) == pixels({{1, 2}, {0, 14}}));
}

TEST_CASE("long runs add 64-pixel steps to the last code", "[lead]") {
    Encoder encoder;
    encoder.runs(0, 70, 2700);
    encoder.runs(0, 30, 0);
    const auto picture = ltri::decode(encoder.finish(2800, 1));
    REQUIRE(picture.has_value());
    CHECK(row_of(*picture, 0) == pixels({{0, 70}, {1, 2700}, {0, 30}}));
}

TEST_CASE("runs past the row's end are cut at it", "[lead]") {
    Encoder encoder;
    encoder.runs(0, 6, 9);
    const auto picture = ltri::decode(encoder.finish(10, 1));
    REQUIRE(picture.has_value());
    CHECK(row_of(*picture, 0) == pixels({{0, 6}, {1, 4}}));
}

TEST_CASE("a run longer than its number can hold ends with the row", "[lead]") {
    constexpr std::int64_t PAST_ANY_NUMBER = (std::int64_t{1} << 31) + 4096;
    Encoder encoder;
    encoder.runs(0, PAST_ANY_NUMBER, 0);
    encoder.mode(4);
    encoder.runs(0, 3, PAST_ANY_NUMBER);
    encoder.mode(4);
    encoder.mode(4);
    const auto picture = ltri::decode(encoder.finish(16, 4));
    REQUIRE(picture.has_value());
    CHECK(row_of(*picture, 0) == pixels({{0, 16}}));
    CHECK(row_of(*picture, 1) == pixels({{0, 16}}));
    CHECK(row_of(*picture, 2) == pixels({{0, 3}, {1, 13}}));
    CHECK(row_of(*picture, 3) == pixels({{0, 3}, {1, 13}}));
}

TEST_CASE("vertical modes change three before to three after the row above's change", "[lead]") {
    Encoder encoder;
    // Row 0: black from 10 to 20 of 32.
    encoder.runs(0, 10, 10);
    encoder.runs(0, 12, 0);
    // Row 1: its black starts two later (mode 2) and ends right below
    // (mode 4), then the row ends past the width (mode 1 against the far end).
    encoder.mode(2);
    encoder.mode(4);
    encoder.mode(1);
    // Row 2: black from three earlier (mode 7) to three later (mode 1).
    encoder.mode(7);
    encoder.mode(1);
    encoder.mode(4);
    const auto picture = ltri::decode(encoder.finish(32, 3));
    REQUIRE(picture.has_value());
    CHECK(row_of(*picture, 1) == pixels({{0, 12}, {1, 8}, {0, 12}}));
    CHECK(row_of(*picture, 2) == pixels({{0, 9}, {1, 14}, {0, 9}}));
}

TEST_CASE("a pass mode jumps over the row above's next black span", "[lead]") {
    Encoder encoder;
    // Row 0: black at 4..6 and 10..12 of 16.
    encoder.runs(0, 4, 2);
    encoder.runs(0, 4, 2);
    encoder.runs(0, 4, 0);
    // Row 1: white over the first span (pass), then black below the second
    // (two vertical 0s), then white to the end.
    encoder.mode(8);
    encoder.mode(4);
    encoder.mode(4);
    encoder.mode(1);
    // Row 2: black from below the span's start (vertical 0), then a pass
    // while black: it keeps the colour and the black goes on past the
    // span, here to the row's end.
    encoder.mode(4);
    encoder.mode(8);
    const auto picture = ltri::decode(encoder.finish(16, 3));
    REQUIRE(picture.has_value());
    CHECK(row_of(*picture, 1) == pixels({{0, 10}, {1, 2}, {0, 4}}));
    CHECK(row_of(*picture, 2) == pixels({{0, 10}, {1, 6}}));
}

TEST_CASE("a long picture halves its models' counts as they fill", "[lead]") {
    Encoder encoder;
    constexpr std::uint16_t HEIGHT = 29999;

    for (int row = 0; row < HEIGHT; ++row) {
        encoder.runs(0, row % 3 == 0 ? 1 : 0, row % 3 == 0 ? 0 : 1);
        encoder.runs(0, 0, 2);
    }

    const auto picture = ltri::decode(encoder.finish(2, HEIGHT));
    REQUIRE(picture.has_value());
    CHECK(row_of(*picture, 0) == pixels({{0, 1}, {1, 1}}));
    CHECK(row_of(*picture, 1) == pixels({{1, 2}}));
    CHECK(row_of(*picture, HEIGHT - 1) == pixels({{1, 2}}));
}

TEST_CASE("the code is read no further than it goes", "[lead]") {
    Encoder encoder;
    encoder.white_row(8);
    const Bytes file = encoder.finish(8, 1);
    const auto picture = ltri::decode(file);
    REQUIRE(picture.has_value());
    CHECK(picture->stream_size <= file.size() - ltri::HEADER_SIZE);
    CHECK(row_of(*picture, 0) == pixels({{0, 8}}));
}

TEST_CASE("a file without the header, or not LTRI, or of no size, is refused", "[lead]") {
    CHECK(ltri::decode(Bytes(ltri::HEADER_SIZE - 1, 0)).error() == ltri::DecodeFailure::SHORT_HEADER);
    Bytes other = Encoder::header(8, 8);
    other[3] = 'X';
    CHECK(ltri::decode(other).error() == ltri::DecodeFailure::NOT_LTRI);

    struct Size {
        std::uint16_t width;
        std::uint16_t height;
    };

    for (const Size size : {Size{0, 8}, Size{8, 0}, Size{30000, 8}, Size{8, 30000}}) {
        CAPTURE(size.width, size.height);
        CHECK(ltri::decode(Encoder::header(size.width, size.height)).error() == ltri::DecodeFailure::BAD_SIZE);
    }
}

TEST_CASE("a code that ends early is refused, before its first bits or in a row", "[lead]") {
    CHECK(ltri::decode(Encoder::header(8, 1)).error() == ltri::DecodeFailure::TRUNCATED);
    Encoder encoder;

    for (int row = 0; row < 40; ++row) {
        encoder.runs(0, row % 5, 3);
    }

    Bytes file = encoder.finish(8, 40);
    file.resize(ltri::HEADER_SIZE + 4);
    CHECK(ltri::decode(file).error() == ltri::DecodeFailure::TRUNCATED);
}

TEST_CASE("a code cut anywhere is refused", "[lead]") {
    Encoder encoder;

    for (int row = 0; row < 12; ++row) {
        encoder.runs(0, 64 * row + 3, 2600 - 64 * row);
        encoder.white_row(2800);
    }

    const Bytes whole = encoder.finish(2800, 12);
    REQUIRE(ltri::decode(whole).has_value());

    for (std::size_t size = ltri::HEADER_SIZE; size + 3 < whole.size(); ++size) {
        CAPTURE(size);
        const Bytes cut(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size));
        CHECK(ltri::decode(cut).error() == ltri::DecodeFailure::TRUNCATED);
    }
}

TEST_CASE("a horizontal pair while black draws black first", "[lead]") {
    Encoder encoder;
    // Row 0: black at 4..6 of 16.
    encoder.runs(0, 4, 2);
    encoder.white_row(16);
    // Row 1: black from below the span (vertical 0), then black 3 and
    // white 2, then black to the end.
    encoder.mode(4);
    encoder.runs(1, 3, 2);
    encoder.runs(1, 16, 0);
    const auto picture = ltri::decode(encoder.finish(16, 2));
    REQUIRE(picture.has_value());
    CHECK(row_of(*picture, 1) == pixels({{0, 4}, {1, 3}, {0, 2}, {1, 7}}));
}

TEST_CASE("a change found from a point behind the last one steps back along the row above", "[lead]") {
    Encoder encoder;
    // Row 0: black at 4..6 and 8..10 of 16.
    encoder.runs(0, 4, 2);
    encoder.runs(0, 2, 2);
    encoder.white_row(16);
    // Row 1: a pass to 6; three before the 8 (5, black); right below the
    // 6 (white); three past the 8 (11, black); to the end.
    encoder.mode(8);
    encoder.mode(7);
    encoder.mode(4);
    encoder.mode(1);
    encoder.mode(4);
    const auto picture = ltri::decode(encoder.finish(16, 2));
    REQUIRE(picture.has_value());
    CHECK(row_of(*picture, 1) == pixels({{0, 5}, {1, 1}, {0, 5}, {1, 5}}));
}

TEST_CASE("a row of more changes than the codec's buffer holds is refused", "[lead]") {
    Encoder encoder;

    for (int pair = 0; pair < 16400; ++pair) {
        encoder.runs(0, 1, 0);
    }

    encoder.white_row(29000);
    const auto picture = ltri::decode(encoder.finish(29999, 1));
    CHECK(picture.error() == ltri::DecodeFailure::ROW_OVERFLOW);
}

TEST_CASE("a row of up to 65,536 codes is read, and one of more is refused", "[lead]") {
    // Row 0: black at 5..6 of 16. Row 1: black at 3..4, then pairs of changes
    // that draw nothing: black starts at 4 and ends there.
    const auto start = [](int pairs) {
        Encoder encoder;
        encoder.runs(0, 5, 1);
        encoder.mode(4);
        encoder.runs(0, 3, 1);

        for (int pair = 0; pair < pairs; ++pair) {
            encoder.mode(5);
            encoder.mode(6);
        }

        return encoder;
    };

    // Three codes before the pairs and three after: right below the 5, right
    // below the 6, and the end.
    Encoder most = start((65'536 - 6) / 2);
    most.mode(4);
    most.mode(4);
    most.mode(4);
    const auto picture = ltri::decode(most.finish(16, 2));
    REQUIRE(picture.has_value());
    CHECK(row_of(*picture, 1) == pixels({{0, 3}, {1, 1}, {0, 1}, {1, 1}, {0, 10}}));

    // One pair more, and two codes after them: a pass, and the end.
    Encoder one_more = start((65'536 - 4) / 2);
    one_more.mode(8);
    one_more.mode(4);
    CHECK(ltri::decode(one_more.finish(16, 2)).error() == ltri::DecodeFailure::TOO_MANY_CODES);
}

TEST_CASE("the codes are counted for each row", "[lead]") {
    // Four codes a row: the mode, the white run's two and the black run's one.
    constexpr std::uint16_t HEIGHT = 20'000;
    Encoder encoder;

    for (int row = 0; row < HEIGHT; ++row) {
        encoder.white_row(64);
    }

    CHECK(ltri::decode(encoder.finish(64, HEIGHT)).has_value());
}

TEST_CASE("a run of more 64-pixel steps than a row may take codes is refused at the limit", "[lead]") {
    // The code is cut in the middle of the run, far past the limit: a reader
    // that looked for the run's end would find the code's end instead.
    constexpr std::int32_t LONGEST_STEP = 40 * 64;
    Encoder encoder;
    encoder.white_row(4 * 65'536 * LONGEST_STEP);
    Bytes file = encoder.finish(16, 1);
    file.resize(ltri::HEADER_SIZE + (file.size() - ltri::HEADER_SIZE) / 2);
    CHECK(ltri::decode(file).error() == ltri::DecodeFailure::TOO_MANY_CODES);
}

TEST_CASE("one-pixel stripes on the widest row there is are read", "[lead]") {
    // Three codes to every two pixels, 45,000 in all.
    constexpr std::uint16_t WIDTH = 29'999;
    Encoder encoder;
    std::vector<std::uint8_t> stripes;

    for (int pair = 0; pair < WIDTH / 2 + 1; ++pair) {
        encoder.runs(0, 1, 1);
        stripes.insert(stripes.end(), {0, 1});
    }

    stripes.resize(WIDTH);
    const auto picture = ltri::decode(encoder.finish(WIDTH, 1));
    REQUIRE(picture.has_value());
    CHECK((picture->pixels == stripes));
}

TEST_CASE("a black span that ends before it starts is refused", "[lead]") {
    Encoder encoder;
    // Row 0: black at 0..1.
    encoder.runs(0, 0, 1);
    encoder.white_row(15);
    // Row 1: black from 0 (vertical 0), then three before the span's end.
    encoder.mode(4);
    encoder.mode(7);
    encoder.white_row(16);
    CHECK(ltri::decode(encoder.finish(16, 2)).error() == ltri::DecodeFailure::BACKWARD_RUN);
}

TEST_CASE("a picture written reads back the same", "[lead]") {
    SECTION("all white, and all black") {
        read_back({pixels({{0, 40}}), pixels({{0, 40}})});
        read_back({pixels({{1, 40}}), pixels({{1, 40}})});
    }

    SECTION("a black span that moves by up to three pixels, then by more") {
        read_back({pixels({{0, 20}, {1, 20}, {0, 24}}), pixels({{0, 23}, {1, 14}, {0, 27}}),
                   pixels({{0, 20}, {1, 20}, {0, 24}}), pixels({{0, 4}, {1, 50}, {0, 10}})});
    }

    SECTION("black spans that end, start and split") {
        read_back({pixels({{0, 4}, {1, 4}, {0, 20}, {1, 8}, {0, 4}}), pixels({{0, 40}}), pixels({{1, 40}}),
                   pixels({{1, 8}, {0, 20}, {1, 12}}), pixels({{0, 2}, {1, 1}, {0, 1}, {1, 1}, {0, 35}})});
    }

    SECTION("runs of a step of 64, of the most steps, and past them") {
        read_back({pixels({{0, 64}, {1, 2560}, {0, 376}}), pixels({{0, 3}, {1, 2700}, {0, 297}}),
                   pixels({{0, 2999}, {1, 1}}), pixels({{0, 3}, {1, 63}, {0, 2934}})});
    }
}

TEST_CASE("a written picture's header is the Map editor's, and any pixel but 0 is black", "[lead]") {
    const Bytes file = ltri::encode(16, pixels({{0, 3}, {7, 13}, {255, 16}}));
    const Bytes header{'L', 'T', 'R', 'I', 1, 0, 0, 0, 1, 0, 16,  0,   2,   0,
                       0,   0,   0,   0,   2, 0, 0, 0, 0, 0, 255, 255, 255, 0};
    REQUIRE(file.size() > header.size());
    CHECK(std::ranges::equal(header, Bytes(file.begin(), file.begin() + std::ssize(header))));
    CHECK(ltri::decode(file).value().pixels == pixels({{0, 3}, {1, 29}}));
}

TEST_CASE("a long picture written fills its models and reads back", "[lead]") {
    constexpr std::size_t WIDTH = 512;
    constexpr std::size_t HEIGHT = 1024;
    constexpr std::uint32_t MULTIPLIER = 1'103'515'245;
    constexpr std::uint32_t STEP = 12'345;
    Bytes drawn(WIDTH * HEIGHT);
    std::uint32_t state = 1;

    for (std::uint8_t& pixel : drawn) {
        state = state * MULTIPLIER + STEP;
        pixel = static_cast<std::uint8_t>((state >> 16) % 7 == 0);
    }

    CHECK(ltri::decode(ltri::encode(WIDTH, drawn)).value().pixels == drawn);
}
