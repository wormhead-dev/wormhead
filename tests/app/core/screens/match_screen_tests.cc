// SPDX-License-Identifier: GPL-3.0-or-later
#include <app_access.hh>
#include <screens/match_screen.hh>
#include <screens/match_zoom.hh>
#include <screens/menu_screen.hh>
#include <screens/screen.hh>

#include <wh/app/app.hh>
#include <wh/app/game_files.hh>
#include <wh/app/settings.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/devices/stick_pointer.hh>
#include <wh/controls/events/control.hh>
#include <wh/controls/events/gamepad_axis.hh>
#include <wh/controls/events/gamepad_axis_event.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/game/world/picture_sizes.hh>
#include <wh/gpu/zoom_canvas.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sdl/window/window.hh>
#include <wh/ui/input.hh>

#include <support/builtin_schemes_program.hh>
#include <support/captured_logs.hh>
#include <support/dataset_files.hh>
#include <support/gpu_support.hh>
#include <support/installed_schemes.hh>
#include <support/level_archive_builder.hh>
#include <support/match_parting.hh>
#include <support/op_raster.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#ifndef WA_GAME_DIR
#error "WA_GAME_DIR must name the installed game"
#endif

#ifndef WH_PROTOCOL_DATASET_DIR
#error "WH_PROTOCOL_DATASET_DIR must name the repository's recordings"
#endif

namespace wagame = wh::protocol::wagame;

using wh::app::App;
using wh::app::MatchScreen;
using wh::app::MatchZoom;
using wh::app::MenuScreen;
using wh::app::Settings;
using wh::app::test::AppAccess;
using wh::assets::Rgb;
using wh::controls::Devices;
using wh::controls::GamepadAxis;
using wh::controls::GamepadAxisEvent;
using wh::controls::PointerMotion;
using wh::game::DrawBackend;
using wh::game::FrameClock;
using wh::game::LocalChoices;
using wh::game::Match;
using wh::game::MatchFrame;
using wh::game::MatchLook;
using wh::game::PictureSize;
using wh::game::PictureSizes;
using wh::gpu::zoom_view;
using wh::gpu::ZoomView;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::read_back;
using wh::gpu::testing::target_texture;
using wh::gpu::testing::wait_for;
using wh::match_setup::test::SyntheticGame;
using wh::renderer::IndexedSurface;
using wh::renderer::gpu::DropShadow;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::testing::OpRaster;
using wh::rmlui::UI;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;
using wh::sdl::GPUTexture;
using wh::sdl::PixelSize;
using wh::sdl::SwapchainTexture;
using wh::sdl::Visibility;
using wh::ui::ActionChanged;
using wh::ui::Event;
using wh::ui::Key;
using wh::ui::KeyChanged;
using wh::ui::PointerMoved;
using wh::ui::PointerWheel;
using wh::ui::UIAction;

namespace {

constexpr PixelSize SIZE{.width = 320, .height = 240};
constexpr PixelSize LARGER{.width = 400, .height = 300};
// A screen whose sides two doesn't divide, a pixel larger than SIZE.
constexpr PixelSize UNEVEN{.width = 321, .height = 241};
// A stick pushed as far as it goes.
constexpr std::int16_t STICK_EDGE = 32767;
// Red, green, blue and alpha a pixel, in that order.
constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr std::size_t CHANNELS = 4;
constexpr std::uint8_t OPAQUE = 255;
// The match's screen is back from black well within a second.
constexpr std::uint64_t FADED_IN_MS = 1000;
// A zoom moved by a few notches has settled well within half a second.
constexpr std::uint64_t EASED_MS = 25 * FrameClock::FRAME_MS;
// The pictures drawn on the CPU have no drop shadow, so the screens shown
// beside them have none either.
constexpr MatchLook UNSHADED{.drop_shadow = false, .lighting = false, .particles = false, .bloom = false};
// The detail level whose sky is the gradient's colours in bands.
constexpr std::int32_t BANDED_SKY = 2;

// One of the repository's recordings on a game folder the test writes, which
// plays anywhere.
struct Recorded {
    Recorded() { wh::testing::install_match_files(game); }

    [[nodiscard]] Match load() const {
        return Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", game.folder().root(),
                           wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            .value();
    }

    // The recording with only its first `kept` commands, which run out
    // before its round ends, written beside the game folder's files.
    [[nodiscard]] Match load_cut(std::size_t kept) const {
        auto file =
            wagame::parse(wh::sim::testing::file_bytes(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame")).value();
        const auto header = wagame::parse_header(file.header, file.container_format).value();
        const auto stream = wagame::replay_stream(file.container_format, header.prefix);
        auto commands = wagame::decode_body(file.body, stream).value();
        REQUIRE(commands.size() > kept);
        commands.resize(kept);
        file.body = wagame::encode_body(commands, stream).value();
        const std::vector<std::uint8_t> bytes = wagame::write(file);
        const std::filesystem::path cut = game.folder().root() / "cut.WAgame";
        std::ofstream(cut, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return Match::load(cut, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                           wh::controls::default_bindings())
            .value();
    }

    // A match of two teams this machine plays, on the same folder.
    [[nodiscard]] Match start() const {
        constexpr std::uint32_t MAP_SEED = 1234;

        LocalChoices chosen{.scheme = wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()),
                            .teams = {},
                            .map = wh::game::seeded_map(MAP_SEED),
                            .rolling_seed = 1};
        for (std::int8_t team = 0; team < 2; ++team) {
            wh::assets::Team saved;
            saved.name = wh::assets::make_team_name(std::format("Team {}", team));
            REQUIRE(chosen.teams.add(saved, team));
        }

        return Match::start(chosen, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                            wh::controls::default_bindings())
            .value();
    }

    SyntheticGame game;
};

// An offline match WA recorded, in the installed game; none without the
// game's files.
std::optional<Match> installed_match() {
    constexpr std::string_view RECORDING = "2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame";
    const std::filesystem::path file = std::filesystem::path(WA_GAME_DIR) / "User" / "Games" / RECORDING;
    if (!wh::app::has_game_files(WA_GAME_DIR) || !std::filesystem::is_regular_file(file)) {
        return std::nullopt;
    }

    return Match::load(file, WA_GAME_DIR, wh::testing::installed_builtin_schemes(), wh::controls::default_bindings())
        .value();
}

// A texture the screen draws on as on the swapchain's.
GPUTexture make_target(const GPU& gpu, const PixelSize& size) {
    return target_texture(gpu, FORMAT, size.width, size.height);
}

// `target` as the screen of `size` pixels a frame draws on.
SwapchainTexture screen_of(const GPUTexture& target, const PixelSize& size) {
    return {.texture = target.get(),
            .width = static_cast<std::uint32_t>(size.width),
            .height = static_cast<std::uint32_t>(size.height)};
}

// The trigger `axis` pulled past half way, or let go, and `screen` told.
void pull(MatchScreen& screen, Devices& devices, GamepadAxis axis, bool pulled) {
    constexpr std::int16_t PULLED = 30000;
    devices.apply(GamepadAxisEvent{.gamepad = 0, .axis = axis, .value = pulled ? PULLED : std::int16_t{0}});
    screen.hold_zoom(devices);
}

// A trigger pulled and let go at once.
auto pulled(GamepadAxis trigger) {
    return [trigger](MatchScreen& screen, Devices& devices) {
        pull(screen, devices, trigger, true);
        pull(screen, devices, trigger, false);
    };
}

constexpr auto NOTHING_ZOOMS = [](MatchScreen& /*screen*/, Devices& /*devices*/) {};

// The right trigger pulled and let go `notches` times: the zoom stepped as
// many notches in, as the wheel turned as far steps it, with no interface
// for the wheel to come through.
void zoomed_in(MatchScreen& screen, std::int32_t notches) {
    Devices devices;
    for (std::int32_t notch = 0; notch < notches; ++notch) {
        pulled(GamepadAxis::RIGHT_TRIGGER)(screen, devices);
    }
}

// The match played from `from_ms` for `time_ms` of the app's time, each
// frame drawn on `target`.
void play(MatchScreen& screen, const GPU& gpu, const GPUTexture& target, const PixelSize& size, std::uint64_t from_ms,
          std::uint64_t time_ms) {
    Devices devices;
    for (std::uint64_t now = from_ms; now <= from_ms + time_ms; now += FrameClock::FRAME_MS) {
        screen.advance(now, devices);
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(screen.draw(gpu.device, commands, screen_of(target, size)));
        must(commands.submit());
        wait_for(gpu);
    }
}

// The match's frames due after `from_ms` and before `to_ms` played, none
// drawn.
void played_to(MatchScreen& screen, std::uint64_t from_ms, std::uint64_t to_ms) {
    Devices devices;
    for (std::uint64_t now = from_ms + FrameClock::FRAME_MS; now < to_ms; now += FrameClock::FRAME_MS) {
        screen.advance(now, devices);
    }
}

// The match played to FADED_IN_MS of the app's time, its first frame and
// its last drawn on `target` and none between: a large screen's frames take
// their time.
void play_ends(MatchScreen& screen, const GPU& gpu, const GPUTexture& target, const PixelSize& size) {
    play(screen, gpu, target, size, 0, 0);
    played_to(screen, 0, FADED_IN_MS);
    play(screen, gpu, target, size, FADED_IN_MS, 0);
}

// A match this machine plays with `bindings`, faded in on `target` after
// `zoom` given its screen and the devices.
std::vector<std::uint8_t> zoomed_live(const Recorded& recorded, const GPU& gpu, const GPUTexture& target,
                                      const wh::controls::BindingSet& bindings, const auto& zoom) {
    MatchScreen screen = must(MatchScreen::create(recorded.start(), gpu.device, FORMAT, SIZE, {}));
    REQUIRE(screen.match().live());
    screen.set_bindings(bindings);
    Devices devices;
    zoom(screen, devices);
    play_ends(screen, gpu, target, SIZE);
    return read_back(gpu, target.get(), SIZE.width, SIZE.height, CHANNELS);
}

// How many of the target's pixels are the written land's: its colours as
// WA.exe draws them, or under the lighting's default ambient.
std::size_t land_pixels(const GPU& gpu, const GPUTexture& target, const PixelSize& size) {
    const std::vector<std::uint8_t> bytes = read_back(gpu, target.get(), size.width, size.height, CHANNELS);
    const auto lit = [](const Rgb& colour) {
        return Rgb{.red = static_cast<std::uint8_t>((colour.red * 208) / 256),
                   .green = static_cast<std::uint8_t>((colour.green * 208) / 256),
                   .blue = static_cast<std::uint8_t>((colour.blue * 224) / 256)};
    };
    const Rgb soil{wh::assets::test::SOIL_COLOUR};
    const Rgb texture{wh::assets::test::TEXTURE_COLOUR};
    std::size_t count = 0;
    for (std::size_t pixel = 0; pixel + CHANNELS <= bytes.size(); pixel += CHANNELS) {
        const Rgb colour{.red = bytes[pixel], .green = bytes[pixel + 1], .blue = bytes[pixel + 2]};
        if (colour == soil || colour == texture || colour == lit(soil) || colour == lit(texture)) {
            ++count;
        }
    }

    return count;
}

// What the drop shadow changed of a match's picture: the pixels it made
// darker by its part, those it changed otherwise, and the land's pixels with
// it and without.
struct Shaded {
    std::size_t darker = 0;
    std::size_t otherwise = 0;
    std::size_t land = 0;
    std::size_t land_without = 0;
};

// The match `load` gives, played to FADED_IN_MS with `look` and its drop
// shadow and without the shadow (play_ends), the two pictures compared.
template <typename Load>
Shaded play_shaded(const GPU& gpu, const Load& load, MatchLook look = {}) {
    constexpr DropShadow SHADOW;
    constexpr std::uint32_t WHOLE = 256;
    constexpr std::size_t COLOURS = 3;
    look.drop_shadow = false;
    look.lighting = false;
    look.particles = false;
    look.bloom = false;
    MatchScreen plain = must(MatchScreen::create(load(), gpu.device, FORMAT, SIZE, look));
    look.drop_shadow = true;
    MatchScreen shaded = must(MatchScreen::create(load(), gpu.device, FORMAT, SIZE, look));
    const GPUTexture plain_target = make_target(gpu, SIZE);
    const GPUTexture shaded_target = make_target(gpu, SIZE);
    play_ends(plain, gpu, plain_target, SIZE);
    play_ends(shaded, gpu, shaded_target, SIZE);

    const std::vector<std::uint8_t> as_is = read_back(gpu, plain_target.get(), SIZE.width, SIZE.height, CHANNELS);
    const std::vector<std::uint8_t> drawn = read_back(gpu, shaded_target.get(), SIZE.width, SIZE.height, CHANNELS);
    REQUIRE(as_is.size() == drawn.size());
    Shaded result{.land = land_pixels(gpu, shaded_target, SIZE), .land_without = land_pixels(gpu, plain_target, SIZE)};
    for (std::size_t pixel = 0; pixel + CHANNELS <= as_is.size(); pixel += CHANNELS) {
        bool same = true;
        bool kept_part = true;
        for (std::size_t channel = 0; channel < COLOURS; ++channel) {
            const std::uint32_t was = as_is[pixel + channel];
            const std::uint32_t now = drawn[pixel + channel];
            same = same && now == was;
            kept_part = kept_part && now == (was * SHADOW.kept) / WHOLE;
        }

        result.darker += !same && kept_part ? 1 : 0;
        result.otherwise += !same && !kept_part ? 1 : 0;
    }

    return result;
}

std::size_t pixels(const PixelSize& size) {
    return static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height);
}

// The pages a screen takes its input beside, on a window that isn't shown.
struct Pages {
    explicit Pages(const GPU& gpu)
        : window(must(wh::sdl::create_window("wh-app-core-tests", SIZE.width, SIZE.height, wh::sdl::WindowState::NORMAL,
                                             wh::sdl::WindowMode::WINDOWED)))
        , swapchain(must(wh::sdl::create_swapchain(gpu.device, window)))
        , ui(must(UI::create(gpu.device, swapchain))) {}

    wh::sdl::Window window;
    wh::sdl::Swapchain swapchain;
    UI ui;
};

// A frame of the match at `now_ms` drawn on a target of `size`, as its
// pixels' bytes.
std::vector<std::uint8_t> frame_at(MatchScreen& screen, const GPU& gpu, const PixelSize& size, std::uint64_t now_ms) {
    const GPUTexture target = make_target(gpu, size);
    play(screen, gpu, target, size, now_ms, 0);
    return read_back(gpu, target.get(), size.width, size.height, CHANNELS);
}

// Whether two frames are the same, as a whole: a check that fails prints no
// frame's bytes.
bool same(const std::vector<std::uint8_t>& frame, const std::vector<std::uint8_t>& other) { return frame == other; }

// `ops` run on the CPU into a picture of `size`, as its indices row by row.
std::vector<std::uint8_t> run(OpRaster& raster, IndexedSurface& picture, const FrameOps& ops) {
    raster.run(ops, picture);
    std::vector<std::uint8_t> indices;
    for (std::int32_t y = 0; y < picture.height(); ++y) {
        for (std::int32_t x = 0; x < picture.width(); ++x) {
            indices.push_back(picture.at(x, y));
        }
    }

    return indices;
}

// A zoom stepped by `notches` before the match's first frame, and eased on
// to FADED_IN_MS as its screen's is.
MatchZoom zoomed_by(std::int32_t notches) {
    MatchZoom zoom;
    zoom.step(notches);
    for (std::uint64_t now = 0; now <= FADED_IN_MS; now += FrameClock::FRAME_MS) {
        zoom.advance(now);
    }

    return zoom;
}

// A frame the CPU draws of the recording: on a screen of `size`, zoomed as
// `zoom` is at FADED_IN_MS.
struct Shot {
    PixelSize size;
    MatchZoom zoom;
};

// The recording's camera moved by the stick at `at_ms`, if it is.
struct Scrolled {
    PointerMotion moved{};
    std::uint64_t at_ms = 0;
};

// What screens show of one load of the recording at FADED_IN_MS, drawn on
// the CPU: its first frame on a screen of the first shot's size, unzoomed,
// as the zoom eases from there, then each of `shots` in turn, as one screen
// drawn at their sizes one after another shows them. A zoomed shot is the
// world's picture drawn the view's times as large, and the view's crop of
// it spread over the screen, filtered as the GPU does, under the HUD's at
// the screen's own pixels. Red, green, blue and alpha a pixel.
std::vector<std::vector<std::uint8_t>> shown_on_cpu(const Recorded& recorded, const std::vector<Shot>& shots,
                                                    const Scrolled& scrolled = {}) {
    REQUIRE_FALSE(shots.empty());
    const PixelSize& first = shots.front().size;
    Match match = recorded.load();
    must(match.show(first.width, first.height, {}));

    IndexedSurface first_picture(first.width, first.height);
    OpRaster world_raster;
    OpRaster hud_raster;
    // The first frame and the last are drawn, as the screen's are.
    Devices devices;
    match.advance(0, devices);
    world_raster.run(std::get<FrameOps>(match.frame().drawn), first_picture);
    for (std::uint64_t now = FrameClock::FRAME_MS; now <= FADED_IN_MS; now += FrameClock::FRAME_MS) {
        match.advance(now, devices);
        if (now == scrolled.at_ms && scrolled.moved != PointerMotion{}) {
            match.pan_camera(scrolled.moved.dx, scrolled.moved.dy);
        }
    }

    PictureSizes sizes{.world = {.width = first.width, .height = first.height}, .hud = std::nullopt};
    std::vector<std::vector<std::uint8_t>> shown;
    for (const Shot& shot : shots) {
        const PixelSize& size = shot.size;
        const MatchZoom& zoom = shot.zoom;
        const ZoomView view = zoom_view(size, zoom.scale());
        const PictureSize world{.width = view.picture.width, .height = view.picture.height};
        PictureSizes now{.world = world, .hud = std::nullopt};
        if (zoom.zoomed()) {
            now.hud = PictureSize{.width = size.width, .height = size.height};
        }

        if (now != sizes) {
            match.resize(now);
            sizes = now;
        }

        IndexedSurface world_picture(world.width, world.height);
        IndexedSurface hud_picture(size.width, size.height);
        std::ranges::fill(hud_picture.bytes(), PictureSizes::HUD_CLEAR);
        const MatchFrame frame = match.frame();
        const std::vector<std::uint8_t> of_world = run(world_raster, world_picture, std::get<FrameOps>(frame.drawn));
        const std::vector<std::uint8_t> of_hud =
            run(hud_raster, hud_picture, frame.hud ? std::get<FrameOps>(*frame.hud) : FrameOps{});
        // Zoomed, the picture shows both: a HUD, and a world under it.
        REQUIRE(std::ranges::contains(of_hud, PictureSizes::HUD_CLEAR));
        REQUIRE(std::ranges::all_of(of_hud, [](std::uint8_t index) { return index == PictureSizes::HUD_CLEAR; }) !=
                zoom.zoomed());

        // The world's colour at a pixel of the canvas, drawn `times` as large.
        const auto canvas = [&](std::int32_t x, std::int32_t y) {
            const std::int32_t world_x = std::clamp(x, 0, (world.width * view.times) - 1) / view.times;
            const std::int32_t world_y = std::clamp(y, 0, (world.height * view.times) - 1) / view.times;
            return frame.palette.at(
                of_world.at((static_cast<std::size_t>(world_y) * static_cast<std::size_t>(world.width)) +
                            static_cast<std::size_t>(world_x)));
        };
        const double across = static_cast<double>(view.crop.right - view.crop.left) / size.width;
        const double down = static_cast<double>(view.crop.bottom - view.crop.top) / size.height;
        std::vector<std::uint8_t>& pixels = shown.emplace_back();
        for (std::int32_t y = 0; y < size.height; ++y) {
            for (std::int32_t x = 0; x < size.width; ++x) {
                const std::uint8_t on_hud = of_hud.at(
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(size.width)) + static_cast<std::size_t>(x));
                if (on_hud != PictureSizes::HUD_CLEAR) {
                    const Rgb colour = frame.palette.at(on_hud);
                    pixels.insert(pixels.end(), {colour.red, colour.green, colour.blue, OPAQUE});
                    continue;
                }

                const double from_x = view.crop.left + ((x + 0.5) * across) - 0.5;
                const double from_y = view.crop.top + ((y + 0.5) * down) - 0.5;
                const auto left = static_cast<std::int32_t>(std::floor(from_x));
                const auto top = static_cast<std::int32_t>(std::floor(from_y));
                const double right_part = from_x - left;
                const double bottom_part = from_y - top;
                const auto channel = [&](std::uint8_t Rgb::* part) {
                    const double upper =
                        (canvas(left, top).*part * (1.0 - right_part)) + (canvas(left + 1, top).*part * right_part);
                    const double lower = (canvas(left, top + 1).*part * (1.0 - right_part)) +
                                         (canvas(left + 1, top + 1).*part * right_part);
                    return static_cast<std::uint8_t>(
                        std::lround((upper * (1.0 - bottom_part)) + (lower * bottom_part)));
                };
                pixels.insert(pixels.end(), {channel(&Rgb::red), channel(&Rgb::green), channel(&Rgb::blue), OPAQUE});
            }
        }
    }

    return shown;
}

// The most two frames' channels are apart, the whole range for frames of
// other sizes. A frame filtered by the GPU may round each a step otherwise.
std::int32_t most_apart(const std::vector<std::uint8_t>& frame, const std::vector<std::uint8_t>& other) {
    constexpr std::int32_t ALL = 256;
    if (frame.size() != other.size()) {
        return ALL;
    }

    std::int32_t most = 0;
    for (std::size_t at = 0; at < frame.size(); ++at) {
        most = std::max(most, std::abs(frame[at] - other[at]));
    }

    return most;
}

// A frame of `size` written to `path` as a picture, red, green and blue
// a pixel.
void write_picture(const std::filesystem::path& path, const PixelSize& size, const std::vector<std::uint8_t>& frame) {
    constexpr std::size_t COLOURS = 3;
    std::string colours;
    for (std::size_t at = 0; at < frame.size(); ++at) {
        if (at % CHANNELS < COLOURS) {
            colours.push_back(static_cast<char>(frame[at]));
        }
    }

    std::ofstream(path, std::ios::binary) << std::format("P6\n{} {}\n{}\n", size.width, size.height, OPAQUE) << colours;
}

// Whether two frames of `size` are at most `most` apart (most_apart). Frames
// further apart are kept in the temporary folder as pictures named for
// `name`, with a third white where they differ, so a failure on another
// machine shows what differs; frames close enough leave nothing.
bool close_or_kept(std::string_view name, const PixelSize& size, const std::vector<std::uint8_t>& frame,
                   const std::vector<std::uint8_t>& other, std::int32_t most) {
    const std::int32_t apart = most_apart(frame, other);
    UNSCOPED_INFO("the frames are " << apart << " apart at most, " << most << " allowed");
    if (apart <= most || frame.size() != other.size()) {
        return apart <= most;
    }

    std::vector<std::uint8_t> differs(frame.size());
    for (std::size_t at = 0; at < frame.size(); ++at) {
        differs[at] = frame[at] == other[at] ? 0 : OPAQUE;
    }

    const std::filesystem::path folder = std::filesystem::temp_directory_path();
    const std::string stem = std::format("wormhead-{}-{}x{}", name, size.width, size.height);
    write_picture(folder / (stem + "-shown.ppm"), size, frame);
    write_picture(folder / (stem + "-expected.ppm"), size, other);
    write_picture(folder / (stem + "-differs.ppm"), size, differs);
    UNSCOPED_INFO("the frames are kept as " << (folder / stem).string() << "-*.ppm");
    return false;
}

}  // namespace

TEST_CASE("a match screen plays its match on the app's time", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, {}));
    Devices devices;
    screen.advance(0, devices);
    screen.advance(FrameClock::FRAME_MS * 2, devices);
    CHECK(screen.match().steps() == 2);
}

TEST_CASE("a match screen draws its match over the whole screen", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, {}));
    const GPUTexture target = make_target(gpu, SIZE);
    play(screen, gpu, target, SIZE, 0, FADED_IN_MS);
    CHECK(land_pixels(gpu, target, SIZE) > pixels(SIZE) / 10);
}

TEST_CASE("a match screen with the drop shadow darkens the sky behind the land by the shadow's part, and nothing else",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // At detail 2 the sky is the gradient's colour in bands over the whole
    // map. At the most detail the test's gradient is a strip two rows tall
    // and the rest of the sky black, which the shadow leaves black.
    const Recorded recorded;
    const GPU gpu = make_gpu();
    const Shaded shaded = play_shaded(gpu, [&] { return recorded.load(); }, {.detail = BANDED_SKY});
    CHECK(shaded.darker > 0);
    CHECK(shaded.otherwise == 0);
    CHECK(shaded.land == shaded.land_without);
}

TEST_CASE("a match screen drawn by the CPU shows it as the GPU does without the drop shadow, and back with it",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The sky in bands, which the drop shadow darkens behind the land.
    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen plain = must(MatchScreen::create(
        recorded.load(), gpu.device, FORMAT, SIZE,
        {.detail = BANDED_SKY, .drop_shadow = false, .lighting = false, .particles = false, .bloom = false}));
    MatchScreen on_cpu = must(MatchScreen::create(
        recorded.load(), gpu.device, FORMAT, SIZE,
        {.detail = BANDED_SKY, .drop_shadow = true, .lighting = false, .particles = false, .bloom = false}));
    REQUIRE(on_cpu.set_backend(gpu.device, DrawBackend::CPU));
    const GPUTexture plain_target = make_target(gpu, SIZE);
    const GPUTexture cpu_target = make_target(gpu, SIZE);
    const auto read = [&](const GPUTexture& target) {
        return read_back(gpu, target.get(), SIZE.width, SIZE.height, CHANNELS);
    };
    play_ends(plain, gpu, plain_target, SIZE);
    play_ends(on_cpu, gpu, cpu_target, SIZE);
    CHECK(read(cpu_target) == read(plain_target));
    CHECK(land_pixels(gpu, cpu_target, SIZE) > pixels(SIZE) / 10);

    // Back on the GPU, which holds none of the match's pictures yet, with
    // the shadow the player keeps on.
    REQUIRE(on_cpu.set_backend(gpu.device, DrawBackend::SDL));
    play(plain, gpu, plain_target, SIZE, FADED_IN_MS + FrameClock::FRAME_MS, FrameClock::FRAME_MS);
    play(on_cpu, gpu, cpu_target, SIZE, FADED_IN_MS + FrameClock::FRAME_MS, FrameClock::FRAME_MS);
    CHECK(read(cpu_target) != read(plain_target));
    CHECK(land_pixels(gpu, cpu_target, SIZE) == land_pixels(gpu, plain_target, SIZE));
}

TEST_CASE("a match set to the CPU before its screen is made is drawn by the CPU from its first frame", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen plain = must(MatchScreen::create(
        recorded.load(), gpu.device, FORMAT, SIZE,
        {.detail = BANDED_SKY, .drop_shadow = false, .lighting = false, .particles = false, .bloom = false}));
    Match match = recorded.load();
    match.set_backend(DrawBackend::CPU);
    MatchScreen on_cpu =
        must(MatchScreen::create(std::move(match), gpu.device, FORMAT, SIZE,
                                 {.detail = BANDED_SKY, .drop_shadow = true, .lighting = true, .particles = true}));
    const GPUTexture plain_target = make_target(gpu, SIZE);
    const GPUTexture cpu_target = make_target(gpu, SIZE);
    play(plain, gpu, plain_target, SIZE, 0, FADED_IN_MS);
    play(on_cpu, gpu, cpu_target, SIZE, 0, FADED_IN_MS);
    CHECK(read_back(gpu, cpu_target.get(), SIZE.width, SIZE.height, CHANNELS) ==
          read_back(gpu, plain_target.get(), SIZE.width, SIZE.height, CHANNELS));
    CHECK(land_pixels(gpu, cpu_target, SIZE) > pixels(SIZE) / 10);
}

TEST_CASE("a match screen shows the blast's lighting, particles and global illumination independently", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // On the synthetic game folder the long recording has a blast in view
    // at this step, with both a flash and particles.
    constexpr std::uint64_t BLAST_MS = 29'500;
    const Recorded recorded;
    const GPU gpu = make_gpu();

    struct Sky {
        std::vector<std::uint8_t> pixels;
        std::int32_t width = 0;
        std::int32_t height = 0;
        std::int32_t stride = 0;
        std::int32_t left = 0;
        std::int32_t top = 0;
        std::uint64_t revision = 0;
    };

    struct Shot {
        std::vector<std::uint8_t> frame;
        std::optional<std::string> fallback;
        std::optional<std::string> gi_fallback;
        Sky sky;
    };

    const auto picture = [&](bool lighting, bool particles, bool global_illumination = false,
                             bool zoomed = false) -> Shot {
        Match match = must(Match::load(
            WH_PROTOCOL_DATASET_DIR "/offline-500-long.WAgame", recorded.game.folder().root(),
            wh::testing::folder_builtin_schemes(recorded.game.folder().root()), wh::controls::default_bindings()));
        MatchLook look = UNSHADED;
        look.lighting = lighting;
        look.particles = particles;
        look.global_illumination = global_illumination;
        MatchScreen screen = must(MatchScreen::create(std::move(match), gpu.device, FORMAT, SIZE, look));
        if (zoomed) {
            // One notch keeps the blast's light in the zoomed view.
            zoomed_in(screen, 1);
        }

        Devices devices;
        screen.advance(0, devices);
        played_to(screen, 0, BLAST_MS);
        Shot shot{.frame = frame_at(screen, gpu, SIZE, BLAST_MS),
                  .fallback = screen.fallback_reason(),
                  .gi_fallback = screen.global_illumination_fallback_reason(),
                  .sky = {}};
        if (global_illumination) {
            const wh::game::MatchFrame drawn = AppAccess::frame(screen);
            const auto& sky = drawn.effects.sky;
            shot.sky = {.pixels = {sky.pixels.begin(), sky.pixels.end()},
                        .width = sky.width,
                        .height = sky.height,
                        .stride = sky.stride,
                        .left = sky.left,
                        .top = sky.top,
                        .revision = sky.revision};
        }

        return shot;
    };

    const auto plain = picture(false, false);
    const auto lit = picture(true, false);
    const auto dust = picture(false, true);
    CHECK_FALSE(std::ranges::equal(plain.frame, lit.frame));
    CHECK_FALSE(std::ranges::equal(plain.frame, dust.frame));
    CHECK_FALSE(std::ranges::equal(lit.frame, dust.frame));

    // Global illumination works with the ordinary lighting off, in the
    // unzoomed and zoomed picture paths, and differs from ordinary lighting.
    const auto radiant = picture(false, false, true);
    CHECK_FALSE(std::ranges::equal(plain.frame, radiant.frame));
    CHECK_FALSE(std::ranges::equal(lit.frame, radiant.frame));
    CHECK_FALSE(radiant.fallback);
    CHECK_FALSE(radiant.gi_fallback);
    // With both switches on, global illumination replaces ordinary lighting
    // and draws the same picture as global illumination alone.
    const auto both = picture(true, false, true);
    CHECK(std::ranges::equal(both.frame, radiant.frame));
    CHECK_FALSE(both.fallback);
    CHECK_FALSE(both.gi_fallback);
    const auto zoomed = picture(false, false, false, true);
    const auto zoomed_lit = picture(true, false, false, true);
    const auto zoomed_radiant = picture(false, false, true, true);
    CHECK_FALSE(std::ranges::equal(zoomed.frame, zoomed_radiant.frame));
    CHECK_FALSE(std::ranges::equal(zoomed_lit.frame, zoomed_radiant.frame));
    CHECK_FALSE(zoomed_radiant.fallback);
    CHECK_FALSE(zoomed_radiant.gi_fallback);
    // The zoomed world draws with the same map-anchored terrain mask in its
    // effect inputs, with the anchor shifted for its smaller picture.
    CHECK_FALSE(radiant.sky.pixels.empty());
    CHECK_FALSE(zoomed_radiant.sky.pixels.empty());
    CHECK(zoomed_radiant.sky.width == radiant.sky.width);
    CHECK(zoomed_radiant.sky.height == radiant.sky.height);
    CHECK(zoomed_radiant.sky.stride == radiant.sky.stride);
    CHECK(zoomed_radiant.sky.revision == radiant.sky.revision);
    CHECK(std::ranges::equal(zoomed_radiant.sky.pixels, radiant.sky.pixels));
    CHECK(zoomed_radiant.sky.left > radiant.sky.left);
    CHECK(zoomed_radiant.sky.top > radiant.sky.top);
    const auto zoomed_both = picture(true, false, true, true);
    CHECK(std::ranges::equal(zoomed_both.frame, zoomed_radiant.frame));
    CHECK_FALSE(zoomed_both.fallback);
    CHECK_FALSE(zoomed_both.gi_fallback);
}

TEST_CASE("a match screen follows the size of the screen it draws on", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, {}));
    const GPUTexture target = make_target(gpu, SIZE);
    play(screen, gpu, target, SIZE, 0, FADED_IN_MS);

    const GPUTexture larger = make_target(gpu, LARGER);
    play(screen, gpu, larger, LARGER, FADED_IN_MS, FrameClock::FRAME_MS);
    CHECK(land_pixels(gpu, larger, LARGER) > pixels(LARGER) / 10);
    // And back, on a target that holds none of the pictures again.
    play(screen, gpu, target, SIZE, FADED_IN_MS + (2 * FrameClock::FRAME_MS), FrameClock::FRAME_MS);
    CHECK(land_pixels(gpu, target, SIZE) > pixels(SIZE) / 10);
}

TEST_CASE("a match screen draws on through one size after another", "[app]") {
    // A pixel, odd sizes, and one wider and taller than the map, which has
    // margins.
    constexpr PixelSize PIXEL{.width = 1, .height = 1};
    constexpr PixelSize ODD{.width = 333, .height = 217};
    constexpr PixelSize PAST_THE_MAP{.width = 2048, .height = 800};
    constexpr std::uint64_t EACH_MS = 3 * FrameClock::FRAME_MS;

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, {}));
    std::uint64_t now = 0;
    for (const PixelSize& size : {SIZE, PIXEL, ODD, PAST_THE_MAP, PIXEL, LARGER, ODD, SIZE}) {
        const GPUTexture target = make_target(gpu, size);
        play(screen, gpu, target, size, now, now == 0 ? FADED_IN_MS : EACH_MS);
        now += (now == 0 ? FADED_IN_MS : EACH_MS) + FrameClock::FRAME_MS;
        if (size.width > 1) {
            CAPTURE(size.width, size.height);
            CHECK(land_pixels(gpu, target, size) > pixels(size) / 10);
        }
    }

    CHECK(wh::testing::warnings_besides_start(logs).empty());
}

TEST_CASE("a match screen draws nothing on a screen without a texture, and plays on", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, {}));
    Devices devices;
    screen.advance(0, devices);
    screen.advance(FrameClock::FRAME_MS, devices);
    // A minimized window's frame.
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    CHECK(screen.draw(gpu.device, commands, {}));
    must(commands.submit());
    CHECK(screen.match().steps() == 1);

    const GPUTexture target = make_target(gpu, SIZE);
    play(screen, gpu, target, SIZE, FrameClock::FRAME_MS, FADED_IN_MS);
    CHECK(land_pixels(gpu, target, SIZE) > pixels(SIZE) / 10);
}

TEST_CASE("a screen no target can be made for leaves the match at the size it had, with one warning", "[app]") {
    // No target has no pixels.
    constexpr PixelSize NO_SIZE{.width = 0, .height = 0};

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, {}));
    const GPUTexture target = make_target(gpu, SIZE);
    play(screen, gpu, target, SIZE, 0, FADED_IN_MS);

    const wh::testing::CapturedLogs logs;
    play(screen, gpu, target, NO_SIZE, FADED_IN_MS, FrameClock::FRAME_MS);
    const auto warnings = logs.warnings();
    REQUIRE(warnings.size() == 1);
    CHECK(warnings.front().text ==
          "the match isn't drawn at 0 by 0, so it stays at 320 by 240: an index target needs a width and a height");

    // The screen's own size again needs no new target.
    play(screen, gpu, target, SIZE, FADED_IN_MS + (2 * FrameClock::FRAME_MS), FrameClock::FRAME_MS);
    CHECK(land_pixels(gpu, target, SIZE) > pixels(SIZE) / 10);
    CHECK(logs.warnings().size() == 1);
}

TEST_CASE("Escape and B leave a recorded match, and nothing else does", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    Pages pages(gpu);
    UI& ui = pages.ui;
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, {}));

    CHECK_FALSE(screen.apply_input(KeyChanged{.key = Key::A, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::ACCEPT, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(PointerMoved{}, ui));
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true, .repeat = true}, ui));
    CHECK_FALSE(screen.left());
    // The wheel is the match's, for its zoom; the triggers zoom it from the
    // devices, where the bindings put the zoom.
    CHECK(screen.apply_input(PointerWheel{.y = 1.0F}, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::NEXT_SECTION, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::PREVIOUS_SECTION, .down = true}, ui));
    CHECK_FALSE(screen.left());

    const auto [press, release] = GENERATE(std::pair(Event{KeyChanged{.key = Key::ESCAPE, .down = true}},
                                                     Event{KeyChanged{.key = Key::ESCAPE, .down = false}}),
                                           std::pair(Event{ActionChanged{.action = UIAction::BACK, .down = true}},
                                                     Event{ActionChanged{.action = UIAction::BACK, .down = false}}));
    // A release alone, as after the press that left the menu, leaves nothing.
    CHECK(screen.apply_input(release, ui));
    CHECK_FALSE(screen.left());
    CHECK(screen.apply_input(press, ui));
    CHECK(screen.left());
    CHECK(screen.apply_input(release, ui));
    CHECK(screen.left());
}

TEST_CASE("a recorded match is left once it has ended, cut short too, and one the sim can't step stays", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint64_t MOST_TIME_MS = 60ULL * 60 * 1000;
    constexpr std::uint64_t BIG_STEP_MS = FrameClock::MOST_GAP_MS / FrameClock::FRAME_MS * FrameClock::FRAME_MS;

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen played = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, {}));
    Devices devices;
    std::uint64_t now = 0;
    for (; now <= MOST_TIME_MS && !played.match().end(); now += BIG_STEP_MS) {
        CHECK_FALSE(played.left());
        played.advance(now, devices);
    }

    REQUIRE(played.match().end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(played.left());

    // A recording whose commands run out before its round ends plays on
    // until the engine stops it, and is left then too.
    constexpr std::size_t CUT_COMMANDS = 100;
    MatchScreen cut = must(MatchScreen::create(recorded.load_cut(CUT_COMMANDS), gpu.device, FORMAT, SIZE, {}));
    for (now = 0; now <= MOST_TIME_MS && !cut.match().end(); now += BIG_STEP_MS) {
        CHECK_FALSE(cut.left());
        cut.advance(now, devices);
    }

    REQUIRE(cut.match().end() == wh::game::MatchEnd::RECORDING_ENDED);
    CHECK(cut.left());

    // Without the sprites' timings the sim stops at its first step: the
    // match stays on that step's picture.
    const wh::testing::CapturedLogs logs;
    const Recorded unported;
    unported.game.archive("DATA\\Gfx\\Gfx.dir", wh::match_setup::test::gfx_records());
    MatchScreen stopped = must(MatchScreen::create(unported.load(), gpu.device, FORMAT, SIZE, {}));
    stopped.advance(0, devices);
    stopped.advance(FrameClock::FRAME_MS, devices);
    REQUIRE(stopped.match().end() == wh::game::MatchEnd::UNPORTED_STEP);
    CHECK_FALSE(stopped.left());
}

TEST_CASE("in a match this machine plays B and Escape are the game's, and the pause menu's control opens its menu",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    Pages pages(gpu);
    UI& ui = pages.ui;
    MatchScreen screen = must(MatchScreen::create(recorded.start(), gpu.device, FORMAT, SIZE, {}));
    REQUIRE(screen.match().live());

    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::BACK, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::BACK, .down = false}, ui));
    CHECK_FALSE(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK_FALSE(screen.left());

    // Escape, WA's pause menu key, in the devices the game reads, opens the
    // game's Escape menu, and the match stays.
    Devices devices;
    static_cast<void>(devices.apply(wh::controls::KeyEvent{.key = wh::controls::Key::ESCAPE, .down = true}));
    for (std::uint64_t now = 0; now <= FADED_IN_MS && screen.match().escape_menu() == wh::game::EscapeMenuShown::NONE;
         now += FrameClock::FRAME_MS) {
        screen.advance(now, devices);
    }

    CHECK(screen.match().escape_menu() == wh::game::EscapeMenuShown::MENU);
    CHECK_FALSE(screen.left());
}

namespace {

// A match this machine plays with the default bindings, faded in after a
// zoom: each test of the triggers compares two of them, a match being slow
// to start.
struct TriggersZoom {
    [[nodiscard]] std::vector<std::uint8_t> shown(const auto& zoom) const {
        return zoomed_live(recorded, gpu, target, wh::controls::default_bindings(), zoom);
    }

    Recorded recorded;
    GPU gpu = make_gpu();
    Pages pages{gpu};
    GPUTexture target = make_target(gpu, SIZE);
};

}  // namespace

TEST_CASE("in a match this machine plays the right trigger zooms it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TriggersZoom zooming;
    CHECK_FALSE(same(zooming.shown(pulled(GamepadAxis::RIGHT_TRIGGER)), zooming.shown(NOTHING_ZOOMS)));
}

TEST_CASE("in a match this machine plays the right trigger zooms it as the wheel does", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    TriggersZoom zooming;
    const auto wheel = [&zooming](MatchScreen& screen, Devices& /*devices*/) {
        CHECK(screen.apply_input(PointerWheel{.y = 1.0F}, zooming.pages.ui));
    };
    CHECK(same(zooming.shown(wheel), zooming.shown(pulled(GamepadAxis::RIGHT_TRIGGER))));
}

TEST_CASE("in a match this machine plays the left trigger zooms it no further out than a screen pixel a pixel",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TriggersZoom zooming;
    CHECK(same(zooming.shown(pulled(GamepadAxis::LEFT_TRIGGER)), zooming.shown(NOTHING_ZOOMS)));
}

TEST_CASE("in a match this machine plays a key put on Zoom in zooms it, and the trigger taken off it nothing",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    const GPUTexture target = make_target(gpu, SIZE);
    wh::controls::BindingSet keys = wh::controls::default_bindings();
    keys.bind(wh::controls::Action::ZOOM_IN, {{.control = wh::controls::Key::Z}});
    const auto shown = [&](const auto& zoom) { return zoomed_live(recorded, gpu, target, keys, zoom); };
    const auto z_pressed = [](MatchScreen& screen, Devices& devices) {
        static_cast<void>(devices.apply(wh::controls::KeyEvent{.key = wh::controls::Key::Z, .down = true}));
        screen.hold_zoom(devices);
        static_cast<void>(devices.apply(wh::controls::KeyEvent{.key = wh::controls::Key::Z, .down = false}));
        screen.hold_zoom(devices);
    };

    const std::vector<std::uint8_t> plain = shown(NOTHING_ZOOMS);
    CHECK_FALSE(same(shown(z_pressed), plain));
    CHECK(same(shown(pulled(GamepadAxis::RIGHT_TRIGGER)), plain));
}

namespace {

// Whether a tenth of a second at the right stick's edge moves the game's
// pointer a tenth of the stick's fastest over the screen, after `notches` of
// the wheel: as many of the match's pixels unzoomed, half as many at two a
// pixel (`times` 2), a quarter at four.
void check_stick_at_zoom(int notches, int times) {
    constexpr std::uint64_t TENTH_MS = 100;
    // Long after the zoom has settled.
    constexpr std::uint64_t SETTLED_MS = 25 * FrameClock::FRAME_MS;

    const Recorded recorded;
    const GPU gpu = make_gpu();
    Pages pages(gpu);
    MatchScreen screen = must(MatchScreen::create(recorded.start(), gpu.device, FORMAT, SIZE, {}));
    REQUIRE(screen.match().live());
    CHECK(screen.apply_input(PointerWheel{.y = static_cast<float>(notches)}, pages.ui));
    Devices devices;
    for (std::uint64_t now = 0; now <= SETTLED_MS; now += FrameClock::FRAME_MS) {
        screen.advance(now, devices);
    }

    static_cast<void>(devices.take_motion());
    devices.apply(GamepadAxisEvent{.gamepad = 0, .axis = GamepadAxis::RIGHT_X, .value = STICK_EDGE});
    screen.scroll(devices, 0);
    CHECK(devices.take_motion() == wh::controls::PointerMotion{});
    screen.scroll(devices, TENTH_MS);
    const wh::controls::PointerMotion moved = devices.take_motion();
    CHECK(moved.dx == wh::controls::StickPointerOptions{}.fastest / 10 / times);
    CHECK(moved.dy == 0);
}

}  // namespace

// A test a zoom, each quick: a match is slow to start.
TEST_CASE("in a match this machine plays the right stick moves the game's pointer over the screen unzoomed", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_stick_at_zoom(0, 1);
}

TEST_CASE("in a match this machine plays the right stick moves the game's pointer as fast over the screen at 2x",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_stick_at_zoom(4, 2);
}

TEST_CASE("in a match this machine plays the right stick moves the game's pointer as fast over the screen at 4x",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_stick_at_zoom(8, 4);
}

TEST_CASE("the stick the bindings give the view moves the game's pointer, and with none bound no stick does", "[app]") {
    constexpr std::uint64_t TENTH_MS = 100;

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.start(), gpu.device, FORMAT, SIZE, {}));
    // How far a tenth of a second at the edge of each stick moves the pointer.
    const auto moved = [&screen](GamepadAxis x_axis) {
        Devices devices;
        devices.apply(GamepadAxisEvent{.gamepad = 0, .axis = x_axis, .value = STICK_EDGE});
        screen.scroll(devices, 0);
        screen.scroll(devices, TENTH_MS);
        return devices.take_motion().dx;
    };
    constexpr std::int32_t TENTH = wh::controls::StickPointerOptions{}.fastest / 10;

    wh::controls::BindingSet bindings = wh::controls::default_bindings();
    bindings.bind(wh::controls::Action::MOVE_VIEW,
                  {{.control = wh::controls::Control::axis(GamepadAxis::LEFT_Y, false)}});
    screen.set_bindings(bindings);
    CHECK(moved(GamepadAxis::RIGHT_X) == 0);
    CHECK(moved(GamepadAxis::LEFT_X) == TENTH);

    // Set again to the same stick, it keeps the part of a pixel it hasn't
    // moved yet: a millisecond at the edge is 0.96 of one, two are one.
    Devices devices;
    devices.apply(GamepadAxisEvent{.gamepad = 0, .axis = GamepadAxis::LEFT_X, .value = STICK_EDGE});
    screen.scroll(devices, 0);
    screen.scroll(devices, 1);
    CHECK(devices.take_motion().dx == 0);
    screen.set_bindings(bindings);
    screen.scroll(devices, 2);
    CHECK(devices.take_motion().dx == 1);

    bindings.bind(wh::controls::Action::MOVE_VIEW, {});
    screen.set_bindings(bindings);
    CHECK(moved(GamepadAxis::RIGHT_X) == 0);
    CHECK(moved(GamepadAxis::LEFT_X) == 0);
}

TEST_CASE("in a match this machine plays the right stick scrolls the view, on a screen of many frames a second too",
          "[app]") {
    // A frame every 7 ms, as a screen of 144 a second shows them: at its
    // edge the stick moves the pointer 6 or 7 pixels a frame, slower than
    // WA's camera unlock speed, 16 a frame. The mouse as slow, the stick at
    // rest, is WA's and moves no camera.
    constexpr std::uint64_t FAST_FRAME_MS = 7;
    constexpr PointerMotion SLOW{.dx = 6, .dy = 0};
    // Long into the first turn, the camera at rest, and a while on.
    constexpr std::uint64_t MOVED_MS = 1500;
    constexpr std::uint64_t SHOWN_MS = 1800;
    enum class Moved : std::uint8_t {
        NOTHING,
        STICK,
        MOUSE
    };

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    const auto shown = [&](Moved moved) {
        MatchScreen screen = must(MatchScreen::create(recorded.start(), gpu.device, FORMAT, SIZE, UNSHADED));
        REQUIRE(screen.match().live());
        Devices devices;
        for (std::uint64_t now = 0; now < SHOWN_MS; now += FAST_FRAME_MS) {
            if (moved == Moved::STICK && now >= MOVED_MS) {
                devices.apply(GamepadAxisEvent{.gamepad = 0, .axis = GamepadAxis::RIGHT_X, .value = STICK_EDGE});
            } else if (moved == Moved::MOUSE && now >= MOVED_MS) {
                devices.apply(SLOW);
            }

            screen.scroll(devices, now);
            screen.advance(now, devices);
        }

        return frame_at(screen, gpu, SIZE, SHOWN_MS);
    };

    const std::vector<std::uint8_t> still = shown(Moved::NOTHING);
    CHECK_FALSE(same(shown(Moved::STICK), still));
    CHECK(same(shown(Moved::MOUSE), still));
}

TEST_CASE("a match zoomed in by whole doublings shows its world that many pixels a pixel, under the HUD", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, UNSHADED));
    // Past the last notch.
    zoomed_in(screen, MatchZoom::MOST_NOTCH + 1);
    const GPUTexture target = make_target(gpu, SIZE);
    play_ends(screen, gpu, target, SIZE);
    const std::vector<std::uint8_t> shown = read_back(gpu, target.get(), SIZE.width, SIZE.height, CHANNELS);
    // Sides two doesn't divide: the picture's last column and row show in
    // part.
    const std::vector<std::uint8_t> uneven = frame_at(screen, gpu, UNEVEN, FADED_IN_MS);

    const std::vector<std::vector<std::uint8_t>> on_cpu =
        shown_on_cpu(recorded, {{.size = SIZE, .zoom = zoomed_by(MatchZoom::MOST_NOTCH)},
                                {.size = UNEVEN, .zoom = zoomed_by(MatchZoom::MOST_NOTCH)}});
    CHECK(close_or_kept("whole-doublings", SIZE, shown, on_cpu.at(0), 0));
    CHECK(close_or_kept("whole-doublings", UNEVEN, uneven, on_cpu.at(1), 0));
}

TEST_CASE("a match zoomed between whole doublings shows its world filtered from the next whole one's", "[app]") {
    constexpr std::int32_t NOTCHES = 2;

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, UNEVEN, UNSHADED));
    zoomed_in(screen, NOTCHES);
    const GPUTexture target = make_target(gpu, UNEVEN);
    play_ends(screen, gpu, target, UNEVEN);
    const std::vector<std::uint8_t> uneven = read_back(gpu, target.get(), UNEVEN.width, UNEVEN.height, CHANNELS);
    const std::vector<std::uint8_t> even = frame_at(screen, gpu, SIZE, FADED_IN_MS);

    const std::vector<std::vector<std::uint8_t>> on_cpu =
        shown_on_cpu(recorded, {{.size = UNEVEN, .zoom = zoomed_by(NOTCHES)},
                                {.size = SIZE, .zoom = zoomed_by(NOTCHES)},
                                {.size = UNEVEN, .zoom = zoomed_by(NOTCHES - 1)}});
    CHECK(close_or_kept("between-doublings", UNEVEN, uneven, on_cpu.at(0), 1));
    CHECK(close_or_kept("between-doublings", SIZE, even, on_cpu.at(1), 1));
    // Not a notch out's.
    CHECK(most_apart(uneven, on_cpu.at(2)) > 1);
}

TEST_CASE(
    "a match the CPU draws stays at its own size: the wheel and the right trigger zoom nothing, and it zooms out"
    " once switched to the CPU",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    Pages pages(gpu);
    const GPUTexture target = make_target(gpu, SIZE);
    const auto zoom = [&](MatchScreen& screen) {
        CHECK(screen.apply_input(PointerWheel{.y = 4.0F}, pages.ui));
        Devices devices;
        pull(screen, devices, GamepadAxis::RIGHT_TRIGGER, true);
        pull(screen, devices, GamepadAxis::RIGHT_TRIGGER, false);
    };

    // Unshaded, the CPU's frame unzoomed is the GPU's. The camera follows
    // the view's size, so each switch to the CPU comes before a zoomed frame
    // is drawn: after one the camera would be another than the unzoomed
    // screen's.
    MatchScreen unzoomed = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, UNSHADED));
    const auto shown_as_unzoomed = [&](MatchScreen& screen, std::uint64_t now_ms) {
        return same(frame_at(screen, gpu, SIZE, now_ms), frame_at(unzoomed, gpu, SIZE, now_ms));
    };
    play(unzoomed, gpu, target, SIZE, 0, 0);

    // Set to the CPU before its screen is made: the wheel and the triggers
    // are still the screen's.
    Match on_cpu = recorded.load();
    on_cpu.set_backend(DrawBackend::CPU);
    MatchScreen screen = must(MatchScreen::create(std::move(on_cpu), gpu.device, FORMAT, SIZE, UNSHADED));
    zoom(screen);
    play(screen, gpu, target, SIZE, 0, 0);
    CHECK(shown_as_unzoomed(screen, FrameClock::FRAME_MS));

    // On SDL, switched back to the CPU once its zoom is on its way.
    REQUIRE(screen.set_backend(gpu.device, DrawBackend::SDL));
    zoom(screen);
    Devices devices;
    screen.advance(2 * FrameClock::FRAME_MS, devices);
    REQUIRE(screen.set_backend(gpu.device, DrawBackend::CPU));
    REQUIRE(screen.match().backend() == DrawBackend::CPU);
    CHECK(shown_as_unzoomed(screen, 2 * FrameClock::FRAME_MS));
    zoom(screen);
    CHECK(shown_as_unzoomed(screen, 3 * FrameClock::FRAME_MS));
    CHECK(shown_as_unzoomed(screen, 4 * FrameClock::FRAME_MS));

    // Back on SDL the wheel zooms it from the next frame.
    REQUIRE(screen.set_backend(gpu.device, DrawBackend::SDL));
    CHECK(screen.apply_input(PointerWheel{.y = 4.0F}, pages.ui));
    CHECK_FALSE(shown_as_unzoomed(screen, 5 * FrameClock::FRAME_MS));
}

TEST_CASE("the wheel zooms a match in when turned away, and back out when turned toward the user, as time goes on",
          "[app]") {
    // Out of a match a screen pixel a pixel zooms nothing, and nor does a
    // turn sideways; two halves of a notch are one, so four notches in from
    // there are two doublings.
    constexpr std::array<PointerWheel, 7> TURNS{
        PointerWheel{.y = 1.0F}, PointerWheel{.y = -1.0F}, PointerWheel{.x = 1.0F}, PointerWheel{.y = -1.0F},
        PointerWheel{.y = 3.0F}, PointerWheel{.y = 0.5F},  PointerWheel{.y = 0.5F}};

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const Recorded recorded;
    const GPU gpu = make_gpu();
    Pages pages(gpu);
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, UNSHADED));
    for (const PointerWheel& turn : TURNS) {
        CHECK(screen.apply_input(turn, pages.ui));
    }

    const GPUTexture target = make_target(gpu, SIZE);
    play_ends(screen, gpu, target, SIZE);
    const std::vector<std::uint8_t> shown = read_back(gpu, target.get(), SIZE.width, SIZE.height, CHANNELS);
    // A frame of the same time stands still, the zoom too.
    CHECK(screen.apply_input(PointerWheel{.y = -4.0F}, pages.ui));
    CHECK(same(frame_at(screen, gpu, SIZE, FADED_IN_MS), shown));
    CHECK(close_or_kept("wheel", SIZE, shown, shown_on_cpu(recorded, {{.size = SIZE, .zoom = zoomed_by(4)}}).at(0), 0));
    CHECK(wh::testing::warnings_besides_start(logs).empty());
}

TEST_CASE("a gamepad's right trigger zooms a match in, a notch a press and on while held, and its left one back out",
          "[app]") {
    // Let go of the right trigger held from the first frame.
    constexpr std::uint64_t LET_GO_MS = 500;

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, UNSHADED));
    // The zoom the triggers should move as the screen's do.
    MatchZoom zoom;
    Devices devices;
    const auto trigger = [&](GamepadAxis axis, bool down) {
        pull(screen, devices, axis, down);
        zoom.hold(axis == GamepadAxis::RIGHT_TRIGGER ? MatchZoom::Way::CLOSER : MatchZoom::Way::FARTHER, down);
    };

    // In a notch and back out; the left one let go before it is pressed
    // does nothing. Then the right one held, and its pull seen again.
    trigger(GamepadAxis::RIGHT_TRIGGER, true);
    trigger(GamepadAxis::RIGHT_TRIGGER, false);
    pull(screen, devices, GamepadAxis::LEFT_TRIGGER, false);
    trigger(GamepadAxis::LEFT_TRIGGER, true);
    trigger(GamepadAxis::LEFT_TRIGGER, false);
    trigger(GamepadAxis::RIGHT_TRIGGER, true);
    screen.hold_zoom(devices);
    const GPUTexture target = make_target(gpu, SIZE);
    play(screen, gpu, target, SIZE, 0, 0);
    zoom.advance(0);
    for (std::uint64_t now = FrameClock::FRAME_MS; now < FADED_IN_MS; now += FrameClock::FRAME_MS) {
        screen.advance(now, devices);
        zoom.advance(now);
        if (now == LET_GO_MS) {
            trigger(GamepadAxis::RIGHT_TRIGGER, false);
        }
    }

    play(screen, gpu, target, SIZE, FADED_IN_MS, 0);
    zoom.advance(FADED_IN_MS);
    // Held, it went past the notch a press zooms.
    REQUIRE(zoom.scale() > zoomed_by(1).scale());
    const std::vector<std::uint8_t> shown = read_back(gpu, target.get(), SIZE.width, SIZE.height, CHANNELS);
    CHECK(close_or_kept("triggers", SIZE, shown, shown_on_cpu(recorded, {{.size = SIZE, .zoom = zoom}}).at(0), 1));
}

TEST_CASE("the right stick scrolls a match's view, as fast over the screen zoomed in", "[app]") {
    // A tenth of a second with the stick at its edge is 96 of the screen's
    // pixels: half as many of the match's at two a pixel.
    constexpr std::uint64_t TENTH_MS = 100;
    constexpr std::int32_t NOTCHES = 4;
    constexpr PointerMotion SCROLLED{.dx = 48, .dy = 0};

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, UNSHADED));
    zoomed_in(screen, NOTCHES);
    const GPUTexture target = make_target(gpu, SIZE);
    play(screen, gpu, target, SIZE, 0, 0);
    // Long after the zoom has settled.
    Devices devices;
    played_to(screen, 0, EASED_MS);
    screen.advance(EASED_MS, devices);

    // At rest the view is the match's.
    screen.scroll(devices, 0);
    screen.scroll(devices, TENTH_MS);
    devices.apply(GamepadAxisEvent{.gamepad = 0, .axis = GamepadAxis::RIGHT_X, .value = STICK_EDGE});
    // The time before the first push is not the stick's.
    screen.scroll(devices, TENTH_MS);
    screen.scroll(devices, 2 * TENTH_MS);
    devices.apply(GamepadAxisEvent{.gamepad = 0, .axis = GamepadAxis::RIGHT_X, .value = 0});
    screen.scroll(devices, 3 * TENTH_MS);

    played_to(screen, EASED_MS, FADED_IN_MS);
    CHECK(close_or_kept(
        "scrolled", SIZE, frame_at(screen, gpu, SIZE, FADED_IN_MS),
        shown_on_cpu(recorded, {{.size = SIZE, .zoom = zoomed_by(NOTCHES)}}, {.moved = SCROLLED, .at_ms = EASED_MS})
            .at(0),
        0));
}

TEST_CASE("a zoomed match draws on through screens of other sizes, and back", "[app]") {
    constexpr PixelSize PIXEL{.width = 1, .height = 1};

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const Recorded recorded;
    const GPU gpu = make_gpu();
    Pages pages(gpu);
    MatchScreen screen = must(MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, {}));
    // Whether the frame at `now_ms`, drawn again after screens of other
    // sizes, is the same.
    const auto through_others = [&](std::uint64_t now_ms) {
        const std::vector<std::uint8_t> zoomed = frame_at(screen, gpu, SIZE, now_ms);
        for (const PixelSize& size : {UNEVEN, LARGER, PIXEL}) {
            CAPTURE(size.width, size.height);
            const GPUTexture other = make_target(gpu, size);
            play(screen, gpu, other, size, now_ms, 0);
            if (size.width > 1) {
                CHECK(land_pixels(gpu, other, size) > pixels(size) / 20);
            }
        }

        return close_or_kept("other-sizes", SIZE, frame_at(screen, gpu, SIZE, now_ms), zoomed, 0);
    };

    // Between whole scales.
    CHECK(screen.apply_input(PointerWheel{.y = 3.0F}, pages.ui));
    const GPUTexture target = make_target(gpu, SIZE);
    play_ends(screen, gpu, target, SIZE);
    CHECK(through_others(FADED_IN_MS));
    // At one.
    CHECK(screen.apply_input(PointerWheel{.y = 1.0F}, pages.ui));
    played_to(screen, FADED_IN_MS, FADED_IN_MS + EASED_MS);
    CHECK(through_others(FADED_IN_MS + EASED_MS));
    CHECK(wh::testing::warnings_besides_start(logs).empty());
}

TEST_CASE("a match whose art doesn't build is no screen", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    // The water's archive without its fill.
    recorded.game.archive("DATA\\Gfx\\Water.dir", {});
    const GPU gpu = make_gpu();
    const auto screen = MatchScreen::create(recorded.load(), gpu.device, FORMAT, SIZE, {});
    REQUIRE_FALSE(screen);
    CHECK_FALSE(screen.error().empty());
}

TEST_CASE("a screen of a format the match isn't shown in is no screen", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    const GPU gpu = make_gpu();
    CHECK_FALSE(MatchScreen::create(recorded.load(), gpu.device, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, SIZE, {}));
}

TEST_CASE("a match WA recorded draws with the game's own art", "[app]") {
    constexpr std::uint64_t PLAYED_MS = 2000;

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    auto match = installed_match();
    if (!match) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    const wh::testing::CapturedLogs logs;
    const GPU gpu = make_gpu();
    MatchScreen screen = must(MatchScreen::create(std::move(match).value(), gpu.device, FORMAT, SIZE, {}));
    const GPUTexture target = make_target(gpu, SIZE);
    play(screen, gpu, target, SIZE, 0, PLAYED_MS);
    CHECK(screen.match().steps() == PLAYED_MS / FrameClock::FRAME_MS);
    // The game's own files set it up as WA did. The sim doesn't reach the
    // first sync point of WA's offline recordings with their checksum yet,
    // which the match says once, when it gets there.
    const auto warnings = logs.warnings();
    REQUIRE(warnings.size() <= 1);
    for (const wh::testing::Logged& warning : warnings) {
        CHECK(warning.text.starts_with("the match parts from its recording at step "));
        CHECK_FALSE(warning.text.starts_with(wh::testing::PARTED_AT_START));
    }
}

TEST_CASE("an app given a match starts on its screen, plays it on the app's time and draws it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    // The match is the run's, from the game folder it plays on.
    App app =
        App::create(
            {.game_folder = recorded.game.folder().root(), .visibility = Visibility::HIDDEN, .match = recorded.load()})
            .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    app.advance(0);
    app.advance(FrameClock::FRAME_MS);
    CHECK(std::get<MatchScreen>(AppAccess::screen(app)).match().steps() == 1);
    CHECK(app.draw().has_value());
    CHECK(app.draw().has_value());
}

namespace {

// Whether an app whose settings keep the drop shadow `on` says so as it
// shows its match.
void check_app_shadow(bool on) {
    const Recorded recorded;
    Settings settings;
    settings.match.drop_shadow = on;
    const wh::testing::CapturedLogs logs;
    const App app = App::create({.settings = settings,
                                 .game_folder = recorded.game.folder().root(),
                                 .visibility = Visibility::HIDDEN,
                                 .match = recorded.load()})
                        .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    const std::string said = on ? "match: drop shadow on" : "match: drop shadow off";
    CHECK(std::ranges::count(logs.logged(), said, &wh::testing::Logged::text) == 1);
    CHECK(std::ranges::count(logs.logged(), "match: lighting on", &wh::testing::Logged::text) == 1);
    CHECK(std::ranges::count(logs.logged(), "match: particles on", &wh::testing::Logged::text) == 1);
}

// Whether an app whose settings keep `lighting` and `particles` `on` says so
// as it shows its match.
void check_app_effects(bool on) {
    const Recorded recorded;
    Settings settings;
    settings.match.lighting = on;
    settings.match.particles = on;
    const wh::testing::CapturedLogs logs;
    const App app = App::create({.settings = settings,
                                 .game_folder = recorded.game.folder().root(),
                                 .visibility = Visibility::HIDDEN,
                                 .match = recorded.load()})
                        .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    const std::string said = on ? " on" : " off";
    CHECK(std::ranges::count(logs.logged(), "match: lighting" + said, &wh::testing::Logged::text) == 1);
    CHECK(std::ranges::count(logs.logged(), "match: particles" + said, &wh::testing::Logged::text) == 1);
}

// Whether the app uses the persisted bloom switch when it opens a match.
void check_app_bloom(bool on) {
    const Recorded recorded;
    Settings settings;
    settings.match.bloom = on;
    const wh::testing::CapturedLogs logs;
    const App app = App::create({.settings = settings,
                                 .game_folder = recorded.game.folder().root(),
                                 .visibility = Visibility::HIDDEN,
                                 .match = recorded.load()})
                        .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    const std::string said = on ? "match: bloom on" : "match: bloom off";
    CHECK(std::ranges::count(logs.logged(), said, &wh::testing::Logged::text) == 1);
}

// Whether the app uses the persisted global illumination switch when it
// opens a match, and says so.
void check_app_global_illumination(bool on) {
    const Recorded recorded;
    Settings settings;
    settings.match.global_illumination = on;
    const wh::testing::CapturedLogs logs;
    const App app = App::create({.settings = settings,
                                 .game_folder = recorded.game.folder().root(),
                                 .visibility = Visibility::HIDDEN,
                                 .match = recorded.load()})
                        .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    const std::string said = on ? "match: global illumination on" : "match: global illumination off";
    CHECK(std::ranges::count(logs.logged(), said, &wh::testing::Logged::text) == 1);
}

}  // namespace

// An app a test, each quick.
TEST_CASE("an app shows its match with the drop shadow its settings keep on", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_app_shadow(true);
}

TEST_CASE("an app shows its match without the drop shadow its settings keep off", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_app_shadow(false);
}

TEST_CASE("an app shows its match with the lighting and particles its settings keep on", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_app_effects(true);
}

TEST_CASE("an app shows its match without the lighting and particles its settings keep off", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_app_effects(false);
}

TEST_CASE("an app shows its match with the bloom its settings keep on", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_app_bloom(true);
}

TEST_CASE("an app shows its match without the bloom its settings keep off", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_app_bloom(false);
}

TEST_CASE("an app shows its match with the global illumination its settings keep on", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_app_global_illumination(true);
}

TEST_CASE("an app shows its match without the global illumination its settings keep off", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_app_global_illumination(false);
}

TEST_CASE("an app given a match it can't show warns and starts on the menu", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Recorded recorded;
    recorded.game.archive("DATA\\Gfx\\Water.dir", {});
    const wh::testing::CapturedLogs logs;
    // No game folder for the menu's sounds, which is no warning, so the one
    // warning is the match's.
    const App app = App::create({.visibility = Visibility::HIDDEN, .match = recorded.load()}).value();
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(logs.warnings().size() == 1);
}

TEST_CASE("a match WA recorded casts the drop shadow on its sky", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    if (!installed_match()) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    const GPU gpu = make_gpu();
    const Shaded shaded = play_shaded(gpu, [] { return installed_match().value(); });
    CHECK(shaded.darker > 0);
    CHECK(shaded.otherwise == 0);
}
