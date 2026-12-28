// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <screens/match_zoom.hh>
#include <screens/screen_request.hh>
#include <screens/simultaneous_round_loop.hh>
#include <screens/wheel_notches.hh>
#include <screens/world_picture.hh>

#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/devices/stick_pointer.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/game/world/picture_sizes.hh>
#include <wh/gpu/zoom_canvas.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>
#include <wh/ui/input.hh>

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::app {

namespace test {
struct AppAccess;
}  // namespace test

// A match playing, a recorded one or one this machine plays, drawn as WA.exe
// draws it, under the pages: at the screen's own size, or, drawn by SDL, its
// world zoomed in smoothly (MatchZoom) under a HUD that stays at the
// screen's. The CPU draws it as WA.exe does, unzoomed.
class MatchScreen {
public:
    // `match` shown on a screen of `size` pixels and drawn on `device`, for
    // screens of `format` (sdl::swapchain_format), with the player's `look`,
    // the drop shadow and bloom too when it has them, by the backend the match
    // has. A match whose art doesn't build is no screen, and says why.
    [[nodiscard]] static std::expected<MatchScreen, std::string> create(game::Match&& match,
                                                                        const sdl::GpuDevice& device,
                                                                        SDL_GPUTextureFormat format,
                                                                        const sdl::PixelSize& size,
                                                                        const game::MatchLook& look);

    // The match's engine frames due by `now_ms`, the app's milliseconds, and
    // its zoom eased on to then; one this machine plays reads `devices`,
    // what the interface left the game.
    void advance(std::uint64_t now_ms, controls::Devices& devices);

    // The match drawn by `backend` from the next frame on, its pictures, the
    // world's and the HUD's, made again on `device` for it, and back at its
    // own size on the CPU: whether it is. When either can't be made it stays
    // drawn as it was, with a warning.
    [[nodiscard]] bool set_backend(const sdl::GpuDevice& device, game::DrawBackend backend);

    // The window is minimized, or shown again (game::Match::set_minimized).
    void set_minimized(bool minimized, controls::Devices& devices) { match_.set_minimized(minimized, devices); }

    // The match's fade in from black over at once (game::Match::skip_fade_in).
    void skip_fade_in() { match_.skip_fade_in(); }

    // The match keeps its colours as its round ends
    // (game::Match::keep_colour_at_end).
    void keep_colour_at_end() { match_.keep_colour_at_end(); }

    // The match zoomed and its view moved by the controls `bindings` give
    // ZOOM_IN, ZOOM_OUT and MOVE_VIEW from now on: the stick one of MOVE_VIEW's
    // directions is on, or none. A new screen has the default bindings'.
    void set_bindings(const controls::BindingSet& bindings);

    // The zoom held in or out while `devices` hold a control of ZOOM_IN or
    // ZOOM_OUT, whatever the modifiers, which the Controls page never sets: a
    // notch at the press, and on while held. It zooms nothing the CPU draws.
    void hold_zoom(const controls::Devices& devices);

    // The view's stick of `devices` scrolls the view, as WA.exe's pointer
    // does: by the app's time since the call before, `now_ms` its
    // milliseconds, at the same speed over the screen at every zoom. In a
    // match this machine plays it moves the game's pointer in `devices`
    // instead, as the mouse would.
    void scroll(controls::Devices& devices, std::uint64_t now_ms);

    // The match as it is now over the whole of `screen`, recorded into
    // `commands`. A screen of another size than the last, or a zoom at
    // another scale, resizes the picture's target on `device`; when that
    // can't be made the match stays at the size it had, stretched over the
    // screen, with a warning.
    [[nodiscard]] std::expected<void, std::string> draw(const sdl::GpuDevice& device,
                                                        const sdl::CommandBuffer& commands,
                                                        const sdl::SwapchainTexture& screen);

    // As the menu's screen takes them. Escape leaves a recording, as does a
    // gamepad's B; in a match this machine plays both are the game's, where
    // the pause menu's control leaves it. The mouse's wheel zooms it a notch
    // a turn, in when turned away from the user, which zooms nothing the CPU
    // draws. It has no other key of its own and no pages yet.
    [[nodiscard]] bool apply_input(const ui::Event& event, rmlui::UI& ui);
    [[nodiscard]] static ScreenRequest apply_action(std::string_view action, rmlui::UI& ui);

    [[nodiscard]] const game::Match& match() const { return match_; }

    // What this machine's recording of a simultaneous round has left, in ms
    // (game::Match::recording_left_ms).
    [[nodiscard]] std::optional<std::uint64_t> simultaneous_round_remaining_ms() const {
        return match_.recording_left_ms();
    }

    // Whether this machine records its player's turn of a simultaneous round.
    [[nodiscard]] bool recording_round() const { return match_.simultaneous() && match_.recording_stage(); }

    // Whether this machine is waiting on other peers' commits or reveals in a
    // simultaneous online round.
    [[nodiscard]] bool waiting_for_others() const { return round_loop_.waiting_for_others(); }

    // Newly reported peer faults for the most recently started simultaneous
    // play-out round, returned once per round.
    [[nodiscard]] std::vector<protocol::session::RoundFault> take_new_round_faults() {
        return round_loop_.take_new_round_faults(match_);
    }

    // What became of the player's turn when the others don't see all of it, once
    // for each such turn.
    [[nodiscard]] std::optional<LostTurn> take_lost_turn() { return round_loop_.take_lost_turn(match_); }

    // The peers whose match has parted from this machine's, once in a match.
    [[nodiscard]] std::vector<std::uint8_t> take_parted_peers() { return round_loop_.take_parted_peers(match_); }

    // An online round's end, its session gone (game::Match::finish_online).
    [[nodiscard]] std::optional<game::OnlineRoundEnd> finish_online(std::uint32_t random) {
        return match_.finish_online(random);
    }

    // An offline round's end, counted (game::Match::finish_offline).
    [[nodiscard]] std::optional<game::OfflineRoundEnd> finish_offline(std::uint32_t random) {
        return match_.finish_offline(random);
    }

    // A match Match setup started saved as WA saves its recording
    // (game::Match::save_recording).
    [[nodiscard]] std::expected<std::optional<game::SavedRecording>, std::string> save_recording() {
        return match_.save_recording();
    }

    // Whether the match was left: the app goes back to the menu. A match
    // this machine plays is left once it ends, its Escape menu's Quit too. A
    // recording is left once it has ended, as WA goes back to its front end
    // after a replay: after the fade when its round ends, or, when its
    // commands run out before that, once the engine stops it a minute on,
    // with no fade. One stopped at a step the sim doesn't do yet stays on
    // its last picture until Escape.
    [[nodiscard]] bool left() const;

    // What the match's Escape menu asked of the app since the last take
    // (game::Match::take_minimise, take_volume).
    [[nodiscard]] bool take_minimise() { return match_.take_minimise(); }

    [[nodiscard]] std::optional<std::int32_t> take_volume() { return match_.take_volume(); }

    [[nodiscard]] std::optional<std::string> fallback_reason() const { return picture_.fallback_reason(); }

    [[nodiscard]] std::optional<std::string> global_illumination_fallback_reason() const {
        return picture_.global_illumination_fallback_reason();
    }

private:
    // The tests' way to force the cascade fallback.
    friend struct test::AppAccess;

    MatchScreen(game::Match&& match, WorldPicture&& picture, WorldPicture&& hud, gpu::ZoomCanvas&& canvas,
                std::optional<renderer::gpu::DropShadow> shadow, std::optional<renderer::gpu::Lighting> lighting,
                std::optional<renderer::gpu::Particles> particles, std::optional<renderer::gpu::Bloom> bloom,
                bool global_illumination, const sdl::PixelSize& screen);

    // The sizes the match draws for: its picture's, and with it the HUD's
    // own when `zoomed`.
    [[nodiscard]] game::PictureSizes pictures(bool zoomed) const;

    // Whether the match zooms: SDL draws it zoomed, and the CPU as WA.exe
    // does, at its own size.
    [[nodiscard]] bool zooms() const;

    // The world's frame drawn zoomed: on the canvas `view.times` as large,
    // and its crop spread over `screen`.
    [[nodiscard]] std::expected<void, std::string> draw_zoomed(const sdl::CommandBuffer& commands,
                                                               const sdl::SwapchainTexture& screen,
                                                               const gpu::ZoomView& view,
                                                               const game::MatchFrame& frame);

    game::Match match_;
    SimultaneousRoundLoop round_loop_;
    WorldPicture picture_;
    // WA's HUD while the match is zoomed in: at the screen's own pixels, over
    // the world's picture.
    WorldPicture hud_;
    // The world zoomed, drawn larger before it is spread over the screen.
    gpu::ZoomCanvas canvas_;
    std::optional<renderer::gpu::DropShadow> shadow_;
    std::optional<renderer::gpu::Lighting> lighting_;
    std::optional<renderer::gpu::Particles> particles_;
    std::optional<renderer::gpu::Bloom> bloom_;
    bool global_illumination_ = false;
    MatchZoom zoom_;
    // The screen drawn on last.
    sdl::PixelSize screen_;
    // The sizes the match draws its frames for.
    game::PictureSizes sizes_;
    WheelNotches wheel_;
    // The controls that zoom in and out, as the bindings put them, and
    // whether one of each was held at the last look.
    std::array<std::vector<controls::Control>, 2> zoom_controls_;
    std::array<bool, 2> zoom_held_{};
    // The view's stick as the pointer that moves the camera, and when it
    // last did.
    std::optional<controls::StickPointer> stick_;
    std::optional<std::uint64_t> scrolled_ms_;
    // Whether the stick has scrolled this match, and a control held has
    // zoomed it, which the log says once each.
    bool scrolled_ = false;
    bool zoomed_by_controls_ = false;
    // Whether the canvas couldn't be made, which the log says once.
    bool canvas_refused_ = false;
    bool left_ = false;
};

}  // namespace wh::app
