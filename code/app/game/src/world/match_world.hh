// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <match/frame_slew.hh>
#include <resources/match_resources.hh>
#include <world/match_land.hh>
#include <world/world_raster.hh>

#include <wh/audio/director/listener.hh>
#include <wh/controls/engine/chat_line.hh>
#include <wh/controls/engine/local_action.hh>
#include <wh/controls/focus/focus_stack.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/game/world/picture_sizes.hh>
#include <wh/match_engine/network.hh>
#include <wh/renderer/driver/display_driver.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/match_view/camera/camera_view.hh>
#include <wh/renderer/match_view/effects/screen_fade.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/renderer/match_view/hud/phone.hh>
#include <wh/renderer/match_view/match_view.hh>
#include <wh/renderer/match_view/teams/team_binding.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/resolve/camera.hh>
#include <wh/sim/command.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>

#include <cstdint>
#include <deque>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace wh::game {

// What a frame of a match is drawn at: the display's times (FrameClock) and
// the engine's own counts and fades (match_engine::Engine).
struct FrameTimes {
    // How far the display has got toward the engine's next frame, 16.16.
    std::int32_t toward_next = 0;
    // The display's ticks so far, and the same by the app's time, 16.16.
    std::int32_t ticks = 0;
    std::int32_t time = 0;
    // The engine's: what its frame count is off the ticks by, the frame its
    // instant replay was armed at, and how far the round's end and the
    // replay have faded the screen, 16.16.
    std::int32_t frame_count_offset = 0;
    std::int32_t replay_armed_frame = 0;
    std::int32_t round_end_fade = 0;
    std::int32_t replay_fade = 0;
    // The machine waits for the other machines' steps.
    bool waiting_for_others = false;
};

// A frame of a match's world as its backend drew its pictures: the world's,
// the HUD's own, none while the HUD is on the world's, and the lights and
// particles the GPU effects draw over the world picture.
struct WorldFrame {
    WorldPixels world;
    std::optional<WorldPixels> hud;
    renderer::gpu::EffectInputs effects;
};

// A match's world on a screen, drawn as WA.exe draws it: the match view
// turns the match into a frame's draw list, and WA's display driver draws
// the list, as ops for the GPU or as pixels on the CPU, with WA's own HUD and
// its camera, which follows the turn. The HUD may have a picture of its own,
// of another size than the world's: it is placed on that as WA places it on
// a screen of the size, and the world's picture goes without it.
class MatchWorld final : public sim::MatchObserver {
public:
    // The world of `match` as set up with `settings`, on a screen `width` by
    // `height` pixels, drawn by `backend` with the player's `look`. The
    // resources and the settings outlive it.
    MatchWorld(MatchResources& resources, const sim::SettingsBlock& settings, const sim::MatchState& match,
               std::int32_t width, std::int32_t height, const MatchLook& look, DrawBackend backend);

    // Its parts point at each other.
    MatchWorld(const MatchWorld&) = delete;
    MatchWorld& operator=(const MatchWorld&) = delete;
    MatchWorld(MatchWorld&&) = delete;
    MatchWorld& operator=(MatchWorld&&) = delete;
    ~MatchWorld() override = default;

    // What the match does reaches the view, the land and the camera.
    void on_event(const sim::MatchEvent& event) noexcept override;
    void after_step(const sim::MatchState& match);
    // The instant replay's reload starts the view's render-only parts over.
    void reloaded();

    // Under the realtime rule (EngineOptions::step_final): a step that is the
    // match's for good carves the land a rollback goes back to.
    void step_final(const sim::MatchState& after, std::span<const sim::MatchEvent> events);
    // A hidden move's merged replay starts in place of this machine's private
    // preview (EngineOptions::hidden_replay_started): the view's own children
    // start over.
    void hidden_replay_started();
    // The match went back and took its steps ahead again
    // (EngineOptions::after_rollback): the land as the last final step left
    // it, carved by the steps now ahead, all of it to restore. The view's own
    // children keep what they drew; a hidden replay resets them separately
    // through hidden_replay_started.
    void rolled_back(const std::deque<match_engine::AheadStep>& ahead);
    // A tick of the display, 50 a second.
    void display_tick(const sim::MatchState& match);

    // The sounds the view's ticks queued for the next step (an ember's
    // sizzle), each taken once.
    [[nodiscard]] std::vector<sim::SoundQueued> take_sounds() { return view_.take_sounds(); }

    // Once before a frame's steps: the HUD's slides and the camera ease by
    // the frame's `slew`. The engine here never steps one frame at a time,
    // so the camera eases only while it holds where the pointer put it.
    void ease(const sim::MatchState& match, const FrameSlew& slew);

    // This machine's pointer moves the camera by whole pixels, and holds it
    // there a while (wh-controls' CameraPan).
    void pan_camera(std::int32_t dx, std::int32_t dy) { camera_view_.pan(dx, dy); }

    // How long the camera still holds where the pointer put it, which
    // wh-controls' pan reads.
    [[nodiscard]] std::int32_t camera_rest() const { return camera_view_.held(); }

    // The camera follows the pointer and not the match while this machine
    // looks around freely (wh-controls' camera_tracking).
    void set_free_look(bool free_look) { free_look_ = free_look; }

    // The player's look, with the screen's modes as the keys left them.
    [[nodiscard]] MatchLook look() const;

    // The match's fade in from black over at once (Match::skip_fade_in).
    void skip_fade_in();

    // A recording played again keeps the tags Delete left off in the world
    // `before`, as WA.exe's restart leaves them.
    void keep_tags_of(const MatchWorld& before) { tags_left_off_ = before.tags_left_off_; }

    // The camera's target and the display ticks' camera, which a recording
    // played again keeps when this machine looked around freely.
    struct KeptCamera {
        renderer::match_view::CameraPoint target;
        renderer::match_view::CameraPoint ticked;
    };

    [[nodiscard]] bool free_look() const { return free_look_; }

    [[nodiscard]] KeptCamera kept_camera() const { return {camera_view_.target(), camera_view_.ticked()}; }

    void place_camera(const KeptCamera& kept) { camera_view_.place(kept.target, kept.ticked); }

    // This machine's weapon panel after a frame's keys and steps: its
    // picture redrawn as WA redraws it, and drawn by the frames from now on.
    void follow_panel(const sim::MatchState& match, controls::WeaponPanel& panel, const controls::FocusStack& pointer);

    // The cursor moved between the steps turns team `team`'s arrow
    // (wh-controls' CursorArrowFaces).
    void cursor_moved(const sim::MatchState& match, std::int32_t team, std::int32_t x) {
        view_.cursor_moved(match, team, x);
    }

    // A screen key of this machine's (wh-controls' CycleScreenMode), as WA.exe
    // changes the screen's modes: Insert steps the detail level, Delete how
    // many of the worms' tags are left off, Alt+Delete turns the see-through
    // tags on or off and Shift+Alt+Delete the precise clocks. The frames from
    // now on show it.
    void cycle_screen_mode(const sim::MatchState& match, controls::ScreenMode mode);

    // Shift+Delete (wh-controls' ToggleEnergyBars): the next frame's slide
    // sends the teams' energy bars out of sight, or back in (message DISPLAY_FRAME).
    void toggle_energy_bars() { panel_key_ = true; }

    // The Escape menu's pictures the frames from now on show over the HUD,
    // wherever they have slid to.
    void show_escape_menu(renderer::match_view::MenuOpen open) { escape_menu_ = open; }

    // The chat panel of a match this machine plays, from `chat` as the match
    // set it up: from the next frame on its band takes its rows off the top
    // of the view as it slides down.
    void show_chat(const controls::ChatLine& chat);
    // The chat line after a frame's keys, and whether this machine's player is
    // away: the panel follows it, and while the line is open or its history
    // shown the phone stays out.
    void follow_chat(const controls::ChatLine& chat, bool away);
    // The lines the engine dispatched (command 15) ring the phone and go
    // into the panel's history, as `chat` listens and reads.
    void hear_chat(std::span<const sim::Command> lines, const controls::ChatLine& chat);

    // The chat line shut, or its history (wh-controls' CloseChat and
    // CloseChatHistory): the phone stops ringing.
    void hush_phone() { phone_.hush(); }

    // The chat panel's part of a frame's timing, at the app's `now_ms`, after
    // `ticks` of the display: the cursor's blink, the history's ease and the
    // band's slide.
    void chat_timing(std::uint64_t now_ms, std::int32_t ticks, const FrameSlew& slew);

    // A frame of `match` for targets of the pictures' sizes. Every frame of
    // ops must reach the GPU, which keeps the pictures the next one reads.
    [[nodiscard]] WorldFrame frame(const sim::MatchState& match, const FrameTimes& times);

    // The pictures are of `sizes` from the next frame on: on the SDL
    // backend for targets that keep the pictures they hold
    // (gpu::GPURenderer::resize), and on the CPU on new surfaces. The text
    // pictures keep the width they were made for.
    void resize(const PictureSizes& sizes);

    // The next frame is for a GPU that holds none of the pictures: one a
    // frame failed to draw on, so it sends each again.
    void forget();

    // Drawn by `backend` from the next frame on; another backend's frames
    // are for a GPU that holds none of the pictures.
    void set_backend(DrawBackend backend);

    // The colours the last frame is shown in, faded as the match fades.
    [[nodiscard]] const renderer::Palette& palette() const { return palette_; }

    // The layers the last frame's ops draw, in order; none on the CPU.
    [[nodiscard]] const std::vector<renderer::gpu::LayerMark>& layers() const { return layers_; }

    // Where the match is heard from: the last frame's camera and the view's
    // width.
    [[nodiscard]] audio::Listener listener(const sim::MatchState& match) const;

private:
    struct ViewSize {
        std::int32_t width = 0;
        std::int32_t height = 0;
    };

    // The view is the map's size at most, under the chat band: a small map
    // has margins.
    [[nodiscard]] ViewSize view_size(const sim::MatchState& match) const;
    // The world's `view` as a HUD's own picture shows it.
    [[nodiscard]] ViewSize hud_view(const ViewSize& view) const;
    // `driver`'s centre and clip on `view`, in the middle of a `picture`, or
    // just under a chat band `band` rows deep that reaches below the margin.
    static void place_view(renderer::DisplayDriver& driver, const PictureSize& picture, const ViewSize& view,
                           std::int32_t band);
    // The driver the HUD is drawn with: its own picture's, or the world's
    // from a HUD layer on, which `layer`, the last the frame's ops drew,
    // becomes.
    [[nodiscard]] renderer::DisplayDriver& hud_driver(renderer::gpu::Layer& layer);
    // The frame's own two sprites after the queue: the network-break sign,
    // never out here, and the phone, in a HUD's `view`.
    void draw_phone(const ViewSize& view, std::int32_t time_shown, renderer::gpu::Layer& layer);
    // The chat band over the top of the HUD, `band` rows of it, the HUD's view
    // aimed at again after it.
    void draw_chat(const ViewSize& view, std::int32_t band, std::int32_t frames_shown, renderer::gpu::Layer& layer);
    // `picture` filled with `colour`, margins and all.
    void fill(renderer::DisplayDriver& driver, const PictureSize& picture, std::int32_t colour);
    void follow_cursor(const sim::MatchEvent& event);
    // The Escape menu's pictures over the frame, its HUD `view_width` wide;
    // `layer` is the last the frame's ops drew.
    void draw_escape_menu(std::int32_t view_width, renderer::gpu::Layer& layer);
    void warn_of(const renderer::match_view::FrameRefusals& refusals);

    // Each fault is warned of once a match: the screen's fill, a draw the
    // display refuses, a list that doesn't drain, the weapon panel's picture,
    // and each part the view refuses, a bit a part.
    struct Warned {
        bool fill = false;
        bool display = false;
        bool drain = false;
        bool panel = false;
        bool chat = false;
        std::uint32_t parts = 0;
    };

    MatchResources& resources_;
    const sim::SettingsBlock& settings_;
    MatchLook look_;
    // How many of the worms' tags Delete has left off (1 as a match starts),
    // and Shift+Delete pressed since the last slide.
    std::int32_t tags_left_off_ = 1;
    bool panel_key_ = false;
    PictureSize world_;
    // The HUD's own picture, and whether the HUD is drawn on it.
    PictureSize hud_;
    bool hud_apart_ = false;
    WorldRaster raster_;
    renderer::DisplayDriver driver_;
    WorldRaster hud_raster_;
    renderer::DisplayDriver hud_driver_;
    MatchLand land_;
    // Under the realtime rule: the land as the steps final left it
    // (step_final), which a rollback puts back before the steps ahead carve
    // it again.
    std::optional<renderer::match_view::LandView> land_final_;
    renderer::match_view::MatchView view_;
    renderer::match_view::ScreenFade fade_;
    renderer::match_view::CameraView camera_view_;
    renderer::Camera camera_;
    // No cursor is this machine's while a recording plays; the match moves it.
    renderer::match_view::CursorInput cursor_;
    bool free_look_ = false;
    renderer::match_view::MenuOpen escape_menu_ = renderer::match_view::MenuOpen::NONE;
    renderer::match_view::Phone phone_;
    // The chat line open or its history shown, which keep the phone out.
    bool chat_shown_ = false;
    // The chat band's rows off the top of the world's picture this frame.
    std::int32_t band_rows_ = 0;
    std::int32_t last_view_height_ = 0;
    std::uint32_t frame_toggle_ = 0;
    renderer::Palette palette_{};
    std::vector<renderer::gpu::LayerMark> layers_;
    Warned warned_;
};

}  // namespace wh::game
