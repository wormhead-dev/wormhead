// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's front door: a wh-sim match drawn the way WA.exe's
// frame draws it (the frame up to the drain): message RENDER through the match's
// object tree, each object drawing into one draw list in the order WA.exe
// delivers it. MatchView keeps what WA.exe's objects keep for their drawing
// alone (the HUD's slides, the board's lines, the clock's box, the panel's
// bars, the landscape's sky, waves and debris); everything else it reads from
// the match after each step.
#pragma once

#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/effects/debris_pool.hh>
#include <wh/renderer/match_view/effects/effects.hh>
#include <wh/renderer/match_view/effects/light_sources.hh>
#include <wh/renderer/match_view/effects/render_particles.hh>
#include <wh/renderer/match_view/effects/screen_shake.hh>
#include <wh/renderer/match_view/effects/sprite_pool.hh>
#include <wh/renderer/match_view/hud/board.hh>
#include <wh/renderer/match_view/hud/board_lines.hh>
#include <wh/renderer/match_view/hud/hud_binding.hh>
#include <wh/renderer/match_view/hud/hud_slides.hh>
#include <wh/renderer/match_view/hud/team_panel.hh>
#include <wh/renderer/match_view/hud/turn_timer.hh>
#include <wh/renderer/match_view/hud/weapon_panel.hh>
#include <wh/renderer/match_view/hud/wormhead_hud.hh>
#include <wh/renderer/match_view/objects/object_picture_store.hh>
#include <wh/renderer/match_view/objects/object_view.hh>
#include <wh/renderer/match_view/objects/objects.hh>
#include <wh/renderer/match_view/objects/objects_binding.hh>
#include <wh/renderer/match_view/teams/team_binding.hh>
#include <wh/renderer/match_view/teams/team_draw.hh>
#include <wh/renderer/match_view/teams/teams_seen.hh>
#include <wh/renderer/match_view/weapons/projectile_binding.hh>
#include <wh/renderer/match_view/weapons/projectile_draw.hh>
#include <wh/renderer/match_view/world/drawn_kinds_binding.hh>
#include <wh/renderer/match_view/world/land_view.hh>
#include <wh/renderer/match_view/world/landscape_binding.hh>
#include <wh/renderer/match_view/world/landscape_draw.hh>
#include <wh/renderer/match_view/world/landscape_view.hh>
#include <wh/renderer/match_view/world/wind_bar_draw.hh>
#include <wh/renderer/match_view/worms/worm_binding.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/resolve/camera.hh>
#include <wh/sim/events/cursor.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/look_ahead.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::renderer::match_view {

// The board's words for a line (message STATUS_LINE's text) from its keys: the
// language's, which the frontend formats (board_text.hh).
class BoardTexts {
public:
    virtual ~BoardTexts() = default;
    [[nodiscard]] virtual std::string text(const sim::LineText& keys) = 0;

protected:
    BoardTexts() = default;
    BoardTexts(const BoardTexts&) = default;
    BoardTexts(BoardTexts&&) = default;
    BoardTexts& operator=(const BoardTexts&) = default;
    BoardTexts& operator=(BoardTexts&&) = default;
};

// Where the frame draws: the frontend's text pictures, the clock's box, the
// teams' bars, flags and names' line height, the wind bar's picture with its
// arrow strips, each object's own pictures, the teams' strip and ready prompt,
// the teams' own gravestones (team k at k - 1), the weapons' small icons by
// kind, which pop up over a worm, the utilities' icons the strip shows (kinds
// 63 to 70's) and the cursor's target pictures by handle
struct MatchPictures {
    TurnTimerPictures& timer;
    BoardPictures& board;
    TeamPanelPictures& panel;
    ObjectPictureStore& per_object;
    PopupPictureStore& popups;
    TeamPictures& teams;
    renderer::IndexedSurface& wind_bar;
    renderer::ImageId wind_bar_image{};
    renderer::ImageView left_arrows{};
    renderer::ImageView right_arrows{};
    std::array<std::optional<renderer::ImageId>, 6> flags{};
    std::int32_t name_line_height = 0;
    std::array<std::array<GravePicture, 2>, 6> graves{};
    std::span<const std::optional<renderer::ImageView>> weapon_icons{};
    StripIcons strip_icons{};
    std::span<const TargetPicture> target_pictures{};
};

// What a match's view is set up with: its settings block (the scheme the match
// was built with; the teams this machine sees follow from it, teams_seen.hh),
// the frontend's panel option, the landscape's look, the sky gradient's left
// column (the theme's), the weapons' names by kind (the language's, as the
// weapon table holds them) and the ready prompt's label (string 1735), which
// outlive the view.
struct MatchViewSetup {
    const sim::SettingsBlock& settings;
    bool panel_wanted = false;
    LandscapeLook landscape{};
    std::span<const std::uint8_t> sky_gradient_column{};
    std::span<const std::string_view> weapon_names{};
    std::string_view ready_label{};
    // The frontend draws the word over an explosion above the match.
    bool topmost_words = false;
    // The frontend's larger text option, which the drowned worms' figures are
    // written in.
    bool large_text = false;
    // The frontend's effect switches: a disabled light source or particle
    // system is not advanced, so its work is skipped.
    bool lighting = true;
    bool particles = true;
};

// One frame's inputs from the frontend: the look, the labels' switches, how far
// the display has got past the last step, the camera, this machine's cursor,
// and its weapon panel (wh-controls', none while a recording plays without
// one); the panel's screen size is the look's view.
struct FrameInput {
    HudLook look{};
    LabelSwitches labels{};
    std::int32_t drawn_part = 0;
    renderer::Camera camera{};
    CursorInput cursor{};
    std::optional<WeaponPanelScene> weapon_panel{};
    // A front end's own HUD shows the turn clock, the board, the team panel
    // and the wind bar instead of WA.exe's: theirs are worked out as ever
    // (their pictures, bars and box go on as WA.exe's do) but left out of
    // the list. MatchView::hud_scenes has what they show.
    bool wa_hud_hidden = false;
    // What WORMHEAD's own HUD line says, in up to 32 characters (its picture
    // holds no more, and cuts the rest); empty for none. Only a match that
    // plays by WORMHEAD's rules shows it.
    std::string wormhead_phase{};
};

// What the last frame's turn clock, board, team panel and wind bar were
// drawn from (or worked out from, with FrameInput::wa_hud_hidden), for a
// front end's own HUD.
struct HudScenes {
    TurnTimerScene turn_timer{};
    BoardScene board{};
    TeamPanelScene team_panel{};
    WormheadHudScene wormhead{};
    // The landscape's wind and how far its bar has slid in, both 16.16; nothing
    // before a landscape entity drew.
    std::optional<math::Fixed> wind{};
    math::Fixed wind_slide{};
};

// Message DISPLAY_FRAME's inputs from the frontend: its speed (16.16, the engine's
// clock's), the panel key and the weapon panel's slide target (wh-controls').
struct SlideInput {
    std::int32_t speed = 0;
    bool panel_key = false;
    std::int32_t panel_slide_target = 0;
};

// What the frame's drawing refused where WA.exe goes on: each part's first
// refusal, the rest of the frame drawn.
struct FrameRefusals {
    std::optional<TextImageError> turn_timer{};
    std::optional<TextImageError> board{};
    std::optional<TextImageError> replay_clock{};
    std::optional<TeamPanelError> team_panel{};
    std::optional<BoardLineError> board_line{};
    std::optional<LandscapeViewError> landscape_view{};
    std::optional<LandscapeDrawError> landscape{};
    std::optional<WindBarDrawError> wind_bar{};
    std::optional<ObjectDrawError> objects{};
    std::optional<ProjectileDrawError> projectiles{};
    std::optional<WormDrawError> worms{};
    std::optional<renderer::BlitFault> worm_icons{};
    std::optional<renderer::BlitFault> team_strip{};
    std::optional<TextImageError> ready_prompt{};
    std::optional<TextImageError> popups{};
    std::optional<TextImageError> wormhead_hud{};
};

class MatchView {
public:
    explicit MatchView(const MatchViewSetup& setup);

    // What the match told during a step, in order (MatchObserver::on_event).
    void on_event(const sim::MatchEvent& event, BoardTexts& texts);

    // A chip of the landscape the match told of (sim::ChipThrown) into the
    // debris pool at registry keys (0, 19) (message SPAWN_DEBRIS) as `land` is when it
    // flies: its colour the art's at the pixel its try found, its place probed
    // in the collision mask.
    void throw_chip(const sim::ChipThrown& chip, const LandView& land);

    [[nodiscard]] const DebrisPool& chips() const { return chips_; }

    // After each step: the step's explosions push the debris; the panel's slide
    // is kept out when a walking shot flew below the water during it
    // (PanelKeptOut); the Crate Spy's showing is worked out again (CratesShown,
    // CratesShownUpdated); each crate's sway starts again when it enters a new
    // state; the worms take what the step wrote; and the teams' cursors go up,
    // down and turn as the step's cursor events and message SET_CURSOR_WAY say.
    void after_step(const sim::MatchState& match);

    // Message PRESENTATION, as WA.exe's engine timing sends it between steps: the
    // landscape's wind bar, waves, bubbles and debris move on, and so do the
    // crates' sways, the worms' eased values and the teams' marks and cursor
    // arrows.
    void presentation(const sim::MatchState& match);

    // Message DISPLAY_FRAME, as WA.exe's engine timing sends it each frame before the
    // frame's steps: the manager slides the panel and the replay clock, then
    // each team its utilities' strip, by the match as the last step left it.
    void slide(const sim::MatchState& match, const SlideInput& input);

    // Message POINTER_MOVED's cursor move between steps: team `team`'s arrow turns as the
    // cursor's x (16.16) lies, as message AIM_POSITION turns it; nothing for a team the
    // match has not.
    void cursor_moved(const sim::MatchState& match, std::int32_t team, std::int32_t x);

    // The camera the frame's steps read (as messages PRESENTATION and CAMERA_POINTER left it): the
    // step's explosions push the debris through it
    void step_camera(const renderer::Camera& camera) { step_camera_ = camera; }

    // The landscape's look, and its detail level as Insert steps it: the
    // setup's until then, read by the steps and frames that follow.
    [[nodiscard]] const LandscapeLook& landscape_look() const { return landscape_look_; }

    void set_detail(std::int32_t detail) { landscape_look_.detail = detail; }

    // One frame of `match` into `list`.
    [[nodiscard]] FrameRefusals frame(const sim::MatchState& match, const FrameInput& input, MatchPictures& pictures,
                                      renderer::DrawList& list);

    [[nodiscard]] const HudSlides& slides() const { return slides_; }

    [[nodiscard]] const BoardLines& board_lines() const { return board_lines_; }

    [[nodiscard]] const HudScenes& hud_scenes() const { return hud_scenes_; }

    [[nodiscard]] const std::optional<LandscapeView>& landscape() const { return landscape_; }

    // The instant replay's reload destroys the game manager and builds it again
    // from the snapshot: the landscape entity starts over at the next step (the
    // debris spread evenly, the waves from phase 0), and the manager's children
    // outside the stream (the effects, the sprite pool, the chips) are gone.
    // The effects' generator is the match's and stays. The other objects are
    // built again too, with none of what they kept for their drawing: the
    // teams' cursors are down and their strips out of sight, and the worms,
    // crates, shots and fires, whose numbers may be new, start their looks again
    // (renumbered).
    void reloaded();
    // The match's objects were numbered anew (by a reload, or as a frontend
    // takes another program's match over): the looks kept by object are
    // forgotten, and each object starts its look again at the next step.
    // wh-sim never reuses a number between reloads, so a match that only steps
    // never needs this.
    void renumbered();
    // Forgets caches of surfaces kept outside the view (for a clone drawn into
    // fresh MatchTextPictures), so the next frame redraws them.
    void reset_picture_caches();
    // The camera the frame's queue is drawn through: `input`'s, shaken across
    // (ScreenShake).
    [[nodiscard]] renderer::Camera drain_camera(const FrameInput& input) const;

    [[nodiscard]] const ScreenShake& shake() const { return shake_; }

    // The frame's lean as the last frame left it: what the teams' cursors (200
    // each left of the view's centre, -200 right of it), the drawn worms (100
    // with the turn, else 1) and the walking shots off their feet lean the
    // frame; the phone rings on the side it leans to.
    [[nodiscard]] std::int32_t lean() const { return lean_; }

    // The visual-effect listener's children (registry key (0, 24)): the
    // bubbles, embers and puffs, on the effects' generator.
    [[nodiscard]] const Effects& effects() const { return effects_; }

    // The lights WORMHEAD's lighting shows now, in the world (render-only:
    // the match's explosions and fires), at `between_steps` (0..1) of the way
    // to the next step.
    [[nodiscard]] std::vector<SceneLight> lights(const sim::MatchState& match, math::Fixed between_steps = {}) const {
        return lighting_ ? lights_.lights(match, between_steps) : std::vector<SceneLight>{};
    }

    // The particles WORMHEAD's effects show now, in the world, `between_steps`
    // (0..1) of the way to where the next step moves them.
    [[nodiscard]] std::vector<SceneParticle> particles(math::Fixed between_steps) const {
        return particles_on_ ? particles_.particles(between_steps) : std::vector<SceneParticle>{};
    }

    // The frontend's effect switches: a disabled source or particles is
    // cleared and not advanced until it is turned back on.
    void set_effects(bool lighting, bool particles);

    // The sprite pool (registry key (0, 26)): flashes and words.
    [[nodiscard]] const SpritePool& sprites() const { return sprites_; }

    // The step sounds message PRESENTATION queued since the last take, in their order, as
    // wh-sim tells its own: an ember's sizzle in the water, heard from its
    // point. They join the end-of-step queue before the next step's own. An
    // idle worm's line is wh-sim's, queued as the step delivers message PRESENTATION, and
    // never here.
    [[nodiscard]] std::vector<sim::SoundQueued> take_sounds() { return std::exchange(sounds_, {}); }

private:
    // The landscape's drawing starts with its entity.
    void start_landscape(const sim::MatchState& match);
    // The landscape entity's message PRESENTATION.
    void tick_landscape(const sim::MatchState& match);
    // One object's message RENDER and then its children's, in their order.
    void draw_object(const sim::MatchState& match, sim::ObjectId id, sim::LookAhead& ahead, const FrameInput& input,
                     MatchPictures& pictures, renderer::DrawList& list, FrameRefusals& refusals);
    void draw_shot(const sim::MatchState& match, sim::ObjectId id, const sim::Projectile& shot, sim::LookAhead& ahead,
                   const FrameInput& input, MatchPictures& pictures, renderer::DrawList& list, FrameRefusals& refusals);
    // Its twelve drawings in order.
    void draw_worm(const sim::MatchState& match, sim::ObjectId id, const sim::Worm& worm, sim::LookAhead& ahead,
                   const FrameInput& input, MatchPictures& pictures, renderer::DrawList& list, FrameRefusals& refusals);
    [[nodiscard]] WormLook& worm_look(sim::ObjectId id, const sim::Worm& worm);
    [[nodiscard]] ProjectileLook& projectile_look(sim::ObjectId id, const sim::Projectile& shot);
    // The team object's message RENDER: its strip, mark and cursor, and ready
    // prompt.
    void draw_team(const sim::MatchState& match, const sim::Team& team, const FrameInput& input,
                   MatchPictures& pictures, renderer::DrawList& list, FrameRefusals& refusals);
    // Team `team`'s look (1-based), or nothing outside the teams.
    [[nodiscard]] TeamLook* team_look(std::int32_t team);
    void draw_landscape_entity(const sim::MatchState& match, const sim::LandscapeEntity& entity,
                               const FrameInput& input, MatchPictures& pictures, renderer::DrawList& list,
                               FrameRefusals& refusals);

    // A crate's last state and its sway.
    struct CrateSway {
        sim::CrateState state = sim::CrateState::DROPPING;
        std::int32_t sway = 0;
    };

    // Whether the Crate Spy shows the crates for `team`: a team this machine
    // sees, with a player, that has used it.
    [[nodiscard]] bool crates_spied(const sim::MatchState& match, std::int32_t team) const;

    const sim::SettingsBlock& settings_;
    std::array<bool, BOARD_TEAM_SLOTS> team_seen_;
    std::span<const std::string_view> weapon_names_;
    LandscapeLook landscape_look_;
    std::span<const std::uint8_t> sky_gradient_column_;
    HudSlides slides_;
    BoardLines board_lines_{};
    // A step took the board's next line (BoardScene::line_started).
    bool board_line_started_ = false;
    TurnTimerState timer_{};
    std::array<TeamBarState, 6> bars_{};
    HudScenes hud_scenes_{};
    std::optional<LandscapeView> landscape_;
    bool landscape_failed_ = false;
    bool wind_bar_framed_ = false;
    renderer::Camera step_camera_{};
    std::vector<sim::ExplosionEffects> blasts_;
    // Not in the match's stream: WA.exe's listener (0, 24) keeps them and draws
    // the effects' generator for them, which no simulation path reads (only a
    // computer team's respawn pick).
    Effects effects_;
    bool lighting_ = true;
    bool particles_on_ = true;
    LightSources lights_;
    RenderParticles particles_;
    std::vector<sim::SoundQueued> sounds_;
    SpritePool sprites_;
    // The landscape's chips (registry keys (0, 19)), the manager's child after
    // the sprite pool; not in the match's stream either.
    DebrisPool chips_;
    bool topmost_words_;
    bool large_text_;
    // The popups' pictures handed out by number, forgotten as the popups go.
    std::uint32_t next_popup_picture_ = 0;
    std::set<std::uint32_t> popup_pictures_;
    // Each projectile's last sprite phase, dropped with it.
    std::map<sim::ObjectId, ProjectileLook> projectile_looks_;
    // The step's shots' turns, applied after it to the shots still there.
    std::vector<sim::ShotSpun> shots_spun_;
    // The objects whose own pictures were asked for, forgotten as they go.
    std::set<sim::ObjectId> pictured_;
    // PanelKeptOut for the step under way.
    bool panel_kept_out_ = false;
    // The step's Crate Spy events in order: a team that recomputes the
    // showing, or shown_by_spy for message UTILITY_EFFECT 'D'.
    static constexpr std::int32_t SHOWN_BY_SPY = -1;
    std::vector<std::int32_t> crate_reports_;
    bool crates_shown_ = false;
    std::map<sim::ObjectId, CrateSway> crate_sways_;
    std::map<sim::ObjectId, FireLook> fire_looks_;
    std::map<sim::ObjectId, WormLook> worm_looks_;
    // The tags' flag as the last frame had it (1 when the manager is built),
    // for message PRESENTATION's tags check.
    std::int32_t tags_left_off_ = 1;
    // The teams' looks by team (1-based), the match's one strip, the step's
    // cursor events in order, and the frame's lean.
    using CursorReport = std::variant<sim::CursorTaken, sim::CursorReleased, sim::CursorPlaced, sim::CursorTurned>;
    std::array<TeamLook, BOARD_TEAM_SLOTS> team_looks_{};
    StripState strip_state_{};
    std::vector<CursorReport> cursor_reports_;
    std::int32_t lean_ = 0;
    ScreenShake shake_;
    std::string_view ready_label_;
    std::optional<BoardLineError> board_line_refusal_;
    std::optional<LandscapeViewError> landscape_refusal_;
};

}  // namespace wh::renderer::match_view
