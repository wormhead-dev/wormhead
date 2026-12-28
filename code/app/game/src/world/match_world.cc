// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/match_world.hh>

#include <resources/art_pictures.hh>
#include <resources/match_language.hh>
#include <resources/match_resources.hh>
#include <world/chat_panel.hh>
#include <world/draw_layers.hh>
#include <world/world_raster.hh>

#include <wh/audio/director/listener.hh>
#include <wh/controls/engine/chat_line.hh>
#include <wh/controls/focus/focus_stack.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/game/world/picture_sizes.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/driver/display_driver.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/record.hh>
#include <wh/renderer/list/sort_key.hh>
#include <wh/renderer/match_view/camera/camera_view.hh>
#include <wh/renderer/match_view/hud/chat_panel.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/renderer/match_view/hud/phone.hh>
#include <wh/renderer/match_view/match_view.hh>
#include <wh/renderer/match_view/world/landscape_binding.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/resolve/camera.hh>
#include <wh/renderer/resolve/drain.hh>
#include <wh/renderer/resolve/driver_call.hh>
#include <wh/sim/command.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/state/camera_focus.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/teams/cursor_view.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

namespace match_view = renderer::match_view;

using math::Fixed;

// The falling debris 80 pixels deep, as WA has it out of the box.
constexpr std::int32_t DEBRIS_PARALLAX = 80;
// The UI palette's entry the flat sky is drawn in.
constexpr std::size_t UI_BACKDROP = 8;
// The view's height is even.
constexpr std::int32_t EVEN = ~1;
constexpr std::int32_t BLACK = 0;

// The frame's parts the view can refuse to draw, as a warning names them.
constexpr std::size_t PARTS = 16;
constexpr std::array<std::string_view, PARTS> PART_NAMES{
    "the turn's timer",    "the board",        "the replay's clock", "the teams' panel",
    "a line of the board", "the land's view",  "the land",           "the wind bar",
    "the objects",         "the shots",        "the worms",          "the worms' icons",
    "the teams' strip",    "the ready prompt", "the pop-ups",        "the round's status"};

std::array<bool, PARTS> refused_parts(const match_view::FrameRefusals& refusals) {
    return {refusals.turn_timer.has_value(),  refusals.board.has_value(),        refusals.replay_clock.has_value(),
            refusals.team_panel.has_value(),  refusals.board_line.has_value(),   refusals.landscape_view.has_value(),
            refusals.landscape.has_value(),   refusals.wind_bar.has_value(),     refusals.objects.has_value(),
            refusals.projectiles.has_value(), refusals.worms.has_value(),        refusals.worm_icons.has_value(),
            refusals.team_strip.has_value(),  refusals.ready_prompt.has_value(), refusals.popups.has_value(),
            refusals.wormhead_hud.has_value()};
}

// Every camera record starts on the map's centre.
match_view::CameraPoint map_centre(const sim::MatchState& match) {
    return {.x = Fixed::from_raw(Fixed::from_int(match.setup.map_width).raw() / 2),
            .y = Fixed::from_raw(Fixed::from_int(match.setup.map_height).raw() / 2)};
}

std::optional<match_view::FocusBox> used_box(const sim::FocusBox& box) {
    if (box.used == 0) {
        return std::nullopt;
    }

    return match_view::FocusBox{.left = box.left, .top = box.top, .right = box.right, .bottom = box.bottom};
}

// What the match wants the camera on at a display tick.
match_view::FocusRecords focus_records(const sim::MatchState& match) {
    const sim::CameraFocus& focus = match.transient.camera_focus;
    match_view::FocusRecords records{
        .set = used_box(focus.set), .by_reason = {}, .frame = static_cast<std::int32_t>(match.data.frame.frame)};
    for (std::size_t reason = 0; reason < records.by_reason.size(); ++reason) {
        records.by_reason.at(reason) = used_box(focus.by_reason.at(reason));
    }

    return records;
}

// Where the view's world is placed on the picture: the drained camera's
// whole-pixel place (the projection's convention), the view's centre, and
// the view's clip rectangle on the picture.
struct ScreenPlace {
    std::int64_t camera_x = 0;
    std::int64_t camera_y = 0;
    std::int32_t centre_x = 0;
    std::int32_t centre_y = 0;
    renderer::ClipRect clip{};
};

ScreenPlace screen_place(const renderer::Camera& camera, std::int32_t centre_x, std::int32_t centre_y,
                         const renderer::ClipRect& clip) {
    return {.camera_x = camera.x.whole(),
            .camera_y = camera.y.whole(),
            .centre_x = centre_x,
            .centre_y = centre_y,
            .clip = clip};
}

// The lights the view shows now, in the picture's pixels as the frame's
// queue is drawn (the camera at the view's centre); those whose light misses
// the view are left out, so the lighting's budget goes to what shows.
std::vector<renderer::gpu::Light> screen_lights(std::span<const match_view::SceneLight> lights,
                                                const ScreenPlace& place) {
    std::vector<renderer::gpu::Light> shown;

    for (const match_view::SceneLight& light : lights) {
        const std::int64_t x = std::int64_t{light.x} - place.camera_x + place.centre_x;
        const std::int64_t y = std::int64_t{light.y} - place.camera_y + place.centre_y;
        if (light.radius <= 0 || x + light.radius <= place.clip.left || y + light.radius <= place.clip.top ||
            x - light.radius >= place.clip.right || y - light.radius >= place.clip.bottom) {
            continue;
        }

        constexpr std::int64_t BOUND = renderer::gpu::LIGHT_CENTRE_BOUND;
        shown.push_back(renderer::gpu::Light{.x = static_cast<std::int32_t>(std::clamp(x, -BOUND, BOUND)),
                                             .y = static_cast<std::int32_t>(std::clamp(y, -BOUND, BOUND)),
                                             .radius = light.radius,
                                             .colour = light.colour,
                                             .strength = light.strength});
    }

    return shown;
}

// The view's particles on the picture, from the drained camera's whole-pixel
// place (in 16ths of a pixel) to the view's centre on the picture; those
// wholly outside the view are left out.
std::vector<renderer::gpu::Particle> screen_particles(std::span<const match_view::SceneParticle> particles,
                                                      const ScreenPlace& place) {
    constexpr std::int64_t UNIT = 16;
    constexpr std::int64_t BOUND = renderer::gpu::PARTICLE_CENTRE_BOUND;
    const std::int64_t left = static_cast<std::int64_t>(place.clip.left) * UNIT;
    const std::int64_t top = static_cast<std::int64_t>(place.clip.top) * UNIT;
    const std::int64_t right = static_cast<std::int64_t>(place.clip.right) * UNIT;
    const std::int64_t bottom = static_cast<std::int64_t>(place.clip.bottom) * UNIT;
    std::vector<renderer::gpu::Particle> shown;

    for (const match_view::SceneParticle& particle : particles) {
        const std::int64_t x =
            std::int64_t{particle.x} - (place.camera_x * UNIT) + (static_cast<std::int64_t>(place.centre_x) * UNIT);
        const std::int64_t y =
            std::int64_t{particle.y} - (place.camera_y * UNIT) + (static_cast<std::int64_t>(place.centre_y) * UNIT);
        const std::int64_t reach = std::int64_t{particle.radius} * UNIT;
        if (x + reach <= left || y + reach <= top || x - reach >= right || y - reach >= bottom) {
            continue;
        }

        shown.push_back(
            renderer::gpu::Particle{.x = static_cast<std::int32_t>(std::clamp(x, -BOUND, BOUND)),
                                    .y = static_cast<std::int32_t>(std::clamp(y, -BOUND, BOUND)),
                                    .radius = particle.radius,
                                    .colour = particle.colour,
                                    .strength = particle.strength,
                                    .blend = particle.glows ? renderer::gpu::Blend::ADD : renderer::gpu::Blend::MIX});
    }

    return shown;
}

}  // namespace

MatchWorld::MatchWorld(MatchResources& resources, const sim::SettingsBlock& settings, const sim::MatchState& match,
                       std::int32_t width, std::int32_t height, const MatchLook& look, DrawBackend backend,
                       bool sky_shadows)
    : resources_(resources)
    , settings_(settings)
    , look_(look)
    , sky_shadows_requested_(sky_shadows)
    , sky_shadows_(sky_shadows && backend == DrawBackend::SDL)
    , world_{.width = width, .height = height}
    , hud_(world_)
    , raster_(backend, width, height)
    , driver_(raster_, *resources.art().sprites, resources)
    , hud_raster_(backend, width, height)
    , hud_driver_(hud_raster_, *resources.art().sprites, resources)
    , land_(resources.art(), match, driver_, sky_shadows, sky_shadows && backend == DrawBackend::SDL)
    , view_({.settings = settings,
             .panel_wanted = look.energy_bars,
             .landscape = {.detail = look.detail,
                           .sky_gradient = art_picture_id(ArtPicture::SKY),
                           .backdrop_colour = resources.art().ui.at(UI_BACKDROP),
                           .water_colour = resources.art().water_colour,
                           .debris_parallax = Fixed::from_int(DEBRIS_PARALLAX)},
             .sky_gradient_column = resources.sky_column(),
             .weapon_names = resources.language().weapon_names(),
             .ready_label = resources.language().ready_label(),
             .lighting = backend == DrawBackend::SDL && look.lighting_on(),
             .particles = backend == DrawBackend::SDL && look.particles})
    , camera_view_(map_centre(match)) {
    const match_view::CameraPoint centre = map_centre(match);
    camera_ = {.x = centre.x, .y = centre.y, .anchor_x = centre.x, .anchor_y = centre.y};
    // The cursor starts in the map's middle too, where a worm still to place
    // waits for it.
    cursor_ = {.x = centre.x, .y = centre.y};

    if (const auto& blend = resources.art().blend) {
        driver_.set_blend_tables(blend->additive, blend->linear_light, blend->mask_row);
        hud_driver_.set_blend_tables(blend->additive, blend->linear_light, blend->mask_row);
    }
}

MatchWorld::MatchWorld(CloneTag /*tag*/, const MatchWorld& other, MatchResources& resources_copy,
                       sim::MatchState& copy_match)
    : resources_(resources_copy)
    , settings_(other.settings_)
    , look_(other.look_)
    , sky_shadows_requested_(other.sky_shadows_requested_)
    , sky_shadows_(other.sky_shadows_)
    , tags_left_off_(other.tags_left_off_)
    , panel_key_(other.panel_key_)
    , world_(other.world_)
    , hud_(other.hud_)
    , hud_apart_(other.hud_apart_)
    , raster_(other.raster_.backend(), other.world_.width, other.world_.height)
    , driver_(raster_, *resources_copy.art().sprites, resources_copy)
    , hud_raster_(other.raster_.backend(), other.hud_.width, other.hud_.height)
    , hud_driver_(hud_raster_, *resources_copy.art().sprites, resources_copy)
    , land_(resources_copy.art(), copy_match, driver_, other.sky_shadows_requested_, other.sky_shadows_)
    , view_(other.view_)
    , fade_(other.fade_)
    , camera_view_(other.camera_view_)
    , camera_(other.camera_)
    , cursor_(other.cursor_)
    , free_look_(other.free_look_)
    , escape_menu_(other.escape_menu_)
    , phone_(other.phone_)
    , chat_shown_(other.chat_shown_)
    , band_rows_(other.band_rows_)
    , last_view_height_(other.last_view_height_)
    , frame_toggle_(other.frame_toggle_)
    , palette_(other.palette_)
    , layers_(other.layers_)
    , warned_(other.warned_) {
    if (const auto& blend = resources_copy.art().blend) {
        driver_.set_blend_tables(blend->additive, blend->linear_light, blend->mask_row);
        hud_driver_.set_blend_tables(blend->additive, blend->linear_light, blend->mask_row);
    }

    land_.put_back(other.land_.keep());
    view_.reset_picture_caches();
}

std::unique_ptr<MatchWorld> MatchWorld::clone_for_stage(sim::MatchState& copy_match,
                                                        MatchResources& resources_copy) const {
    return std::unique_ptr<MatchWorld>(new MatchWorld(CloneTag{}, *this, resources_copy, copy_match));
}

void MatchWorld::on_event(const sim::MatchEvent& event) noexcept {
    view_.on_event(event, resources_.language());
    if (const auto* chip = std::get_if<sim::ChipThrown>(&event)) {
        view_.throw_chip(*chip, land_.view());
    }

    land_.on_event(event);
    follow_cursor(event);

    if (const auto* reset = std::get_if<sim::CameraFocusReset>(&event)) {
        camera_view_.reset_level(reset->level);
    } else if (const auto* hold = std::get_if<sim::CameraHold>(&event)) {
        camera_view_.hold(hold->frames);
    }
}

void MatchWorld::follow_cursor(const sim::MatchEvent& event) {
    if (const auto* taken = std::get_if<sim::CursorTaken>(&event)) {
        // Over the worm, or no lower than the water for a worm still to place.
        if (taken->awaiting_spawn) {
            cursor_.y = Fixed::from_raw(std::min(cursor_.y.raw(), taken->y));
        } else {
            cursor_.x = Fixed::from_raw(taken->x);
            cursor_.y = Fixed::from_raw(taken->y);
        }
    } else if (const auto* placed = std::get_if<sim::CursorPlaced>(&event)) {
        cursor_.x = Fixed::from_raw(placed->x);
        cursor_.y = Fixed::from_raw(placed->y);
    } else if (const auto* kept = std::get_if<sim::CursorKeptInView>(&event)) {
        // A girder's picture is kept on the map.
        const sim::CursorPoint moved = sim::kept_in_view(*kept, {.x = cursor_.x.raw(), .y = cursor_.y.raw()});
        cursor_.x = Fixed::from_raw(moved.x);
        cursor_.y = Fixed::from_raw(moved.y);
    }
}

renderer::DisplayDriver& MatchWorld::hud_driver(renderer::gpu::Layer& layer) {
    if (hud_apart_) {
        return hud_driver_;
    }

    if (layer != renderer::gpu::Layer::HUD) {
        layer = renderer::gpu::Layer::HUD;
        if (const std::optional<std::size_t> first_op = raster_.start_op()) {
            layers_.push_back({.first_op = *first_op, .layer = layer});
        }
    }

    return driver_;
}

void MatchWorld::draw_phone(const ViewSize& view, std::int32_t time_shown, renderer::gpu::Layer& layer) {
    for (const auto& sprite : phone_.sprites(view.width, view.height, time_shown, view_.lean(), false, 0)) {
        if (!sprite) {
            continue;
        }

        if (const auto done = hud_driver(layer).draw(*sprite); !done && !std::exchange(warned_.display, true)) {
            spdlog::warn("the display doesn't draw a part of the match (display error {})",
                         std::to_underlying(done.error()));
        }
    }
}

// The band's own centre and clip, then the rule along its foot on the whole
// screen.
void MatchWorld::draw_chat(const ViewSize& view, std::int32_t band, std::int32_t frames_shown,
                           renderer::gpu::Layer& layer) {
    ChatPanel* chat = resources_.chat();
    if (chat == nullptr) {
        return;
    }

    renderer::DisplayDriver& driver = hud_driver(layer);
    const PictureSize& picture = hud_apart_ ? hud_ : world_;
    driver.set_view_centre(Fixed::from_int(picture.width / 2), Fixed::from_int(band - (chat->band_height() / 2)));
    driver.set_clip_rect(Fixed::from_int(0), Fixed::from_int(0), Fixed::from_int(picture.width), Fixed::from_int(band));
    const auto screen = chat->draw(band, frames_shown, art_picture_id(ArtPicture::CHAT_BAND));
    if (!screen) {
        if (!std::exchange(warned_.chat, true)) {
            spdlog::warn("the chat band isn't drawn (chat panel error {})", std::to_underlying(screen.error()));
        }
    } else {
        std::vector<renderer::driver::Call> calls{screen->band};
        if (screen->rule) {
            calls.emplace_back(*screen->rule);
        }

        for (std::size_t at = 0; at < calls.size(); ++at) {
            if (at == 1) {
                driver.set_clip_rect(Fixed::from_int(0), Fixed::from_int(0), Fixed::from_int(picture.width),
                                     Fixed::from_int(picture.height));
                driver.set_view_centre(Fixed::from_int(0), Fixed::from_int(0));
            }

            if (const auto done = driver.draw(calls.at(at)); !done && !std::exchange(warned_.display, true)) {
                spdlog::warn("the display doesn't draw a part of the match (display error {})",
                             std::to_underlying(done.error()));
            }
        }
    }

    place_view(driver, picture, view, band);
}

// After the list's drain, as WA.exe draws it: over the HUD, on the HUD's own
// picture when it has one.
void MatchWorld::draw_escape_menu(std::int32_t view_width, renderer::gpu::Layer& layer) {
    renderer::match_view::PauseMenu& menu = resources_.pause_menu();
    if (menu.menu_slide() == 0 && menu.confirmation_slide() == 0) {
        return;
    }

    renderer::DisplayDriver& driver = hud_driver(layer);
    for (const renderer::driver::Call& call :
         menu.draw(escape_menu_, view_width, resources_.fonts(), art_picture_id(ArtPicture::PAUSE_MENU),
                   art_picture_id(ArtPicture::PAUSE_CONFIRMATION))) {
        if (const auto done = driver.draw(call); !done && !std::exchange(warned_.display, true)) {
            spdlog::warn("the display doesn't draw a part of the match (display error {})",
                         std::to_underlying(done.error()));
        }
    }
}

void MatchWorld::show_chat(const controls::ChatLine& chat) {
    const PictureSize& picture = hud_apart_ ? hud_ : world_;
    resources_.show_chat(chat, settings_, picture.width, picture.height);
}

void MatchWorld::follow_chat(const controls::ChatLine& chat, bool away) {
    chat_shown_ = chat.open || chat.history;
    if (ChatPanel* panel = resources_.chat()) {
        panel->follow(chat, away);
    }
}

void MatchWorld::hear_chat(std::span<const sim::Command> lines, const controls::ChatLine& chat) {
    phone_.hear(lines, settings_.local_player);
    if (ChatPanel* panel = resources_.chat()) {
        panel->hear(lines, chat);
    }
}

void MatchWorld::chat_timing(std::uint64_t now_ms, std::int32_t ticks, const FrameSlew& slew) {
    if (ChatPanel* panel = resources_.chat()) {
        panel->timing(now_ms, ticks, slew.speed, slew.slew.decay);
    }
}

void MatchWorld::follow_panel(const sim::MatchState& match, controls::WeaponPanel& panel,
                              const controls::FocusStack& pointer) {
    if (const auto refused = resources_.follow_panel(match, panel, pointer);
        refused && !std::exchange(warned_.panel, true)) {
        spdlog::warn("the weapon panel's picture isn't all drawn (panel error {})", std::to_underlying(*refused));
    }
}

void MatchWorld::after_step(const sim::MatchState& match) {
    view_.after_step(match);
    land_.after_step(match);
    fade_.after_step(match);
}

void MatchWorld::reloaded() { view_.reloaded(); }

void MatchWorld::display_tick(const sim::MatchState& match) {
    view_.presentation(match);
    fade_.tick(false);
    const ViewSize view = view_size(match);
    camera_view_.tick(focus_records(match), view.width, view.height, free_look_);
}

void MatchWorld::skip_fade_in() {
    // The display ticks of the fade, all at once: each moves it toward 0.
    while (fade_.state().to_black > 0) {
        fade_.tick(false);
    }
}

MatchLook MatchWorld::look() const {
    MatchLook seen = look_;
    // A Shift+Delete not yet slid toggles where the bars are wanted.
    seen.energy_bars = view_.slides().panel_wanted != panel_key_;
    return seen;
}

void MatchWorld::cycle_screen_mode(const sim::MatchState& match, controls::ScreenMode mode) {
    switch (mode) {
    case controls::ScreenMode::BACKGROUND: {
        const match_view::LandscapeLook& landscape = view_.landscape_look();
        look_.detail = controls::next_background(landscape.detail, landscape.sky_in_bands);
        view_.set_detail(look_.detail);
        break;
    }
    case controls::ScreenMode::WORM_LABELS:
        tags_left_off_ = controls::next_worm_labels(tags_left_off_, match.data.random.score_spending_blocked != 0);
        break;
    case controls::ScreenMode::TRANSPARENT_LABELS:
        look_.see_through_tags = !look_.see_through_tags;
        break;
    case controls::ScreenMode::PRECISE_CLOCKS:
        look_.replay_info = !look_.replay_info;
        break;
    }
}

void MatchWorld::ease(const sim::MatchState& match, const FrameSlew& slew) {
    view_.slide(match, {.speed = slew.speed,
                        .panel_key = std::exchange(panel_key_, false),
                        .panel_slide_target = resources_.panel_slide_target()});
    phone_.timing(slew.slew, chat_shown_);

    // The steps read the camera as eased toward where the ticks moved it.
    camera_view_.ease(slew.slew.camera_ease, false);
    renderer::Camera stepped = camera_;
    stepped.x = camera_view_.ticked().x;
    stepped.y = camera_view_.ticked().y;
    view_.step_camera(stepped);
}

WorldFrame MatchWorld::frame(const sim::MatchState& match, const FrameTimes& times) {
    land_.begin_frame();
    frame_toggle_ ^= 1U;
    driver_.set_frame_toggle(frame_toggle_);
    hud_driver_.set_frame_toggle(frame_toggle_);

    // The chat band's rows are the HUD's; the world's view loses as many of
    // its own.
    const ChatPanel* chat = resources_.chat();
    const std::int32_t band = chat != nullptr ? chat->band_rows() : 0;
    band_rows_ = hud_apart_ && hud_.height > 0
                     ? static_cast<std::int32_t>(std::int64_t{band} * world_.height / hud_.height)
                     : band;
    const ViewSize view = view_size(match);
    const std::int32_t view_top = std::max((world_.height - view.height) / 2, band_rows_);
    // The HUD is placed on the view as its own picture shows it; the world
    // and its camera keep to the world's.
    const ViewSize hud = hud_view(view);
    const sim::MatchSetup& setup = match.setup;
    const match_view::CameraPoint shown =
        camera_view_.frame(times.toward_next, {.view_width = view.width,
                                               .view_height = view.height,
                                               .map_left = setup.map_left,
                                               .map_right = setup.map_right,
                                               .map_top = setup.map_top,
                                               .floor = match_view::camera_floor(match)});
    camera_.x = shown.x;
    camera_.y = shown.y;

    match_view::FrameInput input{
        .look = {},
        .labels = {.tags_left_off = tags_left_off_, .tags_see_through = look_.see_through_tags},
        .drawn_part = times.toward_next,
        .camera = camera_,
        .cursor = cursor_,
        .weapon_panel = resources_.panel_scene(),
        .wormhead_phase = round_label_};
    std::ranges::copy(resources_.art().ui, input.look.palette.begin());
    input.look.view_width = hud.width;
    input.look.view_height = hud.height;
    input.look.last_view_height = last_view_height_ != 0 ? last_view_height_ : hud.height;
    input.look.between_steps = times.toward_next;
    input.look.frames_shown = times.ticks + times.frame_count_offset;
    input.look.time_shown = times.time;
    input.look.replay_end = times.replay_armed_frame;
    input.look.screen_width = world_.width;
    input.look.screen_height = world_.height;
    input.look.precise = look_.replay_info;
    last_view_height_ = hud.height;

    match_view::MatchPictures drawn = resources_.for_frame();
    renderer::DrawList list;
    // A part the view refuses to draw is left out of the frame.
    warn_of(view_.frame(match, input, drawn, list));

    // The frame starts black, margins and all: the background. A HUD's own
    // picture starts clear. The margin fill is marked as the front so the
    // world's effects and particles never draw over the black margins or
    // the rows above the chat band.
    layers_.clear();
    fill(driver_, world_, BLACK);
    if (raster_.backend() == DrawBackend::SDL) {
        layers_.push_back({.first_op = 0, .layer = renderer::gpu::Layer::FRONT});
    }

    place_view(driver_, world_, view, band_rows_);
    if (hud_apart_) {
        fill(hud_driver_, hud_, PictureSizes::HUD_CLEAR);
        place_view(hud_driver_, hud_, hud, band);
    }

    // Each call's layer from its record's key, marked where it changes on
    // the world's picture.
    std::vector<renderer::SortKey> keys;
    std::vector<renderer::RecordType> types;
    std::vector<std::uint8_t> readable;
    const renderer::Camera drained = view_.drain_camera(input);
    renderer::gpu::Layer layer = renderer::gpu::Layer::FRONT;
    if (const auto calls = renderer::drain(list, drained, &keys, &types, &readable)) {
        for (std::size_t at = 0; at < calls->size(); ++at) {
            // What WA places on the screen is the HUD; the rest, the camera moves.
            const bool on_hud = hud_apart_ && renderer::on_screen(types.at(at));
            if (const renderer::gpu::Layer next = layer_of(keys.at(at), readable.at(at) != 0);
                !on_hud && next != layer) {
                layer = next;
                // The CPU draws as WA.exe does: no layers, so no effects.
                if (const std::optional<std::size_t> first_op = raster_.start_op()) {
                    layers_.push_back({.first_op = *first_op, .layer = layer});
                }
            }

            renderer::DisplayDriver& driver = on_hud ? hud_driver_ : driver_;
            if (const auto done = driver.draw(calls->at(at)); !done && !std::exchange(warned_.display, true)) {
                spdlog::warn("the display doesn't draw a part of the match (display error {})",
                             std::to_underlying(done.error()));
            }
        }
    } else if (!std::exchange(warned_.drain, true)) {
        spdlog::warn("a frame's draw list doesn't drain: the frame is left black");
    }

    draw_phone(hud, times.time, layer);
    draw_chat(hud, band, input.look.frames_shown, layer);
    draw_escape_menu(hud.width, layer);

    // The banks' colours flashed and faded, to black by the most any of the
    // match, the round's end and the replay asks.
    const renderer::MatchArt& art = resources_.art();
    palette_ = art.palette;
    renderer::FadeState fade = fade_.state();
    fade.to_black = std::max({fade.to_black, times.round_end_fade, times.replay_fade});
    renderer::apply_fade(
        palette_, {.sprites = art.banks.sprites, .water = art.banks.water, .landscape = art.banks.landscape}, fade);

    // The lights and particles from the view's centre on the world picture,
    // only when the GPU draws the world and the effects are on. Their colours
    // follow the same fade and flash as the palette.
    renderer::gpu::EffectInputs effects;
    effects.fade = fade;
    if (raster_.backend() == DrawBackend::SDL && (look_.lighting_on() || look_.particles || sky_shadows_)) {
        const std::int32_t margin_x = (world_.width - view.width) / 2;
        const ScreenPlace place = screen_place(
            drained, world_.width / 2, view_top + (view.height / 2),
            renderer::ClipRect{
                .left = margin_x, .top = view_top, .right = margin_x + view.width, .bottom = view_top + view.height});
        const math::Fixed between = math::Fixed::from_raw(times.toward_next);
        if (look_.lighting_on()) {
            effects.lights = screen_lights(view_.lights(match, between), place);
        }

        if (look_.particles) {
            effects.particles = screen_particles(view_.particles(between), place);
        }

        if (sky_shadows_) {
            // The land the display's landscape shows is the terrain mask the
            // sky's light reads, anchored to the map so moving the view keeps
            // its cells and shadows fixed. It trails the edited art as the
            // displayed land does.
            const renderer::ImageView terrain = land_.terrain();
            const auto clamp_coordinate = [](std::int64_t value) {
                return static_cast<std::int32_t>(std::clamp<std::int64_t>(
                    value, std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max()));
            };
            std::optional<renderer::gpu::SkyDirtyRect> dirty;
            if (const auto& changed = land_.terrain_dirty()) {
                dirty = renderer::gpu::SkyDirtyRect{
                    .left = changed->left, .top = changed->top, .right = changed->right, .bottom = changed->bottom};
            }

            effects.sky = {.pixels = terrain.pixels,
                           .width = terrain.width,
                           .height = terrain.height,
                           .stride = terrain.stride,
                           .revision = land_.revision(),
                           .left = clamp_coordinate(place.camera_x - place.centre_x),
                           .top = clamp_coordinate(place.camera_y - place.centre_y),
                           .dirty = dirty};
        }
    }

    // The land's changes show from the next frame.
    land_.show_changes();
    return {.world = raster_.take(),
            .hud = hud_apart_ ? std::optional(hud_raster_.take()) : std::nullopt,
            .effects = std::move(effects)};
}

void MatchWorld::resize(const PictureSizes& sizes) {
    const std::int32_t hud_width = sizes.hud.value_or(sizes.world).width;
    if (ChatPanel* chat = resources_.chat(); chat != nullptr && hud_width != (hud_apart_ ? hud_ : world_).width) {
        chat->refit(hud_width);
    }

    // The GPU's targets are resized in place and keep the pictures they
    // hold, so the recorders still know them (WorldRaster::resize).
    world_ = sizes.world;
    raster_.resize(world_.width, world_.height);
    hud_apart_ = sizes.hud.has_value();
    if (sizes.hud) {
        hud_ = *sizes.hud;
        hud_raster_.resize(hud_.width, hud_.height);
    }

    // The HUD is placed by the view of the frame before, which was another
    // screen's: the next frame places it by its own.
    last_view_height_ = 0;
}

void MatchWorld::forget() {
    raster_.forget();
    hud_raster_.forget();
}

void MatchWorld::retire_from(MatchWorld& stage) {
    raster_.retire_ids(stage.raster_.release_ids());
    hud_raster_.retire_ids(stage.hud_raster_.release_ids());
}

void MatchWorld::set_backend(DrawBackend backend) {
    if (backend != raster_.backend()) {
        raster_.reset(backend, world_.width, world_.height);
        hud_raster_.reset(backend, hud_.width, hud_.height);
    }

    const bool on_sdl = backend == DrawBackend::SDL;
    const bool sky_shadows = sky_shadows_requested_ && on_sdl;
    if (sky_shadows != sky_shadows_) {
        sky_shadows_ = sky_shadows;
        land_.set_sky_shadows(sky_shadows);
    }

    view_.set_effects(on_sdl && look_.lighting_on(), on_sdl && look_.particles);
}

audio::Listener MatchWorld::listener(const sim::MatchState& match) const {
    const match_view::CameraPoint shown = camera_view_.shown();
    return {.camera = {.x = shown.x.raw(), .y = shown.y.raw()}, .view_width = view_size(match).width};
}

MatchWorld::ViewSize MatchWorld::view_size(const sim::MatchState& match) const {
    const sim::MatchSetup& setup = match.setup;
    const std::int32_t map_width = (setup.map_right - setup.map_left).whole();
    const std::int32_t map_height = (match_view::camera_floor(match) - setup.map_top).whole() & EVEN;
    return {.width = std::min(map_width, world_.width), .height = std::min(map_height, world_.height - band_rows_)};
}

MatchWorld::ViewSize MatchWorld::hud_view(const ViewSize& view) const {
    if (!hud_apart_) {
        return view;
    }

    const auto scaled = [](std::int32_t side, std::int32_t shown, std::int32_t of) {
        return of > 0 ? static_cast<std::int32_t>(std::int64_t{side} * shown / of) : shown;
    };
    return {.width = scaled(view.width, hud_.width, world_.width),
            .height = scaled(view.height, hud_.height, world_.height)};
}

void MatchWorld::place_view(renderer::DisplayDriver& driver, const PictureSize& picture, const ViewSize& view,
                            std::int32_t band) {
    const std::int32_t margin_x = (picture.width - view.width) / 2;
    const std::int32_t top = std::max((picture.height - view.height) / 2, band);
    driver.set_view_centre(Fixed::from_int(picture.width / 2), Fixed::from_int(top + (view.height / 2)));
    driver.set_clip_rect(Fixed::from_int(margin_x), Fixed::from_int(top), Fixed::from_int(margin_x + view.width),
                         Fixed::from_int(top + view.height));
}

void MatchWorld::fill(renderer::DisplayDriver& driver, const PictureSize& picture, std::int32_t colour) {
    driver.set_view_centre(Fixed::from_int(0), Fixed::from_int(0));
    driver.set_clip_rect(Fixed::from_int(0), Fixed::from_int(0), Fixed::from_int(picture.width),
                         Fixed::from_int(picture.height));
    if (const auto filled = driver.draw(renderer::driver::FillRect{
            .left = 0, .top = 0, .right = picture.width, .bottom = picture.height, .colour = colour});
        !filled && !std::exchange(warned_.fill, true)) {
        spdlog::warn("the display doesn't fill the match's screen (display error {})",
                     std::to_underlying(filled.error()));
    }
}

void MatchWorld::warn_of(const match_view::FrameRefusals& refusals) {
    const std::array<bool, PARTS> refused = refused_parts(refusals);
    for (std::size_t part = 0; part < PARTS; ++part) {
        const std::uint32_t bit = 1U << part;
        if (refused.at(part) && (warned_.parts & bit) == 0) {
            warned_.parts |= bit;
            spdlog::warn("the match's view doesn't draw {}: the frames go without it", PART_NAMES.at(part));
        }
    }
}

}  // namespace wh::game
