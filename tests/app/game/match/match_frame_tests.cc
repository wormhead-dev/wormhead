// SPDX-License-Identifier: GPL-3.0-or-later
#include <world_ops.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/game/world/picture_sizes.hh>
#include <wh/protocol/commands.hh>
#include <wh/protocol/wagame.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <support/captured_logs.hh>
#include <support/dataset_files.hh>
#include <support/installed_schemes.hh>
#include <support/level_archive_builder.hh>
#include <support/match_parting.hh>
#include <support/op_raster.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#ifndef WH_PROTOCOL_DATASET_DIR
#error "WH_PROTOCOL_DATASET_DIR must name the repository's recordings"
#endif

using wh::controls::Devices;
using wh::game::DrawBackend;
using wh::game::FrameClock;
using wh::game::Match;
using wh::game::MatchEnd;
using wh::game::MatchFrame;
using wh::game::MatchLook;
using wh::game::PictureSize;
using wh::game::PictureSizes;
using wh::game::testing::ops_of;
using wh::game::testing::pixels_of;
using wh::game::testing::same_pixels;
using wh::match_setup::test::SyntheticGame;
using wh::testing::Sky;
using wh::testing::WindArrows;

namespace {

constexpr std::int32_t WIDTH = 640;
constexpr std::int32_t HEIGHT = 480;
constexpr PictureSize HALF{.width = WIDTH / 2, .height = HEIGHT / 2};
// An offline match of 375 steps, which ends its round on the tests' game folder.
constexpr const char* RECORDING = WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame";
constexpr std::size_t RECORDING_STEPS = 375;
// A longer one, whose first command 8 is taken at step 63.
constexpr const char* LONG_RECORDING = WH_PROTOCOL_DATASET_DIR "/offline-500-long.WAgame";
constexpr std::size_t LONG_RECORDING_FIRST_SYNC = 63;
// The frame of the first sync point a match set up from it takes on the tests'
// game folder, where it plays another way than the recorded one.
constexpr std::uint32_t LONG_RECORDING_OWN_SYNC = 1365;
// Their command 9s' words: the start checksums WA set them up with.
constexpr std::uint32_t RECORDING_START = 0x0B02E50F;
constexpr std::uint32_t LONG_RECORDING_START = 0x7E66D5FB;
constexpr std::string_view FROM_HERE_ON = "; from here on it may not show what was played";

// The recording on a game folder the test writes.
struct Recorded {
    explicit Recorded(WindArrows arrows = WindArrows::DRAWN) {
        wh::testing::install_match_files(game, Sky::PAINTED, arrows);
    }

    [[nodiscard]] Match load(const std::filesystem::path& file = RECORDING) const {
        return Match::load(file, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                           wh::controls::default_bindings())
            .value();
    }

    // A copy of `file` that WA set up with the start checksum the written
    // folder gives, so that its start check holds.
    [[nodiscard]] std::filesystem::path starting_here(const std::filesystem::path& file, std::uint32_t recorded) const {
        std::ifstream in(file, std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const std::array<char, 4> word = little_endian(recorded);
        const auto found = std::ranges::search(bytes, word).begin();
        REQUIRE(found != bytes.end());
        std::ranges::copy(little_endian(start_checksum(file)), found);

        const std::filesystem::path copy = game.folder().root() / file.filename();
        std::ofstream(copy, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        return copy;
    }

    // A copy of `file` whose commands `edit` changed.
    template <class Edit>
    [[nodiscard]] std::filesystem::path edited(const std::filesystem::path& file, std::string_view prefix,
                                               Edit edit) const {
        namespace wagame = wh::protocol::wagame;
        auto parsed = wagame::parse(wh::sim::testing::file_bytes(file)).value();
        const auto summary = wagame::summarize(parsed.header, parsed.container_format).value();
        const auto stream = wagame::replay_stream(parsed.container_format, summary);
        auto body = wagame::decode_body(parsed.body, stream).value();
        edit(body);
        parsed.body = wagame::encode_body(body, stream).value();

        const auto bytes = wagame::write(parsed);
        std::string text(bytes.size(), '\0');
        std::ranges::transform(bytes, text.begin(), [](std::uint8_t byte) { return static_cast<char>(byte); });
        const std::filesystem::path copy = game.folder().root() / (std::string(prefix) + file.filename().string());
        std::ofstream(copy, std::ios::binary) << text;
        return copy;
    }

    // A copy of `file` whose first frame command comes before its command 9.
    [[nodiscard]] std::filesystem::path frame_before_start(const std::filesystem::path& file) const {
        return edited(file, "early-", [](Body& body) {
            const auto frame = std::ranges::find_if(body, ends_frame);
            REQUIRE(frame != body.end());
            std::ranges::rotate(body.begin(), frame, std::next(frame));
        });
    }

    // A copy of `file` with one command 8 alone, `checksum` for the sync point
    // of `frame`, which comes a frame late.
    [[nodiscard]] std::filesystem::path late_sync(const std::filesystem::path& file, std::uint32_t frame,
                                                  std::uint32_t checksum) const {
        return edited(file, "late-", [frame, checksum](Body& body) {
            std::erase_if(body, [](const wh::protocol::wagame::RecordedCommand& recorded) {
                return recorded.command.id == wh::protocol::commands::Id::SYNC_CHECKSUM;
            });
            auto at = body.begin();
            for (std::uint32_t passed = 0; passed <= frame; ++passed) {
                at = std::find_if(at, body.end(), ends_frame);
                REQUIRE(at != body.end());
                ++at;
            }

            wh::protocol::wagame::RecordedCommand late{};
            late.command.id = wh::protocol::commands::Id::SYNC_CHECKSUM;
            late.command.payload.set_word(0, static_cast<std::int32_t>(frame));
            late.command.payload.set_word(1, static_cast<std::int32_t>(checksum));
            late.command.payload_size = 2 * sizeof(std::uint32_t);
            body.insert(at, late);
        });
    }

    using Body = std::vector<wh::protocol::wagame::RecordedCommand>;

    static bool ends_frame(const wh::protocol::wagame::RecordedCommand& recorded) {
        return recorded.command.id == wh::protocol::commands::Id::FRAME_END;
    }

    // The start checksum the written folder sets `file` up with, as the
    // match says when it parts at its start.
    [[nodiscard]] std::uint32_t start_checksum(const std::filesystem::path& file) const {
        const wh::testing::CapturedLogs logs;
        Match match = load(file);
        Devices devices;
        match.advance(0, devices);
        match.advance(FrameClock::FRAME_MS, devices);
        const auto warnings = logs.warnings();
        REQUIRE_FALSE(warnings.empty());
        constexpr std::string_view CHECKSUM = "it sets up with checksum ";
        const std::string& text = warnings.front().text;
        const auto at = text.find(CHECKSUM);
        REQUIRE(at != std::string::npos);
        return static_cast<std::uint32_t>(std::stoul(text.substr(at + CHECKSUM.size(), HEX_DIGITS), nullptr, HEX));
    }

    static std::array<char, 4> little_endian(std::uint32_t word) {
        return {static_cast<char>(word & BYTE), static_cast<char>((word >> 8U) & BYTE),
                static_cast<char>((word >> 16U) & BYTE), static_cast<char>((word >> 24U) & BYTE)};
    }

    static constexpr std::uint32_t BYTE = 0xFF;
    static constexpr std::size_t HEX_DIGITS = 8;
    static constexpr int HEX = 16;

    SyntheticGame game;
};

// A frame of a match as its pictures' indices, row by row; the HUD's none
// when it has no picture of its own.
struct Drawn {
    std::vector<std::uint8_t> world;
    std::vector<std::uint8_t> hud;
    wh::renderer::Palette palette{};
};

// What `drawn` draws on a picture of `size`, by index: the SDL backend's ops
// run, or the CPU's pixels as it drew them.
std::vector<std::uint8_t> indices_of(const wh::game::WorldPixels& drawn, const PictureSize& size) {
    wh::renderer::IndexedSurface ran(size.width, size.height);
    if (const auto* ops = std::get_if<wh::renderer::gpu::FrameOps>(&drawn)) {
        wh::renderer::gpu::testing::OpRaster raster;
        raster.run(*ops, ran);
    }

    const wh::renderer::IndexedSurface& surface =
        std::holds_alternative<wh::renderer::gpu::FrameOps>(drawn) ? ran : pixels_of(drawn);
    REQUIRE(surface.width() == size.width);
    REQUIRE(surface.height() == size.height);
    std::vector<std::uint8_t> indices;
    for (std::int32_t y = 0; y < size.height; ++y) {
        for (std::int32_t x = 0; x < size.width; ++x) {
            indices.push_back(surface.at(x, y));
        }
    }

    return indices;
}

// How a recording is drawn: its camera moved that many pixels to the right
// at the start, and held there, and the backend that draws it.
struct DrawnAs {
    std::optional<std::int32_t> panned{};
    DrawBackend backend = DrawBackend::SDL;
};

// The recording a second in, faded in, drawn on pictures of `sizes`, `as`
// asked.
Drawn drawn(const Recorded& recorded, const PictureSizes& sizes, const DrawnAs& as = {}) {
    constexpr std::uint64_t SECOND_MS = 1000;

    Match match = recorded.load();
    match.set_backend(as.backend);
    REQUIRE(match.show(WIDTH, HEIGHT, {}));
    match.resize(sizes);
    if (as.panned) {
        match.pan_camera(*as.panned, 0);
    }

    Devices devices;
    for (std::uint64_t now = 0; now <= SECOND_MS; now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
    }

    const MatchFrame frame = match.frame();
    return {.world = indices_of(frame.drawn, sizes.world),
            .hud = sizes.hud ? indices_of(frame.hud.value(), *sizes.hud) : std::vector<std::uint8_t>{},
            .palette = frame.palette};
}

// Whether two pictures are the same, as a whole: a check that fails prints
// no picture's bytes.
bool same(const std::vector<std::uint8_t>& picture, const std::vector<std::uint8_t>& other) { return picture == other; }

// How many of the frame's pixels the screen shows in the land's colours.
std::size_t land_shown(const wh::renderer::IndexedSurface& surface, const wh::renderer::Palette& palette) {
    std::size_t count = 0;
    for (std::int32_t y = 0; y < surface.height(); ++y) {
        for (std::int32_t x = 0; x < surface.width(); ++x) {
            const wh::assets::Rgb colour = palette.at(surface.at(x, y));
            if (colour == wh::assets::test::SOIL_COLOUR || colour == wh::assets::test::TEXTURE_COLOUR ||
                colour == wh::assets::test::GRASS_COLOUR) {
                ++count;
            }
        }
    }

    return count;
}

}  // namespace

TEST_CASE("a shown match plays to its end with every frame drawn", "[game]") {
    constexpr std::uint64_t MOST_TIME_MS = 60ULL * 1000;
    constexpr std::uint64_t SECOND_MS = 1000;

    const wh::testing::CapturedLogs logs;
    const Recorded recorded;
    Match match = recorded.load();
    Devices devices;
    REQUIRE(match.show(WIDTH, HEIGHT, {}));

    wh::renderer::IndexedSurface surface(WIDTH, HEIGHT);
    wh::renderer::gpu::testing::OpRaster raster;
    std::size_t land_after_a_second = 0;
    for (std::uint64_t now = 0; now <= MOST_TIME_MS && !match.end(); now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
        const MatchFrame frame = match.frame();
        REQUIRE_FALSE(ops_of(frame.drawn).ops.empty());
        // Only the frame looked at is run: running every frame's ops is most
        // of the test's time.
        if (now == SECOND_MS) {
            raster.run(ops_of(frame.drawn), surface);
            land_after_a_second = land_shown(surface, frame.palette);
        } else {
            raster.skip(ops_of(frame.drawn));
        }
    }

    CHECK(match.end() == MatchEnd::ROUND_ENDED);
    CHECK(match.steps() == RECORDING_STEPS);
    // Faded in by then, with the land in the view.
    CHECK(land_after_a_second > static_cast<std::size_t>(WIDTH) * HEIGHT / 10);
    CHECK(wh::testing::warnings_besides_start(logs).empty());
}

namespace {

// The frame `recorded`'s match shows with `look` half a second in, when
// each of the look's values shows on it, and the steps it took.
struct LookedAt {
    std::vector<std::uint8_t> frame;
    std::size_t steps = 0;
};

// Only the frame compared is drawn: the ones before it are skipped, which
// keeps the test quick.
LookedAt looked_at(const Recorded& recorded, const MatchLook& look) {
    constexpr std::uint64_t SHOWN_MS = 500;
    Match match = recorded.load();
    REQUIRE(match.show(WIDTH, HEIGHT, look));
    wh::renderer::gpu::testing::OpRaster raster;
    Devices devices;
    for (std::uint64_t now = 0; now < SHOWN_MS; now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
        raster.skip(ops_of(match.frame().drawn));
    }

    match.advance(SHOWN_MS, devices);
    wh::renderer::IndexedSurface surface(WIDTH, HEIGHT);
    raster.run(ops_of(match.frame().drawn), surface);
    return {.frame = {surface.pixels().begin(), surface.pixels().end()}, .steps = match.steps()};
}

}  // namespace

namespace {

// Whether `look` changes what the recording's match shows and never the
// match. Each of the look's values the match draws once, in a test of its
// own: what each detail level draws is the view's own tests', and the drop
// shadow is the screen's.
void check_look(const MatchLook& look) {
    const wh::testing::CapturedLogs logs;
    const Recorded recorded;
    const LookedAt as_wa = looked_at(recorded, MatchLook{});
    REQUIRE(as_wa.steps > 0);

    const LookedAt seen = looked_at(recorded, look);
    CHECK(seen.steps == as_wa.steps);
    CHECK(seen.frame != as_wa.frame);

    // The match's checksums never part from the recording's.
    CHECK(wh::testing::warnings_besides_start(logs).empty());
}

}  // namespace

TEST_CASE("the player's look of detail 0 changes what a match shows, and never the match", "[game]") {
    check_look(MatchLook{.detail = 0});
}

TEST_CASE("the player's look with see-through tags changes what a match shows, and never the match", "[game]") {
    check_look(MatchLook{.see_through_tags = true});
}

TEST_CASE("the player's look without the replay info changes what a match shows, and never the match", "[game]") {
    check_look(MatchLook{.replay_info = false});
}

TEST_CASE("a match shown in a look unlike WA's in every value plays as its recording did, to its end", "[game]") {
    constexpr std::uint64_t MOST_TIME_MS = 60ULL * 1000;

    const Recorded recorded;
    const std::filesystem::path file = recorded.starting_here(RECORDING, RECORDING_START);
    const wh::testing::CapturedLogs logs;
    Match match = recorded.load(file);
    REQUIRE(match.show(WIDTH, HEIGHT,
                       MatchLook{.detail = 0, .see_through_tags = true, .replay_info = false, .drop_shadow = false}));
    // Every frame is made, as the screen makes them, and none drawn.
    wh::renderer::gpu::testing::OpRaster raster;
    Devices devices;
    for (std::uint64_t now = 0; now <= MOST_TIME_MS && !match.end(); now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
        raster.skip(ops_of(match.frame().drawn));
    }

    CHECK(match.end() == MatchEnd::ROUND_ENDED);
    CHECK(match.steps() == RECORDING_STEPS);
    // Each step's checksum is the recording's.
    CHECK(logs.warnings().empty());
}

TEST_CASE("a match drawn by the CPU shows what the SDL backend shows, through switches between them", "[game]") {
    // On the CPU, then the SDL backend, then the CPU again, with the frame
    // before each switch looked at.
    constexpr std::uint64_t SWITCH_MS = 500;
    constexpr std::uint64_t SWITCHES = 3;

    const wh::testing::CapturedLogs logs;
    const Recorded recorded;
    Match on_sdl = recorded.load();
    Match switched = recorded.load();
    // Before it is shown, the match's world is made for the CPU.
    CHECK(switched.backend() == DrawBackend::SDL);
    switched.set_backend(DrawBackend::CPU);
    CHECK(switched.backend() == DrawBackend::CPU);
    REQUIRE(on_sdl.show(WIDTH, HEIGHT, {}));
    REQUIRE(switched.show(WIDTH, HEIGHT, {}));

    wh::renderer::IndexedSurface surface(WIDTH, HEIGHT);
    wh::renderer::gpu::testing::OpRaster raster;
    wh::renderer::IndexedSurface switched_surface(WIDTH, HEIGHT);
    wh::renderer::gpu::testing::OpRaster switched_raster;
    wh::renderer::Palette palette{};
    DrawBackend backend = DrawBackend::CPU;
    Devices devices;
    std::size_t looked_at = 0;
    for (std::uint64_t now = 0; now <= SWITCHES * SWITCH_MS; now += FrameClock::FRAME_MS) {
        on_sdl.advance(now, devices);
        switched.advance(now, devices);
        const MatchFrame frame = on_sdl.frame();
        const MatchFrame shown = switched.frame();
        if (now == 0 || now % SWITCH_MS != 0) {
            raster.skip(ops_of(frame.drawn));
            if (backend == DrawBackend::SDL) {
                switched_raster.skip(ops_of(shown.drawn));
            }

            continue;
        }

        CAPTURE(now);
        raster.run(ops_of(frame.drawn), surface);
        palette = frame.palette;
        CHECK(shown.palette == palette);
        if (backend == DrawBackend::CPU) {
            CHECK(same_pixels(pixels_of(shown.drawn), surface));
            CHECK(shown.layers.empty());
            backend = DrawBackend::SDL;
            // A raster that holds no picture, as the GPU's after the switch.
            switched_raster = {};
        } else {
            switched_raster.run(ops_of(shown.drawn), switched_surface);
            CHECK(same_pixels(switched_surface, surface));
            CHECK(shown.layers.size() == frame.layers.size());
            backend = DrawBackend::CPU;
        }

        switched.set_backend(backend);
        ++looked_at;
    }

    CHECK(looked_at == SWITCHES);
    CHECK(switched.steps() == on_sdl.steps());
    CHECK(land_shown(surface, palette) > static_cast<std::size_t>(WIDTH) * HEIGHT / 10);
    CHECK(wh::testing::warnings_besides_start(logs).empty());
}

TEST_CASE("a match that sets up unlike its recording says so once, and plays on", "[game]") {
    constexpr std::uint64_t PLAYED_MS = 2000;

    const wh::testing::CapturedLogs logs;
    const Recorded recorded;
    Match match = recorded.load();
    Devices devices;
    for (std::uint64_t now = 0; now <= PLAYED_MS; now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
    }

    CHECK_FALSE(match.end());
    CHECK(match.steps() > 1);
    const auto warnings = logs.warnings();
    REQUIRE(warnings.size() == 1);
    const std::uint32_t ours = recorded.start_checksum(RECORDING);
    CHECK(ours != RECORDING_START);
    CHECK(warnings.front().text == std::format("{} checksum {:08X}, the recording's is {:08X}{}",
                                               wh::testing::PARTED_AT_START, ours, RECORDING_START, FROM_HERE_ON));
}

TEST_CASE("a match that sets up as its recording did plays to its end with nothing said", "[game]") {
    constexpr std::uint64_t MOST_TIME_MS = 60ULL * 1000;

    const Recorded recorded;
    const std::filesystem::path file = recorded.starting_here(RECORDING, RECORDING_START);
    const wh::testing::CapturedLogs logs;
    Match match = recorded.load(file);
    Devices devices;
    for (std::uint64_t now = 0; now <= MOST_TIME_MS && !match.end(); now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
    }

    CHECK(match.steps() == RECORDING_STEPS);
    CHECK(logs.warnings().empty());
}

TEST_CASE("a recording with a checksum for a frame that was no sync point parts there, once", "[game]") {
    // Past the command 8.
    constexpr std::uint64_t PLAYED_MS = 100 * FrameClock::FRAME_MS;

    const Recorded recorded;
    const std::filesystem::path file = recorded.starting_here(LONG_RECORDING, LONG_RECORDING_START);
    const wh::testing::CapturedLogs logs;
    Match match = recorded.load(file);
    Devices devices;
    for (std::uint64_t now = 0; now <= PLAYED_MS && !match.end(); now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
    }

    CHECK(match.steps() > LONG_RECORDING_FIRST_SYNC);
    const auto warnings = logs.warnings();
    REQUIRE(warnings.size() == 1);
    CHECK(warnings.front().text == std::format("the match parts from its recording at step {}: the recording has a "
                                               "checksum for a frame that was no sync point in the match{}",
                                               LONG_RECORDING_FIRST_SYNC, FROM_HERE_ON));
}

TEST_CASE("a recording whose start checksum comes a frame late plays to its end with nothing said", "[game]") {
    constexpr std::uint64_t MOST_TIME_MS = 60ULL * 1000;

    const Recorded recorded;
    const std::filesystem::path file = recorded.frame_before_start(recorded.starting_here(RECORDING, RECORDING_START));
    const wh::testing::CapturedLogs logs;
    Match match = recorded.load(file);
    Devices devices;
    for (std::uint64_t now = 0; now <= MOST_TIME_MS && !match.end(); now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
    }

    CHECK(match.steps() == RECORDING_STEPS);
    CHECK(logs.warnings().empty());
}

TEST_CASE("a recording whose sync checksum comes a frame late parts there once if it differs, and not if it's equal",
          "[game]") {
    constexpr std::uint32_t WRONG = 5;
    constexpr std::string_view PARTS = ": its checksum is ";
    // Past the late command 8.
    constexpr std::uint64_t PLAYED_MS = (LONG_RECORDING_OWN_SYNC + 20) * FrameClock::FRAME_MS;

    const Recorded recorded;
    const std::filesystem::path file = recorded.starting_here(LONG_RECORDING, LONG_RECORDING_START);
    const auto warnings_of = [&recorded, &file](std::uint32_t checksum) {
        const wh::testing::CapturedLogs logs;
        Match match = recorded.load(recorded.late_sync(file, LONG_RECORDING_OWN_SYNC, checksum));
        Devices devices;
        for (std::uint64_t now = 0; now <= PLAYED_MS && !match.end(); now += FrameClock::FRAME_MS) {
            match.advance(now, devices);
        }

        // The late command 8 is in the step after the one that lacked it.
        CHECK(match.steps() > LONG_RECORDING_OWN_SYNC + 2);
        return logs.warnings();
    };

    const auto warnings = warnings_of(WRONG);
    REQUIRE(warnings.size() == 1);
    const std::string& text = warnings.front().text;
    const auto at = text.find(PARTS);
    REQUIRE(at != std::string::npos);
    const auto ours = static_cast<std::uint32_t>(
        std::stoul(text.substr(at + PARTS.size(), Recorded::HEX_DIGITS), nullptr, Recorded::HEX));
    CHECK(text == std::format("the match parts from its recording at step {}: its checksum is {:08X}, the recording's "
                              "is {:08X}{}",
                              LONG_RECORDING_OWN_SYNC + 2, ours, WRONG, FROM_HERE_ON));

    // The checksum the match had at that point.
    CHECK(warnings_of(ours).empty());
}

TEST_CASE("a match the original game could play shows none of WORMHEAD's own text, on either backend", "[game]") {
    constexpr std::uint64_t SECOND_MS = 1000;
    const Recorded recorded;
    for (const DrawBackend backend : {DrawBackend::SDL, DrawBackend::CPU}) {
        CAPTURE(static_cast<int>(backend));
        Match plain = recorded.load();
        Match asked = recorded.load();
        for (Match* match : {&plain, &asked}) {
            match->set_backend(backend);
            REQUIRE(match->show(WIDTH, HEIGHT, {}));
        }

        asked.show_wormhead_phase("Recording: 5s");
        Devices devices;
        for (std::uint64_t now = 0; now <= SECOND_MS; now += FrameClock::FRAME_MS) {
            plain.advance(now, devices);
            asked.advance(now, devices);
        }

        const PictureSize size{.width = WIDTH, .height = HEIGHT};
        CHECK(same(indices_of(plain.frame().drawn, size), indices_of(asked.frame().drawn, size)));
    }
}

TEST_CASE("a part of the frame the view refuses to draw is warned of once, and the rest is drawn", "[game]") {
    constexpr std::uint64_t MOST_TIME_MS = 60ULL * 1000;
    constexpr std::uint64_t SECOND_MS = 1000;

    const wh::testing::CapturedLogs logs;
    // No arrows for the wind bar, which the view refuses to draw without them.
    const Recorded recorded(WindArrows::MISSING);
    Match match = recorded.load();
    Devices devices;
    REQUIRE(match.show(WIDTH, HEIGHT, {}));

    wh::renderer::IndexedSurface surface(WIDTH, HEIGHT);
    wh::renderer::gpu::testing::OpRaster raster;
    std::size_t land = 0;
    // To the round's end: the bar asks for its arrows once the wind blows.
    // A frame a second is run and looked at, which keeps the test quick.
    for (std::uint64_t now = 0; now <= MOST_TIME_MS && !match.end(); now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
        const MatchFrame frame = match.frame();
        if (now % SECOND_MS == 0) {
            raster.run(ops_of(frame.drawn), surface);
            land = std::max(land, land_shown(surface, frame.palette));
        } else {
            raster.skip(ops_of(frame.drawn));
        }
    }

    CHECK(land > static_cast<std::size_t>(WIDTH) * HEIGHT / 10);
    const auto warnings = wh::testing::warnings_besides_start(logs);
    REQUIRE(warnings.size() == 1);
    CHECK(warnings.front().text == "the match's view doesn't draw the wind bar: the frames go without it");
}

TEST_CASE("a match the sim can't step stops there, and says what it lacks", "[game]") {
    const wh::testing::CapturedLogs logs;
    const Recorded recorded;
    // The set-up's archive without the sprites, whose timings the sim's
    // animations run on.
    recorded.game.archive("DATA\\Gfx\\Gfx.dir", wh::match_setup::test::gfx_records());
    Match match = recorded.load();
    Devices devices;
    match.advance(0, devices);
    match.advance(FrameClock::FRAME_MS, devices);
    CHECK(match.end() == MatchEnd::UNPORTED_STEP);
    CHECK(match.steps() == 1);
    const auto warnings = wh::testing::warnings_besides_start(logs);
    REQUIRE(warnings.size() == 1);
    CHECK(warnings.front().text ==
          "the match stops at step 1: the sim doesn't do a body animation sprite without timing yet");

    // It stays stopped.
    match.advance(2 * FrameClock::FRAME_MS, devices);
    CHECK(match.steps() == 1);
    CHECK(wh::testing::warnings_besides_start(logs).size() == 1);
}

TEST_CASE("a match is shown once, before its first step", "[game]") {
    const Recorded recorded;

    Match shown = recorded.load();
    REQUIRE(shown.show(WIDTH, HEIGHT, {}));
    CHECK_FALSE(shown.show(WIDTH, HEIGHT, {}));

    Match started = recorded.load();
    Devices devices;
    started.advance(0, devices);
    started.advance(FrameClock::FRAME_MS, devices);
    REQUIRE(started.steps() == 1);
    CHECK_FALSE(started.show(WIDTH, HEIGHT, {}));
}

TEST_CASE("a shown match's frames follow the screen's size", "[game]") {
    constexpr std::int32_t WIDER = 800;
    constexpr std::int32_t TALLER = 600;

    const Recorded recorded;
    Match match = recorded.load();
    Devices devices;
    REQUIRE(match.show(WIDTH, HEIGHT, {}));
    match.advance(0, devices);
    REQUIRE_FALSE(ops_of(match.frame().drawn).ops.empty());

    match.resize({.world = {.width = WIDER, .height = TALLER}, .hud = std::nullopt});
    const MatchFrame frame = match.frame();
    const auto* fill = std::get_if<wh::renderer::gpu::Fill>(&ops_of(frame.drawn).ops.front());
    REQUIRE(fill != nullptr);
    CHECK(fill->area.right == WIDER);
    CHECK(fill->area.bottom == TALLER);

    // A match not shown has no size.
    Match unseen = recorded.load();
    unseen.resize({.world = {.width = WIDER, .height = TALLER}, .hud = std::nullopt});
    CHECK(ops_of(unseen.frame().drawn).ops.empty());
}

TEST_CASE("a HUD on a picture of its own, laid over the world's, is the frame of the one picture", "[game]") {
    const Recorded recorded;
    const Drawn one = drawn(recorded, {.world = HALF, .hud = std::nullopt});
    const Drawn apart = drawn(recorded, {.world = HALF, .hud = HALF});
    REQUIRE(one.hud.empty());
    REQUIRE(apart.hud.size() == apart.world.size());

    std::size_t of_the_hud = 0;
    std::vector<std::uint8_t> laid = apart.world;
    for (std::size_t at = 0; at < laid.size(); ++at) {
        if (apart.hud.at(at) != PictureSizes::HUD_CLEAR) {
            laid.at(at) = apart.hud.at(at);
            ++of_the_hud;
        }
    }

    CHECK(same(laid, one.world));
    // The HUD is on its own picture alone.
    CHECK(of_the_hud != 0);
    CHECK_FALSE(same(apart.world, one.world));
    CHECK(apart.palette == one.palette);
}

TEST_CASE("a HUD's own picture is laid out as a screen of its size, whatever the world's", "[game]") {
    const PictureSize whole{.width = WIDTH, .height = HEIGHT};
    const Recorded recorded;
    const Drawn small = drawn(recorded, {.world = HALF, .hud = HALF});
    const Drawn zoomed = drawn(recorded, {.world = HALF, .hud = whole});
    const Drawn large = drawn(recorded, {.world = whole, .hud = whole});

    // The world as without the larger HUD, the HUD as over the larger world.
    CHECK(same(zoomed.world, small.world));
    CHECK(same(zoomed.hud, large.hud));
    CHECK_FALSE(same(large.world, small.world));
    CHECK(zoomed.hud.size() == static_cast<std::size_t>(WIDTH) * HEIGHT);
}

namespace {

// Whether the CPU draws the recording on pictures of `sizes` as the SDL
// backend does.
void check_cpu_as_sdl(const PictureSizes& sizes) {
    const Recorded recorded;
    const Drawn on_sdl = drawn(recorded, sizes);
    const Drawn on_cpu = drawn(recorded, sizes, {.backend = DrawBackend::CPU});
    CHECK(same(on_cpu.world, on_sdl.world));
    CHECK(same(on_cpu.hud, on_sdl.hud));
    CHECK(on_cpu.palette == on_sdl.palette);
}

}  // namespace

// One test a layout of the pictures, each quick.
TEST_CASE("a match drawn by the CPU is drawn as the SDL backend draws it", "[game]") {
    check_cpu_as_sdl({.world = HALF, .hud = std::nullopt});
}

TEST_CASE("a match drawn by the CPU, its HUD on a picture of its own, is drawn as the SDL backend draws it", "[game]") {
    check_cpu_as_sdl({.world = HALF, .hud = HALF});
}

TEST_CASE(
    "a match drawn by the CPU, its HUD on a picture larger than the world's, is drawn as the SDL backend draws it",
    "[game]") {
    check_cpu_as_sdl({.world = HALF, .hud = PictureSize{.width = WIDTH, .height = HEIGHT}});
}

TEST_CASE("a match whose HUD has a picture of its own switches backend with it", "[game]") {
    const PictureSize whole{.width = WIDTH, .height = HEIGHT};
    const Recorded recorded;
    Match match = recorded.load();
    REQUIRE(match.show(WIDTH, HEIGHT, {}));
    Devices devices;
    match.advance(0, devices);
    match.resize({.world = HALF, .hud = whole});
    static_cast<void>(match.frame());

    match.set_backend(DrawBackend::CPU);
    const MatchFrame on_cpu = match.frame();
    CHECK(pixels_of(on_cpu.drawn).width() == HALF.width);
    REQUIRE(on_cpu.hud.has_value());
    CHECK(pixels_of(on_cpu.hud.value()).width() == WIDTH);
    CHECK(pixels_of(on_cpu.hud.value()).height() == HEIGHT);

    // Back on the SDL backend, the HUD's picture starts clear, and sends its
    // pictures again.
    match.set_backend(DrawBackend::SDL);
    const MatchFrame back = match.frame();
    const auto* clear = std::get_if<wh::renderer::gpu::Fill>(&ops_of(back.hud).ops.front());
    REQUIRE(clear != nullptr);
    CHECK(clear->colour == PictureSizes::HUD_CLEAR);
    CHECK(clear->area.right == WIDTH);
    CHECK_FALSE(ops_of(back.hud).textures.empty());
}

TEST_CASE("a match whose HUD goes back on the world's picture has no frames for the HUD's own", "[game]") {
    const Recorded recorded;
    Match match = recorded.load();
    REQUIRE(match.show(WIDTH, HEIGHT, {}));
    Devices devices;
    match.advance(0, devices);
    CHECK_FALSE(match.frame().hud.has_value());

    match.resize({.world = HALF, .hud = PictureSize{.width = WIDTH, .height = HEIGHT}});
    const MatchFrame apart = match.frame();
    const auto* clear = std::get_if<wh::renderer::gpu::Fill>(&ops_of(apart.hud).ops.front());
    REQUIRE(clear != nullptr);
    CHECK(clear->colour == PictureSizes::HUD_CLEAR);
    CHECK(clear->area.right == WIDTH);
    CHECK(clear->area.bottom == HEIGHT);
    CHECK_FALSE(ops_of(apart.hud).textures.empty());

    match.resize({.world = {.width = WIDTH, .height = HEIGHT}, .hud = std::nullopt});
    const MatchFrame one = match.frame();
    CHECK_FALSE(one.hud.has_value());
    CHECK_FALSE(ops_of(one.drawn).ops.empty());
}

TEST_CASE("a resized match sends none of the pictures the GPU holds again, and one told to forget sends each",
          "[game]") {
    const PictureSizes sizes{.world = HALF, .hud = PictureSize{.width = WIDTH, .height = HEIGHT}};
    const Recorded recorded;
    Match match = recorded.load();
    REQUIRE(match.show(WIDTH, HEIGHT, {}));
    Devices devices;
    match.advance(0, devices);
    match.resize(sizes);
    const MatchFrame first = match.frame();
    REQUIRE_FALSE(ops_of(first.drawn).textures.empty());
    REQUIRE_FALSE(ops_of(first.hud).textures.empty());
    const MatchFrame next = match.frame();
    CHECK(ops_of(next.hud).textures.empty());
    CHECK(ops_of(next.hud).retired.empty());

    // A zoom's next size: the targets keep what they hold.
    match.resize({.world = {.width = HALF.width + 3, .height = HALF.height + 1}, .hud = sizes.hud});
    const MatchFrame resized = match.frame();
    CHECK(ops_of(resized.drawn).retired.empty());
    CHECK(ops_of(resized.hud).textures.empty());
    for (const auto& texture : ops_of(resized.drawn).textures) {
        CHECK(std::ranges::none_of(ops_of(first.drawn).textures,
                                   [&](const auto& sent) { return sent.id == texture.id; }));
    }

    // A frame that failed to draw.
    match.forget();
    const MatchFrame again = match.frame();
    CHECK(ops_of(again.drawn).retired.size() >= ops_of(first.drawn).textures.size());
    CHECK(ops_of(again.drawn).textures.size() >= ops_of(first.drawn).textures.size());
    CHECK(ops_of(again.hud).retired.size() == ops_of(first.hud).textures.size());
    CHECK(ops_of(again.hud).textures.size() == ops_of(first.hud).textures.size());

    // A match not shown has nothing to forget.
    Match unseen = recorded.load();
    unseen.forget();
    CHECK(ops_of(unseen.frame().drawn).ops.empty());
}

TEST_CASE("a match's camera moved shows the land that far along, under a HUD that stays", "[game]") {
    constexpr std::int32_t PANNED = 48;

    const PictureSizes sizes{.world = HALF, .hud = HALF};
    const Recorded recorded;
    // A move of no pixels holds the camera too, where the match began.
    const Drawn plain = drawn(recorded, sizes, {.panned = 0});
    const Drawn moved = drawn(recorded, sizes, {.panned = PANNED});
    CHECK(same(moved.hud, plain.hud));
    CHECK(moved.palette == plain.palette);

    // The land is that many pixels to the left, pixel for pixel.
    const auto land = [](const Drawn& frame, std::int32_t x, std::int32_t y) {
        const wh::assets::Rgb colour = frame.palette.at(frame.world.at(
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(HALF.width)) + static_cast<std::size_t>(x)));
        return colour == wh::assets::test::SOIL_COLOUR || colour == wh::assets::test::TEXTURE_COLOUR ||
               colour == wh::assets::test::GRASS_COLOUR;
    };
    std::size_t of_land = 0;
    std::size_t elsewhere = 0;
    for (std::int32_t y = 0; y < HALF.height; ++y) {
        for (std::int32_t x = 0; x + PANNED < HALF.width; ++x) {
            of_land += land(moved, x, y) ? 1U : 0U;
            elsewhere += land(moved, x, y) != land(plain, x + PANNED, y) ? 1U : 0U;
        }
    }

    CHECK(of_land != 0);
    CHECK(elsewhere == 0);
    CHECK_FALSE(same(moved.world, plain.world));

    // A match not shown has no camera to move.
    Match unseen = recorded.load();
    unseen.pan_camera(PANNED, PANNED);
    CHECK(ops_of(unseen.frame().drawn).ops.empty());
}

TEST_CASE("a match whose fade in is skipped shows its first frame in full colour", "[game]") {
    const Recorded recorded;
    // any_of, not find: with clang-cl, MSVC's library does not build a find
    // of a three-byte value.
    const auto has_land = [](const wh::renderer::Palette& palette) {
        return std::ranges::any_of(palette,
                                   [](wh::assets::Rgb entry) { return entry == wh::assets::test::SOIL_COLOUR; });
    };
    Devices devices;

    // As WA shows it: black at first.
    Match faded = recorded.load();
    REQUIRE(faded.show(WIDTH, HEIGHT, {}));
    faded.advance(0, devices);
    CHECK_FALSE(has_land(faded.frame().palette));

    Match skipped = recorded.load();
    REQUIRE(skipped.show(WIDTH, HEIGHT, {}));
    skipped.skip_fade_in();
    skipped.advance(0, devices);
    const MatchFrame first = skipped.frame();
    CHECK(has_land(first.palette));

    // Over once, it is over for good.
    skipped.skip_fade_in();
    skipped.advance(FrameClock::FRAME_MS, devices);
    CHECK(has_land(skipped.frame().palette));

    // A match not shown has no fade to skip.
    Match unseen = recorded.load();
    unseen.skip_fade_in();
    CHECK(unseen.frame().palette == wh::renderer::Palette{});
}

TEST_CASE("a match drawn by SDL that keeps its colour at its end shows its last frame in full colour", "[game]") {
    constexpr std::uint64_t MOST_TIME_MS = 60ULL * 1000;
    const Recorded recorded;
    // any_of, not find: with clang-cl, MSVC's library does not build a find
    // of a three-byte value.
    const auto has_land = [](const wh::renderer::Palette& palette) {
        return std::ranges::any_of(palette,
                                   [](wh::assets::Rgb entry) { return entry == wh::assets::test::SOIL_COLOUR; });
    };
    // The colours of the recording's last frame, once its round has ended,
    // drawn by `backend`, kept in colour or not.
    const auto last_colours = [&recorded](DrawBackend backend, bool kept) {
        Match match = recorded.load();
        match.set_backend(backend);
        REQUIRE(match.show(WIDTH, HEIGHT, {}));
        if (kept) {
            match.keep_colour_at_end();
        }

        Devices devices;
        for (std::uint64_t now = 0; now <= MOST_TIME_MS && !match.end(); now += FrameClock::FRAME_MS) {
            match.advance(now, devices);
        }

        REQUIRE(match.end() == MatchEnd::ROUND_ENDED);
        CHECK(match.steps() == RECORDING_STEPS);
        return match.frame().palette;
    };

    // As WA shows it: faded to black as the round ended.
    CHECK_FALSE(has_land(last_colours(DrawBackend::SDL, false)));
    CHECK(has_land(last_colours(DrawBackend::SDL, true)));
    // The CPU draws as WA.exe does.
    CHECK_FALSE(has_land(last_colours(DrawBackend::CPU, true)));
}

TEST_CASE("a match not shown has empty frames in black", "[game]") {
    const Recorded recorded;
    Match match = recorded.load();
    Devices devices;
    match.advance(0, devices);
    match.advance(FrameClock::FRAME_MS, devices);

    const MatchFrame frame = match.frame();
    CHECK(ops_of(frame.drawn).ops.empty());
    CHECK(ops_of(frame.drawn).textures.empty());
    CHECK(frame.palette == wh::renderer::Palette{});
}

TEST_CASE("a match whose art doesn't build is not shown, and says why", "[game]") {
    const Recorded recorded;
    // The water's archive without its fill.
    recorded.game.archive("DATA\\Gfx\\Water.dir", {});
    Match match = recorded.load();

    const auto shown = match.show(WIDTH, HEIGHT, {});
    REQUIRE_FALSE(shown);
    CHECK_FALSE(shown.error().empty());
    CHECK(ops_of(match.frame().drawn).ops.empty());
}
