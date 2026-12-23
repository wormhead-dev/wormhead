// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/frame_slew.hh>
#include <resources/match_resources.hh>
#include <world/chat_panel.hh>
#include <world/match_world.hh>
#include <world_ops.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/text/language.hh>
#include <wh/controls/engine/chat_line.hh>
#include <wh/controls/engine/chat_setup.hh>
#include <wh/controls/engine/local_action.hh>
#include <wh/game/match/match_look.hh>
#include <wh/match_engine/engine.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/match_view/hud/chat_history.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/command.hh>
#include <wh/sim/events/camera.hh>
#include <wh/sim/events/cursor.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/explosion_effects.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>

#include <support/captured_logs.hh>
#include <support/level_archive_builder.hh>
#include <support/op_raster.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using wh::assets::BASE_LANGUAGE;
using wh::assets::Rgb;
using wh::controls::ScreenMode;
using wh::game::DrawBackend;
using wh::game::FrameTimes;
using wh::game::LightingLevel;
using wh::game::MatchResources;
using wh::game::MatchWorld;
using wh::game::testing::ops_of;
using wh::game::testing::pixels_of;
using wh::game::testing::same_pixels;
using wh::math::Fixed;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerMark;
using wh::testing::Sky;
using wh::testing::SyntheticMatch;

namespace {

constexpr std::int32_t WIDTH = 640;
constexpr std::int32_t HEIGHT = 480;
constexpr std::int32_t TICK = 0x10000;
// The screen is back from black 17 ticks after the match starts.
constexpr int FADED_IN = 20;
constexpr Rgb BLACK{};

// The synthetic match's settings, as a recording played back's when
// `recording`.
const wh::sim::SettingsBlock& settings_of(SyntheticMatch& match, bool recording) {
    match.built->settings.plays_recording = recording ? 1 : 0;
    return match.built->settings;
}

// The synthetic match's world, with its frames drawn on a surface.
struct World {
    explicit World(std::int32_t width = WIDTH, std::int32_t height = HEIGHT, Sky sky = Sky::PAINTED,
                   const wh::game::MatchLook& look = {}, bool recording = false, DrawBackend backend = DrawBackend::SDL,
                   bool sky_shadows = false)
        : match({.sky = sky})
        , resources(MatchResources::load(match.folder(), BASE_LANGUAGE, std::vector(match.land_dat),
                                         settings_of(match, recording), width)
                        .value())
        , world(*resources, match.built->settings, match.built->state, width, height, look, backend, sky_shadows)
        , surface(width, height) {}

    void tick(const wh::sim::MatchState& state) {
        world.display_tick(state);
        ++times.ticks;
        times.time += TICK;
    }

    void fade_in() {
        for (int tick_index = 0; tick_index < FADED_IN; ++tick_index) {
            tick(match.built->state);
        }
    }

    FrameOps frame(const wh::sim::MatchState& state) {
        FrameOps ops = ops_of(world.frame(state, times).world);
        raster.run(ops, surface);
        return ops;
    }

    FrameOps frame() { return frame(match.built->state); }

    wh::game::WorldFrame drawn_frame(const wh::sim::MatchState& state) {
        wh::game::WorldFrame drawn = world.frame(state, times);
        FrameOps ops = ops_of(drawn.world);
        raster.run(ops, surface);
        return drawn;
    }

    // A frame no test looks at: its ops made, and none of them run.
    FrameOps skipped_frame(const wh::sim::MatchState& state) {
        FrameOps ops = ops_of(world.frame(state, times).world);
        raster.skip(ops);
        return ops;
    }

    // A frame of a world the CPU draws.
    const wh::renderer::IndexedSurface& drawn_by_cpu() {
        return pixels_of(world.frame(match.built->state, times).world);
    }

    // The last frame's pixel as the screen shows it.
    [[nodiscard]] Rgb shown(std::int32_t x, std::int32_t y) const { return world.palette().at(surface.at(x, y)); }

    // How many of the last frame's pixels are the land's, by the colours the
    // art gives them or by the colours the screen shows them in.
    [[nodiscard]] std::size_t land(const wh::renderer::Palette& palette) const {
        std::size_t count = 0;
        for (std::int32_t y = 0; y < surface.height(); ++y) {
            for (std::int32_t x = 0; x < surface.width(); ++x) {
                const Rgb colour = palette.at(surface.at(x, y));
                if (colour == wh::assets::test::SOIL_COLOUR || colour == wh::assets::test::TEXTURE_COLOUR ||
                    colour == wh::assets::test::GRASS_COLOUR) {
                    ++count;
                }
            }
        }

        return count;
    }

    [[nodiscard]] std::size_t land_drawn() const { return land(resources->art().palette); }

    [[nodiscard]] std::size_t land_shown() const { return land(world.palette()); }

    [[nodiscard]] std::size_t pixels() const {
        return static_cast<std::size_t>(surface.width()) * static_cast<std::size_t>(surface.height());
    }

    SyntheticMatch match;
    std::unique_ptr<MatchResources> resources;
    MatchWorld world;
    wh::renderer::IndexedSurface surface;
    wh::renderer::gpu::testing::OpRaster raster;
    FrameTimes times;
};

class NoInput final : public wh::match_engine::LiveInput {
public:
    std::vector<wh::sim::Command> produce(const wh::sim::MatchState& /*match*/) override { return {}; }

    wh::sim::LocalInput keys(const wh::sim::MatchState& /*match*/) override { return {}; }
};

}  // namespace

TEST_CASE("a match's world fades in from black", "[game]") {
    World world;
    world.frame();
    // The land is drawn from the first frame, in colours still black.
    CHECK(world.land_drawn() > world.pixels() / 10);
    CHECK(world.land_shown() == 0);

    world.fade_in();
    world.frame();
    CHECK(world.land_shown() == world.land_drawn());
    CHECK(world.land_shown() > world.pixels() / 10);
}

TEST_CASE("a frame of a match starts as a black screen", "[game]") {
    World world;
    const FrameOps ops = world.frame();
    REQUIRE_FALSE(ops.ops.empty());
    const auto* fill = std::get_if<wh::renderer::gpu::Fill>(&ops.ops.front());
    REQUIRE(fill != nullptr);
    CHECK(fill->colour == 0);
    CHECK(fill->area.left == 0);
    CHECK(fill->area.top == 0);
    CHECK(fill->area.right == WIDTH);
    CHECK(fill->area.bottom == HEIGHT);
}

TEST_CASE("the match's world is drawn in the screen's middle with black margins", "[game]") {
    constexpr std::int32_t WIDE = 2400;
    constexpr std::int32_t TALL = 900;
    constexpr std::int32_t INSIDE_MARGIN = 10;

    World world(WIDE, TALL);
    world.fade_in();
    world.frame();
    const std::int32_t map_width =
        (world.match.built->state.setup.map_right - world.match.built->state.setup.map_left).whole();
    REQUIRE(map_width < WIDE - (4 * INSIDE_MARGIN));
    const std::int32_t margin = (WIDE - map_width) / 2;

    for (std::int32_t y = 0; y < TALL; ++y) {
        REQUIRE(world.shown(INSIDE_MARGIN, y) == BLACK);
        REQUIRE(world.shown(margin - 1, y) == BLACK);
        REQUIRE(world.shown(WIDE - margin, y) == BLACK);
        REQUIRE(world.shown(WIDE - INSIDE_MARGIN, y) == BLACK);
    }

    for (std::int32_t x = 0; x < WIDE; ++x) {
        REQUIRE(world.shown(x, 0) == BLACK);
        REQUIRE(world.shown(x, TALL - 1) == BLACK);
    }

    CHECK(world.land_shown() > 0);
    // The margin fill is marked as front, so effects and particles never
    // draw over the black margins.
    REQUIRE_FALSE(world.world.layers().empty());
    CHECK(world.world.layers().front() == LayerMark{.first_op = 0, .layer = Layer::FRONT});
}

TEST_CASE("a match's lights and particles stay inside the view, and its fractional camera follows whole pixels",
          "[game]") {
    // A view with a wide margin: an explosion there is culled.
    {
        constexpr std::int32_t WIDE = 2400;
        constexpr std::int32_t TALL = 900;
        World world(WIDE, TALL);
        world.fade_in();
        const wh::sim::MatchState& state = world.match.built->state;
        const std::int32_t map_left = state.setup.map_left.whole();
        wh::sim::ExplosionEffects margin{};
        margin.blast.x = Fixed::from_int(map_left - 100);
        margin.blast.y = Fixed::from_int(state.setup.map_top.whole() + (state.setup.map_height / 2));
        margin.blast.strength = 1;
        world.world.on_event(margin);
        world.world.after_step(state);
        const wh::game::WorldFrame frame = world.world.frame(state, world.times);
        CHECK(frame.effects.lights.empty());
        CHECK(frame.effects.particles.empty());
    }

    // A fractional camera is floored to whole pixels, as the projection is:
    // lights and particles stay on the world's pixels.
    const auto effects_at = [](Fixed offset) {
        World world;
        world.fade_in();
        const wh::sim::MatchState& state = world.match.built->state;
        const Fixed centre_x = Fixed::from_int(state.setup.map_left.whole() + (state.setup.map_width / 2));
        const Fixed centre_y = Fixed::from_int(state.setup.map_top.whole() + (state.setup.map_height / 2));
        world.world.place_camera({.target = {.x = centre_x + offset, .y = centre_y + offset},
                                  .ticked = {.x = centre_x + offset, .y = centre_y + offset}});
        wh::sim::ExplosionEffects burst{};
        burst.blast.x = centre_x;
        burst.blast.y = centre_y;
        burst.blast.strength = 100;
        world.world.on_event(burst);
        world.world.after_step(state);
        return world.world.frame(state, world.times).effects;
    };
    const auto whole = effects_at(Fixed{});
    const auto half = effects_at(Fixed::from_raw(0x8000));
    REQUIRE_FALSE(whole.lights.empty());
    REQUIRE_FALSE(whole.particles.empty());
    CHECK(half.lights == whole.lights);
    CHECK(half.particles == whole.particles);
}

TEST_CASE("a match's world builds no effects when they are off or the CPU draws it", "[game]") {
    const auto effects = [](DrawBackend backend, const wh::game::MatchLook& look) {
        World world(WIDTH, HEIGHT, Sky::PAINTED, look);
        world.fade_in();
        world.world.set_backend(backend);
        const wh::sim::MatchState& state = world.match.built->state;
        const std::int32_t centre_x = state.setup.map_left.whole() + (state.setup.map_width / 2);
        const std::int32_t centre_y = state.setup.map_top.whole() + (state.setup.map_height / 2);
        wh::sim::ExplosionEffects burst{};
        burst.blast.x = Fixed::from_int(centre_x);
        burst.blast.y = Fixed::from_int(centre_y);
        burst.blast.strength = 100;
        world.world.on_event(burst);
        world.world.after_step(state);
        return world.world.frame(state, world.times).effects;
    };
    const auto off = effects(DrawBackend::SDL, {.lighting = LightingLevel::OFF, .particles = false});
    CHECK(off.lights.empty());
    CHECK(off.particles.empty());
    const auto radiant = effects(DrawBackend::SDL, {.lighting = LightingLevel::HIGH, .particles = false});
    CHECK_FALSE(radiant.lights.empty());
    CHECK(radiant.particles.empty());
    const auto cpu = effects(DrawBackend::CPU, {});
    CHECK(cpu.lights.empty());
    CHECK(cpu.particles.empty());
    const auto cpu_radiant = effects(DrawBackend::CPU, {.lighting = LightingLevel::HIGH});
    CHECK(cpu_radiant.lights.empty());
    CHECK(cpu_radiant.particles.empty());
}

TEST_CASE("a reload clears the world's lights and particles", "[game]") {
    World world;
    world.fade_in();
    const wh::sim::MatchState& state = world.match.built->state;
    wh::sim::ExplosionEffects burst{};
    burst.blast.x = Fixed::from_int(state.setup.map_left.whole() + (state.setup.map_width / 2));
    burst.blast.y = Fixed::from_int(state.setup.map_top.whole() + (state.setup.map_height / 2));
    burst.blast.strength = 100;
    world.world.on_event(burst);
    world.world.after_step(state);
    const wh::game::WorldFrame before = world.world.frame(state, world.times);
    REQUIRE_FALSE(before.effects.lights.empty());
    REQUIRE_FALSE(before.effects.particles.empty());
    world.world.reloaded();
    const wh::game::WorldFrame after = world.world.frame(state, world.times);
    CHECK(after.effects.lights.empty());
    CHECK(after.effects.particles.empty());
}

TEST_CASE("a resized world draws for the new size, and a world that forgot sends its pictures again", "[game]") {
    constexpr std::int32_t WIDER = 800;
    constexpr std::int32_t TALLER = 600;

    World world;
    world.fade_in();
    world.frame();
    // A frame that follows another sends few pictures: the GPU has the rest.
    const std::size_t followed = world.frame().textures.size();

    // The GPU's target resized keeps what it holds.
    world.world.resize({.world = {.width = WIDER, .height = TALLER}, .hud = std::nullopt});
    const FrameOps resized = ops_of(world.world.frame(world.match.built->state, world.times).world);
    const auto* fill = std::get_if<wh::renderer::gpu::Fill>(&resized.ops.front());
    REQUIRE(fill != nullptr);
    CHECK(fill->area.right == WIDER);
    CHECK(fill->area.bottom == TALLER);
    CHECK(resized.retired.empty());
    wh::renderer::IndexedSurface kept(WIDER, TALLER);
    REQUIRE_NOTHROW(world.raster.run(resized, kept));

    // One a frame failed to draw on holds none.
    world.world.forget();
    const FrameOps again = ops_of(world.world.frame(world.match.built->state, world.times).world);
    CHECK(again.textures.size() > followed);

    // A raster that holds no picture draws it: the frame brings every one it reads.
    wh::renderer::IndexedSurface surface(WIDER, TALLER);
    wh::renderer::gpu::testing::OpRaster raster;
    REQUIRE_NOTHROW(raster.run(again, surface));
    std::size_t land = 0;
    for (std::int32_t y = 0; y < TALLER; ++y) {
        for (std::int32_t x = 0; x < WIDER; ++x) {
            const Rgb colour = world.world.palette().at(surface.at(x, y));
            if (colour == wh::assets::test::SOIL_COLOUR || colour == wh::assets::test::TEXTURE_COLOUR) {
                ++land;
            }
        }
    }

    CHECK(land > static_cast<std::size_t>(WIDER) * TALLER / 10);
}

TEST_CASE("a resized world's first frame places its HUD as the frames after it do", "[game]") {
    constexpr std::int32_t NARROWER = 400;
    constexpr std::int32_t SHORTER = 300;

    World world;
    world.fade_in();
    world.frame();

    world.world.resize({.world = {.width = NARROWER, .height = SHORTER}, .hud = std::nullopt});
    wh::renderer::IndexedSurface surface(NARROWER, SHORTER);
    world.raster.run(ops_of(world.world.frame(world.match.built->state, world.times).world), surface);
    std::vector<std::uint8_t> first;
    for (std::int32_t y = 0; y < SHORTER; ++y) {
        for (std::int32_t x = 0; x < NARROWER; ++x) {
            first.push_back(surface.at(x, y));
        }
    }

    // The match stands still between the two.
    world.raster.run(ops_of(world.world.frame(world.match.built->state, world.times).world), surface);
    std::size_t moved = 0;
    for (std::int32_t y = 0; y < SHORTER; ++y) {
        for (std::int32_t x = 0; x < NARROWER; ++x) {
            const std::size_t pixel = (static_cast<std::size_t>(y) * NARROWER) + static_cast<std::size_t>(x);
            moved += surface.at(x, y) != first.at(pixel) ? 1U : 0U;
        }
    }

    CHECK(moved == 0);
}

TEST_CASE("what a step does to the land shows a frame later", "[game]") {
    constexpr std::int32_t RADIUS = 100;

    World world;
    world.fade_in();
    world.frame();
    const std::size_t whole = world.land_shown();
    REQUIRE(whole > world.pixels() / 10);

    // Craters over the whole map.
    const wh::sim::MatchState& state = world.match.built->state;
    for (std::int32_t y = state.setup.map_top.whole(); y < state.setup.map_height; y += RADIUS) {
        for (std::int32_t x = state.setup.map_left.whole(); x < state.setup.map_right.whole(); x += RADIUS) {
            world.world.on_event(wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(x), .y = Fixed::from_int(y)},
                                                           .crater_radius = RADIUS});
        }
    }

    world.world.after_step(state);
    // The frame under way is drawn from the land the GPU has, and gives the
    // GPU the land's changes.
    world.frame();
    CHECK(world.land_shown() == whole);
    world.frame();
    CHECK(world.land_shown() < whole / 2);
}

TEST_CASE("the world takes what the match tells of its camera, its cursors and a chip of land, and draws on",
          "[game]") {
    const wh::testing::CapturedLogs logs;
    World world;
    world.fade_in();
    world.frame();

    const wh::sim::MatchState& state = world.match.built->state;
    const Fixed middle_x = Fixed::from_int(state.setup.map_width / 2);
    const Fixed middle_y = Fixed::from_int(state.setup.map_height / 2);
    MatchWorld& told = world.world;
    told.on_event(wh::sim::ChipThrown{.x = middle_x,
                                      .y = middle_y,
                                      .direction = 1,
                                      .first_draw = 1,
                                      .second_draw = 2,
                                      .pixel_x = middle_x.whole(),
                                      .pixel_y = middle_y.whole()});
    told.on_event(wh::sim::CameraFocusReset{.level = 1});
    told.on_event(wh::sim::CameraHold{.frames = 5});
    // A cursor over a worm, one waiting for a worm still to place, one
    // placed, and a girder's kept on the map.
    told.on_event(wh::sim::CursorTaken{.team = 1, .x = middle_x.raw(), .y = middle_y.raw(), .awaiting_spawn = false});
    told.on_event(wh::sim::CursorTaken{.team = 1, .x = 0, .y = 0, .awaiting_spawn = true});
    told.on_event(wh::sim::CursorPlaced{.team = 1, .x = middle_x.raw(), .y = middle_y.raw()});
    told.on_event(wh::sim::CursorKeptInView{.team = 1,
                                            .width = 40,
                                            .height = 6,
                                            .map_width = state.setup.map_width,
                                            .map_height = state.setup.map_height,
                                            .left = 0,
                                            .top = 0,
                                            .right = state.setup.map_width,
                                            .bottom = state.setup.map_height});
    told.after_step(state);

    for (int frame = 0; frame < FADED_IN; ++frame) {
        world.tick(state);
        world.frame();
    }

    CHECK(world.land_shown() > world.pixels() / 10);
    CHECK(logs.warnings().empty());
}

TEST_CASE("a theme with no sky is warned of once and the rest of the match is drawn", "[game]") {
    const wh::testing::CapturedLogs logs;
    World world(WIDTH, HEIGHT, Sky::MISSING);
    world.fade_in();
    world.frame();
    world.frame();
    CHECK(logs.warnings().size() == 1);
    CHECK(world.land_shown() > world.pixels() / 10);
}

TEST_CASE("a live match's world draws every frame of its first seconds", "[game]") {
    constexpr int FRAMES = 150;
    constexpr std::uint64_t FRAME_MS = 20;

    const wh::testing::CapturedLogs logs;
    World world;
    std::uint64_t now = 0;
    MatchWorld& drawn = world.world;
    wh::match_engine::EngineOptions options{
        .clock = [&now] { return now++; },
        .observer = &drawn,
        .after_step = [&drawn](const wh::sim::MatchState& state,
                               const wh::match_engine::TakenStep& /*step*/) { drawn.after_step(state); },
    };
    wh::match_engine::Engine engine(std::move(world.match.built->state), world.match.start_checksum,
                                    std::move(options));
    NoInput input;
    std::size_t steps = 0;
    for (int frame = 0; frame < FRAMES; ++frame) {
        world.tick(engine.match());
        engine.display_tick();
        drawn.ease(engine.match(), wh::game::frame_slew(FRAME_MS));
        steps += engine.frame(input);
        world.times.round_end_fade = engine.round_end_fade();
        world.times.replay_fade = engine.replay_fade();
        // Only the last frame, which the test looks at, is run: running
        // every frame's ops is most of the test's time.
        const FrameOps ops = frame + 1 == FRAMES ? world.frame(engine.match()) : world.skipped_frame(engine.match());
        REQUIRE_FALSE(ops.ops.empty());
    }

    CHECK(steps == FRAMES);
    CHECK(logs.warnings().empty());
    CHECK(world.land_shown() > world.pixels() / 10);
}

TEST_CASE("a match's frame marks the layer of its ops, the land's ops drawing the land", "[game]") {
    World world;
    world.fade_in();
    const FrameOps ops = world.frame();
    const std::vector<LayerMark>& marks = world.world.layers();
    REQUIRE_FALSE(marks.empty());

    // In order, each another layer than the one before, from the background
    // the frame starts on.
    Layer before = Layer::BACK;
    std::size_t first = 0;
    for (const LayerMark& mark : marks) {
        CHECK(mark.layer != before);
        CHECK(mark.first_op >= first);
        CHECK(mark.first_op <= ops.ops.size());
        before = mark.layer;
        first = mark.first_op;
    }

    CHECK(marks.back().layer == Layer::HUD);
    // The match frame marks water behind the land and readable worm tags.
    CHECK(std::ranges::any_of(marks, [](const LayerMark& mark) { return mark.layer == Layer::WATER_SHADOW; }));
    CHECK(std::ranges::any_of(marks, [](const LayerMark& mark) { return mark.layer == Layer::READABLE; }));

    // The ops before the land's mark draw none of the land, and those up to
    // the next mark draw it.
    const auto land = std::ranges::find(marks, Layer::LAND, &LayerMark::layer);
    REQUIRE(land != marks.end());
    REQUIRE(std::next(land) != marks.end());
    const auto drawn_up_to = [&](std::size_t end) {
        FrameOps part;
        part.textures = ops.textures;
        part.ops.assign(ops.ops.begin(), ops.ops.begin() + static_cast<std::ptrdiff_t>(end));
        world.surface = wh::renderer::IndexedSurface(WIDTH, HEIGHT);
        wh::renderer::gpu::testing::OpRaster().run(part, world.surface);
        return world.land_drawn();
    };
    CHECK(drawn_up_to(land->first_op) == 0);
    CHECK(drawn_up_to(std::next(land)->first_op) > 0);

    // The next frame marks its own.
    const FrameOps next = world.frame();
    CHECK(world.world.layers().size() == marks.size());
    CHECK(std::ranges::all_of(world.world.layers(),
                              [&](const LayerMark& mark) { return mark.first_op <= next.ops.size(); }));
}

TEST_CASE("a match's world drawn by the CPU is drawn as the SDL backend draws it, at a new size too, with no layers",
          "[game]") {
    constexpr std::int32_t WIDER = 800;
    constexpr std::int32_t TALLER = 600;

    World on_sdl;
    World on_cpu;
    on_cpu.world.set_backend(DrawBackend::CPU);
    on_sdl.fade_in();
    on_cpu.fade_in();
    on_sdl.frame();
    CHECK(same_pixels(on_cpu.drawn_by_cpu(), on_sdl.surface));
    CHECK(on_sdl.land_shown() > on_sdl.pixels() / 10);
    // The CPU draws as WA.exe does, so nothing marks the drop shadow's layers.
    CHECK(on_cpu.world.layers().empty());
    CHECK_FALSE(on_sdl.world.layers().empty());

    on_sdl.world.resize({.world = {.width = WIDER, .height = TALLER}, .hud = std::nullopt});
    on_cpu.world.resize({.world = {.width = WIDER, .height = TALLER}, .hud = std::nullopt});
    on_sdl.surface = wh::renderer::IndexedSurface(WIDER, TALLER);
    on_sdl.frame();
    const wh::renderer::IndexedSurface& wider = on_cpu.drawn_by_cpu();
    CHECK(wider.width() == WIDER);
    CHECK(wider.height() == TALLER);
    CHECK(same_pixels(wider, on_sdl.surface));
}

TEST_CASE("a match's world goes from the CPU back to the SDL backend sending every picture again", "[game]") {
    World on_sdl;
    World switched;
    switched.world.set_backend(DrawBackend::CPU);
    on_sdl.fade_in();
    switched.fade_in();
    on_sdl.frame();
    static_cast<void>(switched.drawn_by_cpu());

    // A raster that holds no picture draws the frame: it brings every one.
    switched.world.set_backend(DrawBackend::SDL);
    on_sdl.frame();
    REQUIRE_NOTHROW(switched.frame());
    CHECK(same_pixels(switched.surface, on_sdl.surface));
    CHECK(switched.world.layers().size() == on_sdl.world.layers().size());

    // The backend it draws on already changes nothing: the GPU keeps its pictures.
    const std::size_t followed = on_sdl.frame().textures.size();
    switched.world.set_backend(DrawBackend::SDL);
    CHECK(switched.frame().textures.size() == followed);
    CHECK(same_pixels(switched.surface, on_sdl.surface));
}

namespace {

// The frames of two worlds of the same match, one drawn with `look` and
// changed by `keep`, the other changed by `change`, as many as `frames` after
// both faded in, each eased as a frame of the app's is: whether the last two
// look the same. With `recording` both are a recording's.
struct Compared {
    int frames = 1;
    wh::game::MatchLook look{};
    bool recording = false;
    void (*keep)(World& world) = nullptr;
};

bool same_after(void (*change)(World& world), const Compared& compared) {
    constexpr std::uint64_t FRAME_MS = 20;
    const int frames = compared.frames;
    World kept(WIDTH, HEIGHT, Sky::PAINTED, compared.look, compared.recording);
    World changed(WIDTH, HEIGHT, Sky::PAINTED, {}, compared.recording);
    kept.fade_in();
    changed.fade_in();
    if (compared.keep != nullptr) {
        compared.keep(kept);
    }

    change(changed);
    for (int frame = 0; frame < frames; ++frame) {
        for (World* world : {&kept, &changed}) {
            world->world.ease(world->match.built->state, wh::game::frame_slew(FRAME_MS));
            world->tick(world->match.built->state);
            world->skipped_frame(world->match.built->state);
        }
    }

    kept.frame();
    changed.frame();
    return same_pixels(kept.surface, changed.surface);
}

bool same_after(void (*change)(World& world), int frames = 1, const wh::game::MatchLook& look = {}) {
    return same_after(change, {.frames = frames, .look = look});
}

void screen_key(World& world, ScreenMode mode, int presses) {
    for (int press = 0; press < presses; ++press) {
        world.world.cycle_screen_mode(world.match.built->state, mode);
    }
}

// The chat line of the synthetic match as a match played here sets it up on
// the screen, and shown.
wh::controls::ChatLine shown_chat(World& world) {
    wh::controls::ChatLine chat;
    const std::vector<std::string> names = wh::renderer::match_view::chat_names(world.match.built->settings);
    const std::vector<std::string_view> named(names.begin(), names.end());
    wh::controls::set_up_chat(chat, {}, {.names = named, .local = world.match.built->settings.local_player}, HEIGHT);
    world.world.show_chat(chat);
    return chat;
}

// A line for everyone from participant 0: "hi".
wh::sim::Command everyone_line() {
    constexpr std::size_t WORDS = 296 / 4;
    std::vector<std::int32_t> payload(WORDS, 0);
    payload[2] = -1;
    payload[3] = 0x6968;
    return {.id = wh::sim::MessageId::CHAT, .payload = std::move(payload), .size = 296};
}

}  // namespace

// Each world takes a while to build, so the screen keys' checks are split
// in cases of a few worlds each.
TEST_CASE("Insert steps the detail level down from the most to none, and on round to the most again", "[game]") {
    // The most detail is 5; the next press is none, then one more a press.
    CHECK_FALSE(same_after([](World& world) { screen_key(world, ScreenMode::BACKGROUND, 1); }));
    CHECK(same_after([](World& world) { screen_key(world, ScreenMode::BACKGROUND, 6); }));
}

TEST_CASE("Insert pressed three times from the most detail draws detail 2", "[game]") {
    CHECK(same_after([](World& world) { screen_key(world, ScreenMode::BACKGROUND, 3); }, 1,
                     wh::game::MatchLook{.detail = 2}));
}

TEST_CASE("Delete leaves off one more of the worms' tags a press, and shows them again after the last", "[game]") {
    // From the one left off at the start, four presses go round: 2, 3, 0
    // and 1 again.
    CHECK_FALSE(same_after([](World& world) { screen_key(world, ScreenMode::WORM_LABELS, 1); }));
    CHECK(same_after([](World& world) { screen_key(world, ScreenMode::WORM_LABELS, 4); }));
}

TEST_CASE("Delete starts with one of the worms' tags left off, so two presses leave them all off", "[game]") {
    // With every tag left off, drawing the tags see-through changes nothing;
    // with one still drawn it does.
    const auto left_off = [](World& world) { screen_key(world, ScreenMode::WORM_LABELS, 2); };
    CHECK(same_after(
        [](World& world) {
            screen_key(world, ScreenMode::WORM_LABELS, 2);
            screen_key(world, ScreenMode::TRANSPARENT_LABELS, 1);
        },
        {.keep = left_off}));
    CHECK_FALSE(same_after(
        [](World& world) {
            screen_key(world, ScreenMode::WORM_LABELS, 1);
            screen_key(world, ScreenMode::TRANSPARENT_LABELS, 1);
        },
        {.keep = [](World& world) { screen_key(world, ScreenMode::WORM_LABELS, 1); }}));
}

TEST_CASE("Alt+Delete turns the see-through tags on, and the next press off", "[game]") {
    CHECK(same_after([](World& world) { screen_key(world, ScreenMode::TRANSPARENT_LABELS, 1); }, 1,
                     wh::game::MatchLook{.see_through_tags = true}));
    CHECK(same_after([](World& world) { screen_key(world, ScreenMode::TRANSPARENT_LABELS, 2); }));
}

TEST_CASE("Shift+Alt+Delete turns a recording's precise clocks off from their start", "[game]") {
    // The precise clocks are a recording's: a recording's world shows them
    // changed.
    const auto precise = [](World& world) { screen_key(world, ScreenMode::PRECISE_CLOCKS, 1); };
    CHECK_FALSE(same_after(precise, {.recording = true}));
    CHECK(same_after(precise, {.look = wh::game::MatchLook{.replay_info = false}, .recording = true}));
}

TEST_CASE("Shift+Alt+Delete pressed again turns a recording's precise clocks back on", "[game]") {
    CHECK(same_after([](World& world) { screen_key(world, ScreenMode::PRECISE_CLOCKS, 2); }, {.recording = true}));
}

TEST_CASE("Shift+Delete slides the energy bars out of sight, and again back in", "[game]") {
    // The energy bars slide by two-thirds of the frame's speed: well within the
    // frames given.
    constexpr int SLID = 100;
    CHECK_FALSE(same_after([](World& world) { world.world.toggle_energy_bars(); }, SLID));
    CHECK(same_after(
        [](World& world) {
            world.world.toggle_energy_bars();
            world.world.ease(world.match.built->state, wh::game::frame_slew(20));
            world.world.toggle_energy_bars();
        },
        SLID));
}

TEST_CASE("the chat band slides down over the top of the screen while the chat line is open", "[game]") {
    World world;
    world.fade_in();
    wh::controls::ChatLine chat = shown_chat(world);
    const wh::game::ChatPanel* panel = world.resources->chat();
    REQUIRE(panel != nullptr);
    world.frame();
    CHECK(panel->band_rows() == 0);

    chat.open = true;
    world.world.follow_chat(chat, false);
    std::uint64_t now = 0;
    for (int frame = 0; frame < 50; ++frame) {
        now += 20;
        world.world.chat_timing(now, 1, wh::game::frame_slew(20));
    }

    // A cell of 12 for each of the open line's lines and one more, and 6.
    const std::int32_t band = panel->band_rows();
    CHECK(band == (12 * (chat.open_lines + 1)) + 6);
    world.frame();
    // The band's foot is at its rows: the screen's rows above show the
    // band picture's from as far up it.
    const std::int32_t above = panel->band_height() - band;
    for (const std::int32_t y : {0, band / 2, band - 3}) {
        for (const std::int32_t x : {0, WIDTH / 2, WIDTH - 1}) {
            CAPTURE(x, y);
            CHECK(world.surface.at(x, y) == panel->band().at(x, y + above));
        }
    }

    // Shut, it slides away again.
    chat.open = false;
    world.world.follow_chat(chat, false);
    for (int frame = 0; frame < 50; ++frame) {
        now += 20;
        world.world.chat_timing(now, 1, wh::game::frame_slew(20));
    }

    CHECK(panel->band_rows() == 0);
}

TEST_CASE("the chat lines heard go into the chat's history, the last 32 of them", "[game]") {
    World world;
    const wh::controls::ChatLine chat = shown_chat(world);
    const wh::game::ChatPanel* panel = world.resources->chat();
    REQUIRE(panel != nullptr);
    // A command that isn't a line is passed over.
    world.world.hear_chat(std::vector<wh::sim::Command>{{.id = wh::sim::MessageId::FRAME}, everyone_line()}, chat);
    REQUIRE(panel->posted().size() == 1);
    // The synthetic match names no participant: the line is a notice's.
    CHECK(panel->posted().front().text == "[hi]");
    CHECK(panel->posted().front().font == wh::renderer::match_view::chat_fonts(HEIGHT).notice);

    for (int line = 0; line < 40; ++line) {
        world.world.hear_chat(std::vector<wh::sim::Command>{everyone_line()}, chat);
    }

    CHECK(panel->posted().size() == 32);
}

TEST_CASE("a match's frame carries the lights and particles its view shows, in the picture's pixels", "[game]") {
    World world;
    world.fade_in();
    const wh::sim::MatchState& state = world.match.built->state;
    const std::int32_t map_centre_x = state.setup.map_left.whole() + (state.setup.map_width / 2);
    const std::int32_t map_centre_y = state.setup.map_top.whole() + (state.setup.map_height / 2);
    wh::sim::ExplosionEffects near{};
    near.blast.x = Fixed::from_int(map_centre_x);
    near.blast.y = Fixed::from_int(map_centre_y);
    near.blast.strength = 100;
    wh::sim::ExplosionEffects far{};
    far.blast.x = Fixed::from_int(-100000);
    far.blast.y = Fixed::from_int(-100000);
    far.blast.strength = 1;
    world.world.on_event(near);
    world.world.on_event(far);
    world.world.after_step(state);
    const wh::game::WorldFrame frame = world.world.frame(state, world.times);
    // The far blast's light and particles miss the picture.
    REQUIRE(frame.effects.lights.size() == 1);
    CHECK(frame.effects.lights.front().radius == 300);
    CHECK(frame.effects.lights.front().x >= 0);
    CHECK(frame.effects.lights.front().x < WIDTH);
    CHECK(frame.effects.lights.front().y >= 0);
    CHECK(frame.effects.lights.front().y < HEIGHT);
    REQUIRE(frame.effects.particles.size() == 30);
    CHECK(std::ranges::any_of(frame.effects.particles,
                              [](const auto& particle) { return particle.blend == wh::renderer::gpu::Blend::ADD; }));
    CHECK(std::ranges::any_of(frame.effects.particles,
                              [](const auto& particle) { return particle.blend == wh::renderer::gpu::Blend::MIX; }));
}

TEST_CASE("the chat band is as wide as the screen, resized too", "[game]") {
    constexpr std::int32_t WIDER = 800;
    World world;
    static_cast<void>(shown_chat(world));
    const wh::game::ChatPanel* panel = world.resources->chat();
    REQUIRE(panel != nullptr);
    CHECK(panel->band().width() == WIDTH);
    world.world.resize({.world = {.width = WIDER, .height = HEIGHT}, .hud = std::nullopt});
    CHECK(panel->band().width() == WIDER);
    static_cast<void>(world.skipped_frame(world.match.built->state));
}

TEST_CASE("a match's world keeps no sky terrain mask when sky shadows are off or the CPU draws", "[game]") {
    {
        World world;
        world.fade_in();
        const wh::sim::MatchState& state = world.match.built->state;
        const wh::game::WorldFrame frame = world.drawn_frame(state);
        CHECK(frame.effects.sky.pixels.empty());
        CHECK(frame.effects.sky.width == 0);
        CHECK(frame.effects.sky.revision == 0);
    }
    {
        World world(WIDTH, HEIGHT, Sky::PAINTED, {}, false, DrawBackend::CPU, true);
        world.fade_in();
        const wh::game::WorldFrame frame = world.world.frame(world.match.built->state, world.times);
        CHECK(frame.effects.sky.pixels.empty());
        CHECK(frame.effects.sky.revision == 0);
    }
}

TEST_CASE("a match's world owns its sky terrain mask across backend switches", "[game]") {
    // SDL to CPU drops the mask; back to SDL builds it from the displayed land.
    {
        World world(WIDTH, HEIGHT, Sky::PAINTED, {}, false, DrawBackend::SDL, true);
        world.fade_in();
        const wh::sim::MatchState& state = world.match.built->state;
        const wh::game::WorldFrame on_sdl = world.drawn_frame(state);
        REQUIRE_FALSE(on_sdl.effects.sky.pixels.empty());
        world.world.set_backend(DrawBackend::CPU);
        const wh::game::WorldFrame on_cpu = world.world.frame(state, world.times);
        CHECK(on_cpu.effects.sky.pixels.empty());
        world.world.set_backend(DrawBackend::SDL);
        const wh::game::WorldFrame again = world.drawn_frame(state);
        CHECK_FALSE(again.effects.sky.pixels.empty());
    }
    // A CPU-created match with shadows requested gains the mask on SDL, from
    // the displayed land, while a pending crater waits its frame.
    {
        World reference(WIDTH, HEIGHT, Sky::PAINTED, {}, false, DrawBackend::SDL, true);
        reference.fade_in();
        const wh::sim::MatchState& reference_state = reference.match.built->state;
        const wh::game::WorldFrame reference_frame = reference.drawn_frame(reference_state);
        REQUIRE_FALSE(reference_frame.effects.sky.pixels.empty());
        const std::size_t before = reference.land_shown();
        REQUIRE(before > 0);
        const wh::renderer::ImageView reference_terrain{.width = reference_frame.effects.sky.width,
                                                        .height = reference_frame.effects.sky.height,
                                                        .stride = reference_frame.effects.sky.width,
                                                        .pixels = reference_frame.effects.sky.pixels};
        std::int32_t land_x = -1;
        std::int32_t land_y = -1;
        for (std::int32_t y = std::max(reference_frame.effects.sky.top + 120, 5);
             y < std::min(reference_frame.effects.sky.top + HEIGHT - 120, reference_terrain.height - 5) && land_x < 0;
             ++y) {
            for (std::int32_t x = std::max(reference_frame.effects.sky.left + 120, 5);
                 x < std::min(reference_frame.effects.sky.left + WIDTH - 120, reference_terrain.width - 5); ++x) {
                bool solid = true;
                for (std::int32_t dy = -4; dy <= 4 && solid; ++dy) {
                    for (std::int32_t dx = -4; dx <= 4 && solid; ++dx) {
                        solid = reference_terrain.at(x + dx, y + dy).value_or(0) != 0;
                    }
                }

                if (solid) {
                    land_x = x;
                    land_y = y;
                    break;
                }
            }
        }

        REQUIRE(land_x >= 0);
        World world(WIDTH, HEIGHT, Sky::PAINTED, {}, false, DrawBackend::CPU, true);
        world.fade_in();
        const wh::sim::MatchState& state = world.match.built->state;
        CHECK(world.world.frame(state, world.times).effects.sky.pixels.empty());

        wh::sim::ExplosionEffects blast{};
        blast.blast.x = Fixed::from_int(land_x);
        blast.blast.y = Fixed::from_int(land_y);
        blast.blast.strength = 100;
        blast.crater_radius = 100;
        world.world.on_event(blast);
        world.world.after_step(state);

        // Switching to SDL with the crater pending keeps the normal one-frame
        // delay: the first frame shows and masks the old displayed land.
        world.world.set_backend(DrawBackend::SDL);
        const wh::game::WorldFrame first = world.drawn_frame(state);
        REQUIRE_FALSE(first.effects.sky.pixels.empty());
        CHECK(world.land_shown() == before);
        CHECK(first.effects.sky.width == reference_frame.effects.sky.width);
        CHECK(first.effects.sky.height == reference_frame.effects.sky.height);
        CHECK(first.effects.sky.left == reference_frame.effects.sky.left);
        CHECK(first.effects.sky.top == reference_frame.effects.sky.top);
        CHECK(std::ranges::equal(first.effects.sky.pixels, reference_frame.effects.sky.pixels));
        const std::uint64_t first_revision = first.effects.sky.revision;
        const std::vector<std::uint8_t> first_mask(first.effects.sky.pixels.begin(), first.effects.sky.pixels.end());

        // The second frame shows the crater and its mask in step.
        const wh::game::WorldFrame second = world.drawn_frame(state);
        CHECK(second.effects.sky.revision > first_revision);
        CHECK_FALSE(std::ranges::equal(second.effects.sky.pixels, first_mask));
        CHECK(world.land_shown() < before);
    }
}

TEST_CASE("a match's world exports sky terrain with lighting and particles off", "[game]") {
    World world(WIDTH, HEIGHT, Sky::PAINTED, wh::game::MatchLook{.lighting = LightingLevel::OFF, .particles = false},
                false, DrawBackend::SDL, true);
    world.fade_in();
    const wh::game::WorldFrame frame = world.drawn_frame(world.match.built->state);
    CHECK_FALSE(frame.effects.sky.pixels.empty());
    CHECK(frame.effects.lights.empty());
    CHECK(frame.effects.particles.empty());
}

TEST_CASE("a match's world carries the map-anchored terrain mask the sky light reads", "[game]") {
    World world(WIDTH, HEIGHT, Sky::PAINTED, {}, false, DrawBackend::SDL, true);
    world.fade_in();
    const wh::sim::MatchState& state = world.match.built->state;
    const wh::game::WorldFrame first = world.drawn_frame(state);
    REQUIRE(first.effects.sky.width > 0);
    REQUIRE(first.effects.sky.height > 0);
    CHECK(first.effects.sky.stride >= first.effects.sky.width);
    CHECK(first.effects.sky.pixels.size() >=
          static_cast<std::size_t>(first.effects.sky.stride) * static_cast<std::size_t>(first.effects.sky.height));
    const std::int32_t start_left = first.effects.sky.left;
    const std::int32_t start_top = first.effects.sky.top;
    const std::uint64_t start_revision = first.effects.sky.revision;
    REQUIRE(first.effects.sky.dirty.has_value());
    const auto first_dirty = first.effects.sky.dirty.value();
    CHECK(first_dirty.left == 0);
    CHECK(first_dirty.top == 0);
    CHECK(first_dirty.right == first.effects.sky.width);
    CHECK(first_dirty.bottom == first.effects.sky.height);

    // Panning the camera moves the view's map origin by the same whole
    // pixels, while the terrain mask and its revision stay as they were.
    const Fixed centre_x = Fixed::from_int(state.setup.map_left.whole() + (state.setup.map_width / 2));
    const Fixed centre_y = Fixed::from_int(state.setup.map_top.whole() + (state.setup.map_height / 2));
    world.world.place_camera({.target = {.x = centre_x + Fixed::from_int(3), .y = centre_y + Fixed::from_int(2)},
                              .ticked = {.x = centre_x + Fixed::from_int(3), .y = centre_y + Fixed::from_int(2)}});
    const wh::game::WorldFrame panned = world.drawn_frame(state);
    const std::vector<std::uint8_t> before_edit_sky(panned.effects.sky.pixels.begin(), panned.effects.sky.pixels.end());
    CHECK(panned.effects.sky.left == start_left + 3);
    CHECK(panned.effects.sky.top > start_top);
    CHECK(panned.effects.sky.revision == start_revision);

    // A land edit reaches the sky's terrain mask one frame later, together
    // with the displayed landscape, never before it. Pick solid land inside
    // the view so the crater visibly changes both.
    const wh::renderer::ImageView shown_terrain{.width = panned.effects.sky.width,
                                                .height = panned.effects.sky.height,
                                                .stride = panned.effects.sky.width,
                                                .pixels = panned.effects.sky.pixels};
    std::int32_t land_x = -1;
    std::int32_t land_y = -1;
    for (std::int32_t y = std::max(panned.effects.sky.top + 120, 5);
         y < std::min(panned.effects.sky.top + HEIGHT - 120, shown_terrain.height - 5) && land_x < 0; ++y) {
        for (std::int32_t x = std::max(panned.effects.sky.left + 120, 5);
             x < std::min(panned.effects.sky.left + WIDTH - 120, shown_terrain.width - 5); ++x) {
            bool solid = true;
            for (std::int32_t dy = -4; dy <= 4 && solid; ++dy) {
                for (std::int32_t dx = -4; dx <= 4 && solid; ++dx) {
                    solid = shown_terrain.at(x + dx, y + dy).value_or(0) != 0;
                }
            }

            if (solid) {
                land_x = x;
                land_y = y;
                break;
            }
        }
    }

    REQUIRE(land_x >= 0);
    const std::size_t whole = world.land_shown();
    wh::sim::ExplosionEffects blast{};
    blast.blast.x = Fixed::from_int(land_x);
    blast.blast.y = Fixed::from_int(land_y);
    blast.blast.strength = 100;
    blast.crater_radius = 100;
    world.world.on_event(blast);
    world.world.after_step(state);
    const wh::game::WorldFrame pending = world.drawn_frame(state);
    const std::vector<std::uint8_t> pending_sky(pending.effects.sky.pixels.begin(), pending.effects.sky.pixels.end());
    CHECK(pending.effects.sky.revision == start_revision);
    CHECK(world.land_shown() == whole);
    CHECK(std::ranges::equal(pending_sky, before_edit_sky));
    const wh::game::WorldFrame edited = world.drawn_frame(state);
    CHECK(edited.effects.sky.revision > start_revision);
    CHECK(world.land_shown() < whole);
    CHECK_FALSE(std::ranges::equal(edited.effects.sky.pixels, pending_sky));
    REQUIRE(edited.effects.sky.dirty.has_value());
    const auto dirty = edited.effects.sky.dirty.value();
    for (std::int32_t y = 0; y < edited.effects.sky.height; ++y) {
        for (std::int32_t x = 0; x < edited.effects.sky.width; ++x) {
            const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(edited.effects.sky.stride)) +
                                   static_cast<std::size_t>(x);
            if (edited.effects.sky.pixels[at] != pending_sky.at(at)) {
                CHECK(x >= dirty.left);
                CHECK(x < dirty.right);
                CHECK(y >= dirty.top);
                CHECK(y < dirty.bottom);
            }
        }
    }
}
