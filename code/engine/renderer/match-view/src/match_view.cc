// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/match_view.hh>

#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/effects/thrown_effects.hh>
#include <wh/renderer/match_view/world/debris_draw.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <optional>
#include <set>
#include <utility>
#include <variant>

namespace wh::renderer::match_view {

namespace {

// The landscape's explosion handler pushes the debris from detail 3; its
// drawing draws them from detail 4.
constexpr std::int32_t DEBRIS_PUSH_DETAIL = 3;
constexpr std::int32_t DEBRIS_DRAW_DETAIL = 4;

// The collision mask's pixel, as the landscape answers it: 1 where it is set, 0
// elsewhere and outside it.
class CollisionLand final : public LandProbe {
public:
    explicit CollisionLand(const BitMask& mask) : mask_(mask) {}

    [[nodiscard]] std::int32_t solid_at(std::int32_t x, std::int32_t y) const override {
        const bool inside = x >= 0 && x < mask_.width && y >= 0 && y < mask_.height;
        return inside && mask_.at(x, y) ? 1 : 0;
    }

private:
    BitMask mask_;
};

// The visual effects' event listener's kind (its second registry key).
constexpr std::uint8_t EFFECTS_LISTENER = 0x18;

using ObjectNode = sim::ObjectTree<sim::Kind>::Node;

// The object `id` names while it is in the match: found, and not removed.
const ObjectNode* live(const sim::MatchState& match, sim::ObjectId id) {
    const ObjectNode* node = match.objects.find(id);
    return node != nullptr && !node->removed ? node : nullptr;
}

// The teams in the match, in its order.
std::vector<const sim::Team*> teams_in(const sim::MatchState& match) {
    std::vector<const sim::Team*> teams;

    for (const auto& node : match.objects) {
        const auto* team = std::get_if<sim::Team>(&node.kind);
        if (!node.removed && team != nullptr) {
            teams.push_back(team);
        }
    }

    return teams;
}

}  // namespace

MatchView::MatchView(const MatchViewSetup& setup)
    : settings_(setup.settings)
    , team_seen_(teams_seen(setup.settings).seen)
    , weapon_names_(setup.weapon_names)
    , landscape_look_(setup.landscape)
    , sky_gradient_column_(setup.sky_gradient_column)
    , slides_(start_hud_slides(setup.panel_wanted))
    , effects_(setup.settings.match_seed)
    , lighting_(setup.lighting)
    , particles_on_(setup.particles)
    , particles_(setup.settings.match_seed)
    , topmost_words_(setup.topmost_words)
    , large_text_(setup.large_text)
    , ready_label_(setup.ready_label) {}

void MatchView::on_event(const sim::MatchEvent& event, BoardTexts& texts) {
    shake_.on_event(event);
    if (particles_on_) {
        particles_.on_event(event);
    }

    if (const auto* joined = std::get_if<sim::LineQueued>(&event)) {
        if (const auto stored = join_board_line(board_lines_, *joined, texts.text(joined->text));
            !stored && !board_line_refusal_) {
            board_line_refusal_ = stored.error();
        }
    } else if (const auto* embers = std::get_if<sim::EmbersThrown>(&event)) {
        // The 24 embers' limit is the effects' to keep.
        for (const EmberStart& start : ember_starts(*embers)) {
            static_cast<void>(effects_.add_ember(start));
        }
    } else if (const auto* trail = std::get_if<sim::TrailLeft>(&event)) {
        if (trail->bubble) {
            static_cast<void>(effects_.add_bubble(bubble_start(*trail), trail->water_line));
        } else {
            static_cast<void>(sprites_.add(trail_sprite(*trail)));
        }
    } else if (const auto* bubble = std::get_if<sim::BubbleReleased>(&event)) {
        static_cast<void>(effects_.add_bubble(bubble_start(*bubble), bubble->water_line));
    } else if (const auto* smoked = std::get_if<sim::FireSmoked>(&event)) {
        // The 48 puffs' limit is the effects' to keep.
        for (const PuffStart& start : fire_puff_starts(*smoked)) {
            static_cast<void>(effects_.add_puff(start));
        }
    } else if (const auto* dud = std::get_if<sim::DudSmoked>(&event)) {
        for (const PuffStart& start : dud_puff_starts(*dud)) {
            static_cast<void>(effects_.add_puff(start));
        }
    } else if (const auto* figure = std::get_if<sim::DamageFigureRises>(&event)) {
        if (const auto popup = score_popup(*figure, large_text_, next_popup_picture_++)) {
            effects_.add_popup(*popup);
        }
    } else if (const auto* spark = std::get_if<sim::SparkThrown>(&event)) {
        static_cast<void>(sprites_.add(spark_sprite(*spark)));
    } else if (const auto* spun = std::get_if<sim::ShotSpun>(&event)) {
        shots_spun_.push_back(*spun);
    } else if (const auto* spent = std::get_if<sim::CaseEjected>(&event)) {
        static_cast<void>(sprites_.add(case_sprite(*spent)));
    } else if (const auto* sparkle = std::get_if<sim::TargetSparkled>(&event)) {
        static_cast<void>(sprites_.add(sparkle_sprite(*sparkle)));
    } else if (const auto* impact = std::get_if<sim::ImpactPuffed>(&event)) {
        static_cast<void>(sprites_.add(impact_sprite(*impact)));
    } else if (const auto* rain = std::get_if<sim::RainPuffed>(&event)) {
        static_cast<void>(sprites_.add(rain_sprite(*rain)));
    } else if (const auto* sparkled = std::get_if<sim::PlacementSparkled>(&event)) {
        static_cast<void>(sprites_.add(placement_sprite(*sparkled)));
    } else if (const auto* flame = std::get_if<sim::FlameSparked>(&event)) {
        static_cast<void>(sprites_.add(flame_sprite(*flame)));
    } else if (const auto* struck = std::get_if<sim::StrikePuffed>(&event)) {
        static_cast<void>(sprites_.add(strike_sprite(*struck)));
    } else if (const auto* dust = std::get_if<sim::DustPuffed>(&event)) {
        static_cast<void>(sprites_.add(dust_sprite(*dust)));
    } else if (const auto* shed = std::get_if<sim::ParticlesShed>(&event)) {
        for (const PoolSprite& sprite : shed_sprites(*shed)) {
            static_cast<void>(sprites_.add(sprite));
        }
    } else if (const auto* smoke = std::get_if<sim::SmokeThrown>(&event)) {
        const SmokeStarts starts = smoke_starts(*smoke, topmost_words_);
        for (const PuffStart& puff : starts.puffs) {
            effects_.add_ring_puff(puff);
        }

        for (const PoolSprite& sprite : starts.sprites) {
            static_cast<void>(sprites_.add(sprite));
        }
    } else if (const auto* effects = std::get_if<sim::ExplosionEffects>(&event)) {
        if (lighting_) {
            lights_.exploded(*effects);
        }

        if (landscape_look_.detail >= DEBRIS_PUSH_DETAIL) {
            blasts_.push_back(*effects);
        }
    } else if (std::holds_alternative<sim::PanelKeptOut>(event)) {
        panel_kept_out_ = true;
    } else if (std::holds_alternative<sim::CratesShown>(event)) {
        crate_reports_.push_back(SHOWN_BY_SPY);
    } else if (const auto* updated = std::get_if<sim::CratesShownUpdated>(&event)) {
        crate_reports_.push_back(updated->team);
    } else if (const auto* taken = std::get_if<sim::CursorTaken>(&event)) {
        cursor_reports_.emplace_back(*taken);
    } else if (const auto* released = std::get_if<sim::CursorReleased>(&event)) {
        cursor_reports_.emplace_back(*released);
    } else if (const auto* placed = std::get_if<sim::CursorPlaced>(&event)) {
        cursor_reports_.emplace_back(*placed);
    } else if (const auto* turned = std::get_if<sim::CursorTurned>(&event)) {
        cursor_reports_.emplace_back(*turned);
    }
}

void MatchView::throw_chip(const sim::ChipThrown& chip, const LandView& land) {
    const ChipStart start = chip_start(chip);
    const std::int32_t colour = land.art().at(chip.pixel_x, chip.pixel_y).value_or(0);
    static_cast<void>(
        chips_.add(start.x, start.y, start.speed_x, start.speed_y, colour, CollisionLand(land.collision())));
}

renderer::Camera MatchView::drain_camera(const FrameInput& input) const {
    renderer::Camera shaken = input.camera;
    shaken.x = math::Fixed::from_raw(
        math::wrapping_add(shaken.x.raw(), shake_.offset(input.drawn_part, input.look.frames_shown).raw()));
    return shaken;
}

TeamLook* MatchView::team_look(std::int32_t team) {
    const auto index = static_cast<std::size_t>(static_cast<std::uint32_t>(team));
    return index >= 1 && index < team_looks_.size() ? &team_looks_.at(index) : nullptr;
}

bool MatchView::crates_spied(const sim::MatchState& match, std::int32_t team) const {
    constexpr std::uint32_t CRATE_SPY_FLAG = 0x20;
    // The teams this machine sees cover the roster, one past it from 1.
    static_assert(std::tuple_size_v<decltype(sim::SettingsBlock::roster)> + 1 == BOARD_TEAM_SLOTS);

    if (team < 1 || static_cast<std::size_t>(team) >= team_seen_.size()) {
        return false;
    }

    const auto index = static_cast<std::size_t>(team - 1);
    return team_seen_.at(static_cast<std::size_t>(team)) && settings_.roster.at(index).player >= 0 &&
           (match.data.teams.teams.at(index).flags & CRATE_SPY_FLAG) != 0;
}

void MatchView::start_landscape(const sim::MatchState& match) {
    if (landscape_ || landscape_failed_ || find_landscape(match) == nullptr) {
        return;
    }

    auto started = start_landscape_view(landscape_view_setup(match, sky_gradient_column_));
    if (!started) {
        landscape_failed_ = true;
        landscape_refusal_ = started.error();
        return;
    }

    landscape_ = *started;
}

void MatchView::reloaded() {
    landscape_.reset();
    landscape_failed_ = false;
    effects_.clear();
    sprites_ = {};
    chips_ = {};
    lights_.clear();
    particles_.clear();
}

void MatchView::set_effects(bool lighting, bool particles) {
    if (!lighting) {
        lights_.clear();
    }

    if (!particles) {
        particles_.clear();
    }

    lighting_ = lighting;
    particles_on_ = particles;
}

void MatchView::rewound(MatchPictures& pictures) {
    for (const sim::ObjectId object : pictured_) {
        pictures.per_object.forget(object);
    }

    for (const std::uint32_t picture : popup_pictures_) {
        pictures.popups.forget_popup(picture);
    }

    reloaded();
    shake_ = {};
    sounds_.clear();
    blasts_.clear();
    shots_spun_.clear();
    cursor_reports_.clear();
    crate_reports_.clear();
    projectile_looks_.clear();
    crate_sways_.clear();
    fire_looks_.clear();
    worm_looks_.clear();
    pictured_.clear();
    popup_pictures_.clear();
    next_popup_picture_ = 0;
    panel_kept_out_ = false;
    landscape_refusal_.reset();
    board_line_refusal_.reset();
    crates_shown_ = false;
    team_looks_ = {};
    strip_state_ = {};
    lean_ = 0;
}

void MatchView::renumbered() {
    projectile_looks_.clear();
    crate_sways_.clear();
    fire_looks_.clear();
    worm_looks_.clear();
}

// The step's explosions, as the landscape entity's handler takes them (messages
// 28 and 118), then the panel's slide after a step.
void MatchView::after_step(const sim::MatchState& match) {
    start_landscape(match);
    shake_.after_step(match);

    if (landscape_) {
        for (const sim::ExplosionEffects& effects : blasts_) {
            if (const auto pushed =
                    push_debris(*landscape_, debris_blast(match, effects, landscape_look_, step_camera_));
                !pushed && !landscape_refusal_) {
                landscape_refusal_ = pushed.error();
            }
        }
    }

    blasts_.clear();
    if (lighting_) {
        lights_.after_step();
    }

    if (particles_on_) {
        particles_.after_step(match);
    }

    for (const sim::ShotSpun& spun : std::exchange(shots_spun_, {})) {
        if (const ObjectNode* node = live(match, spun.shot)) {
            if (const auto* shot = std::get_if<sim::Projectile>(&node->kind)) {
                spin_projectile(projectile_look(spun.shot, *shot), spun);
            }
        }
    }

    step_hud_slides(slides_, std::exchange(panel_kept_out_, false));
    // The board's state goes from 0 to 1 only with its fade at 0, which the
    // next step raises.
    const sim::LineQueue& board = match.transient.lines;
    if (match.setup.has_display && board.state == sim::LineState::FADING_IN && board.fade == 0) {
        board_line_started_ = true;
    }

    // The flag after the step: each report in the step's order, read
    // against the match as the step left it.
    for (const std::int32_t report : std::exchange(crate_reports_, {})) {
        crates_shown_ = report == SHOWN_BY_SPY || crates_spied(match, report);
    }

    for (const auto& node : match.objects) {
        const auto* crate = std::get_if<sim::Crate>(&node.kind);
        if (node.removed || crate == nullptr) {
            continue;
        }

        const auto state = static_cast<sim::CrateState>(crate->entity.block.state);
        const auto [sway, added] = crate_sways_.try_emplace(node.id, CrateSway{.state = state, .sway = 0});

        if (!added && sway->second.state != state) {
            if (crate_sway_restarts(state)) {
                sway->second.sway = 0;
            }

            sway->second.state = state;
        }
    }

    std::erase_if(crate_sways_, [&](const auto& entry) { return live(match, entry.first) == nullptr; });

    // The worms take what the step wrote of their eased values.
    for (const auto& node : match.objects) {
        const auto* worm = std::get_if<sim::Worm>(&node.kind);
        if (node.removed || worm == nullptr) {
            continue;
        }

        if (const auto look = worm_looks_.find(node.id); look != worm_looks_.end()) {
            after_worm_step(look->second, *worm);
        } else {
            worm_looks_.emplace(node.id, start_worm_look(*worm, tags_left_off_));
        }
    }

    std::erase_if(worm_looks_, [&](const auto& entry) { return live(match, entry.first) == nullptr; });
    // The teams' cursors, each event read against its team as the step
    // left it.
    const std::vector<const sim::Team*> teams = teams_in(match);

    for (const CursorReport& report : std::exchange(cursor_reports_, {})) {
        const std::int32_t number = std::visit([](const auto& event) { return event.team; }, report);
        const auto team = std::ranges::find(teams, number, [](const sim::Team* each) { return each->block.team; });
        TeamLook* look = team_look(number);
        if (team == teams.end() || look == nullptr) {
            continue;
        }

        if (std::holds_alternative<sim::CursorTaken>(report)) {
            cursor_taken(*look, **team, match);
        } else if (const auto* placed = std::get_if<sim::CursorPlaced>(&report)) {
            cursor_placed(*look, **team, match, *placed);
        } else if (const auto* turned = std::get_if<sim::CursorTurned>(&report)) {
            cursor_turned(*look, turned->way);
        } else {
            cursor_released(*look);
        }
    }
}

// The sprite's phase starts where the shot's construction puts it.
ProjectileLook& MatchView::projectile_look(sim::ObjectId id, const sim::Projectile& shot) {
    return projectile_looks_.try_emplace(id, ProjectileLook{.phase = first_projectile_phase(shot)}).first->second;
}

WormLook& MatchView::worm_look(sim::ObjectId id, const sim::Worm& worm) {
    return worm_looks_.try_emplace(id, start_worm_look(worm, tags_left_off_)).first->second;
}

// Message PRESENTATION of the landscape entity's handler, then the crates'
void MatchView::presentation(const sim::MatchState& match) {
    // The looks are kept by the objects' kinds; one removed since the last
    // step is passed over.
    for (auto& [id, sway] : crate_sways_) {
        if (const ObjectNode* node = live(match, id)) {
            sway.sway = math::wrapping_add(sway.sway, crate_sway_step(std::get<sim::Crate>(node->kind)));
        }
    }

    // The worms' message PRESENTATION. An idle worm's line is wh-sim's to queue: its
    // present_worm says it as the next step delivers the message, so the line
    // the easing answers is not queued again here.
    for (auto& [id, look] : worm_looks_) {
        if (const ObjectNode* node = live(match, id)) {
            static_cast<void>(ease_worm(look, std::get<sim::Worm>(node->kind), match, tags_left_off_));
        }
    }

    // The teams' message PRESENTATION.
    for (const sim::Team* team : teams_in(match)) {
        if (TeamLook* look = team_look(team->block.team)) {
            ease_team(*look);
        }
    }

    // The projectiles' message PRESENTATION.
    for (const auto& node : match.objects) {
        if (const auto* shot = std::get_if<sim::Projectile>(&node.kind); shot != nullptr && !node.removed) {
            roll_projectile(projectile_look(node.id, *shot), *shot);
        }
    }

    // The manager's children in their order: the landscape first, whose bubble
    // joins the effects before their listener moves them on, the sprite pool
    // last.
    tick_landscape(match);

    for (const SoundRequest& request : effects_.tick({.water_line = match.data.frame.water_level,
                                                      .gravity = math::Fixed::from_raw(match.world.water.gravity)})) {
        sounds_.push_back(
            {.sound = static_cast<ids::EffectSample>(request.sound),
             .priority = request.priority,
             .pitch = math::Fixed::from_raw(request.pitch),
             .volume = math::Fixed::from_raw(request.volume),
             .source = {.from = sim::Heard::POINT, .x = request.x, .y = request.y, .object = sim::NO_OBJECT}});
    }

    sprites_.tick();
    // The landscape's chips, the manager's last child.
    chips_.tick(math::Fixed::from_raw(match.world.water.gravity), match.data.frame.water_level, MatchLand(match));
}

void MatchView::tick_landscape(const sim::MatchState& match) {
    start_landscape(match);
    const sim::LandscapeEntity* entity = find_landscape(match);
    if (!landscape_ || entity == nullptr) {
        return;
    }

    const auto bubble = tick_landscape_view(*landscape_, landscape_tick(match, *entity, landscape_look_));
    if (!bubble) {
        if (!landscape_refusal_) {
            landscape_refusal_ = bubble.error();
        }

        return;
    }

    if (*bubble) {
        static_cast<void>(effects_.add_bubble(
            {.x = (*bubble)->x, .y = (*bubble)->y, .speed_x = {}, .speed_y = {}, .size = (*bubble)->size},
            match.data.frame.water_level));
    }
}

// The landscape entity's message RENDER: the landscape, its debris, the wind bar.
void MatchView::draw_landscape_entity(const sim::MatchState& match, const sim::LandscapeEntity& entity,
                                      const FrameInput& input, MatchPictures& pictures, renderer::DrawList& list,
                                      FrameRefusals& refusals) {
    if (!landscape_) {
        return;
    }

    const LandscapeView& view = *landscape_;

    if (const auto drawn =
            draw_landscape(landscape_scene(match, entity, view, landscape_look_, input.drawn_part), list);
        !drawn) {
        refusals.landscape = drawn.error();
        return;
    }

    if (landscape_look_.detail >= DEBRIS_DRAW_DETAIL) {
        draw_debris({.particles = view.live_debris(),
                     .between_steps = input.drawn_part,
                     .parallax_depth = landscape_look_.debris_parallax,
                     .sudden_death_mine = match.transient.sudden_death_begun != 0},
                    list);
    }

    const HudLook& look = input.look;

    if (!wind_bar_framed_) {
        // The bar's frame, which WA.exe draws as the entity starts.
        draw_wind_bar_frame(pictures.wind_bar, hud_colour(look, HudColour::BACKGROUND),
                            hud_colour(look, HudColour::HIGHLIGHT));
        wind_bar_framed_ = true;
    }

    hud_scenes_.wind = entity.block.wind;
    hud_scenes_.wind_slide = view.wind_bar_slide;
    const WindBarScene wind_bar{.wind = entity.block.wind,
                                .arrow_phase = view.arrow_phase,
                                .slide = view.wind_bar_slide,
                                .view_width = look.view_width,
                                .view_height = look.last_view_height,
                                .background_colour = hud_colour(look, HudColour::BACKGROUND),
                                .centre_colour = hud_colour(look, HudColour::HIGHLIGHT),
                                .left_arrows = pictures.left_arrows,
                                .right_arrows = pictures.right_arrows,
                                .bar_image = pictures.wind_bar_image};
    // A front end's own HUD shows the wind: the bar is drawn where nothing
    // shows it.
    renderer::DrawList hidden;

    if (const auto drawn = draw_wind_bar(wind_bar, pictures.wind_bar, input.wa_hud_hidden ? hidden : list); !drawn) {
        refusals.wind_bar = drawn.error();
    }
}

// A shot's message RENDER: advanced only when it is targetable and not held, or a
// walking shot in the air; its drawing; its pointer until its drowning is
// handled.
void MatchView::draw_shot(const sim::MatchState& match, sim::ObjectId id, const sim::Projectile& shot,
                          sim::LookAhead& ahead, const FrameInput& input, MatchPictures& pictures,
                          renderer::DrawList& list, FrameRefusals& refusals) {
    const HudLook& look = input.look;
    const sim::EntityBlock drawn =
        projectile_drawn_ahead(shot)
            ? ahead.advance(id, math::Fixed::from_raw(look.between_steps), shot.block.phase == sim::WalkPhase::FLYING)
                  .value()
                  .entity.block
            : shot.entity.block;
    const ObjectLabels labels = object_labels(match, settings_, look, input.labels);
    lean_ = math::wrapping_add(lean_, projectile_lean(shot, drawn, input.camera.x));
    ProjectileLook& shot_look = projectile_look(id, shot);
    ProjectilePictures& texts = pictures.per_object.projectiles(id);
    pictured_.insert(id);

    if (const auto drawn_shot =
            draw_projectile(projectile_scene(match, shot, drawn, look, labels), shot_look, texts, list);
        !drawn_shot && !refusals.projectiles) {
        refusals.projectiles = drawn_shot.error();
    }

    if (!projectile_pointed_at(shot)) {
        return;
    }

    if (const auto pointed =
            draw_projectile_pointer(projectile_pointer_scene(match, shot, drawn, settings_, look), texts, list);
        !pointed && !refusals.projectiles) {
        refusals.projectiles = pointed.error();
    }
}

void MatchView::draw_worm(const sim::MatchState& match, sim::ObjectId id, const sim::Worm& worm, sim::LookAhead& ahead,
                          const FrameInput& input, MatchPictures& pictures, renderer::DrawList& list,
                          FrameRefusals& refusals) {
    const HudLook& look = input.look;
    WormLook& view = worm_look(id, worm);
    const sim::EntityBase at = worm_drawn_at(worm, id, ahead, look.between_steps);

    if (!worm_drawn(match, worm, team_seen_)) {
        return;
    }

    lean_ = math::wrapping_add(lean_, worm_lean(worm, input.camera.x));
    const auto refused = [&](std::expected<void, WormDrawError> drawn) {
        if (!drawn && !refusals.worms) {
            refusals.worms = drawn.error();
        }
    };
    const WormStrings strings = worm_strings(worm);

    const WormScene scene =
        worm_scene(match, worm, at.block, view, strings,
                   {.settings = settings_, .look = look, .switches = input.labels, .drawn_part = input.drawn_part});
    WormPictures& texts = pictures.per_object.worms(id);
    pictured_.insert(id);
    draw_jet_pack_flames(scene, list);

    if (const auto icon = weapon_icon_scene(match, worm, at.block, view, pictures.weapon_icons, look, input.drawn_part,
                                            texts.icon_box_image())) {
        if (const auto drawn = draw_weapon_icon(*icon, texts.icon_box(), view.icon_box, list);
            !drawn && !refusals.worm_icons) {
            refusals.worm_icons = drawn.error();
        }
    }

    refused(draw_body(scene, list));
    refused(draw_damage(scene, texts, list));
    draw_rope_shot(rope_shot_scene(match, worm, at.block, look), list);

    if (at.block.drowned != 0) {
        return;
    }

    if (worm.block.placement_owed == 0) {
        refused(draw_off_map(scene, texts, list));
    }

    refused(draw_tags(scene, texts, list));
    draw_crosshair(crosshair_scene(match, worm, at.block, look, team_seen_), view.crosshair, MatchLand(match), list);
    draw_turn_arrow(scene, list);
    std::vector<std::int32_t> turns;
    if (const auto rope = rope_scene(at, look, turns)) {
        draw_rope(*rope, list);
    }

    draw_lock_cloud(scene, list);
}

// An entity's message RENDER: moved on by the frame's part, its drawing, the
// restore, then the message passed to its children.
void MatchView::draw_object(const sim::MatchState& match, sim::ObjectId id, sim::LookAhead& ahead,
                            const FrameInput& input, MatchPictures& pictures, renderer::DrawList& list,
                            FrameRefusals& refusals) {
    // A removed child's slot is emptied (no object) as it goes.
    const auto* node = match.objects.find(id);
    if (node == nullptr) {
        return;
    }

    const HudLook& look = input.look;
    // Every kind drawn here is an entity, which the look-ahead advances.
    const auto drawn = [&] {
        return ahead.advance(id, math::Fixed::from_raw(look.between_steps)).value().entity.block;
    };
    const auto refused = [&](std::expected<void, ObjectDrawError> drawn_object) {
        if (!drawn_object && !refusals.objects) {
            refusals.objects = drawn_object.error();
        }
    };

    if (const auto* entity = std::get_if<sim::LandscapeEntity>(&node->kind)) {
        draw_landscape_entity(match, *entity, input, pictures, list, refusals);
    } else if (const auto* drum = std::get_if<sim::OilDrum>(&node->kind)) {
        refused(draw_oil_drum(oil_drum_scene(match, *drum, drawn(), look), list));
    } else if (const auto* grave = std::get_if<sim::Gravestone>(&node->kind)) {
        draw_gravestone(gravestone_scene(match, *grave, drawn(), settings_,
                                         pictures.graves.at(static_cast<std::size_t>(grave->block.team - 1))),
                        list);
    } else if (const auto* shot = std::get_if<sim::Projectile>(&node->kind)) {
        draw_shot(match, id, *shot, ahead, input, pictures, list, refusals);
    } else if (const auto* arrow = std::get_if<sim::Arrow>(&node->kind)) {
        draw_arrow(arrow_scene(match, *arrow, drawn()), list);
    } else if (const auto* cloud = std::get_if<sim::GasCloud>(&node->kind)) {
        draw_scatter_ring(gas_cloud_ring(match, *cloud), look.between_steps, list);
    } else if (const auto* decor = std::get_if<sim::Decor>(&node->kind)) {
        draw_decor(decor_sprite(*decor), look.between_steps, landscape_look_.detail, list);
    } else if (const auto* strike = std::get_if<sim::AirStrike>(&node->kind)) {
        draw_cluster_drop(air_strike_carrier(*strike, look.between_steps), list);
    } else if (const auto* ball = std::get_if<sim::DragonBall>(&node->kind)) {
        draw_level_flyer(dragon_ball_flyer(*ball, look.between_steps), list);
    } else if (const auto* crate = std::get_if<sim::Crate>(&node->kind)) {
        // Message RENDER: the contents and the crate, then its pointer.
        ObjectLabels labels = object_labels(match, settings_, look, input.labels);
        labels.contents_shown = labels.contents_shown || crates_shown_;
        const sim::EntityBlock block = drawn();
        const auto sway = crate_sways_.find(id);
        ObjectPictures& texts = pictures.per_object.objects(id);
        pictured_.insert(id);
        refused(draw_crate(crate_scene(match, *crate, block, labels, weapon_names_,
                                       sway != crate_sways_.end() ? sway->second.sway : 0),
                           texts, list));
        refused(draw_crate_pointer(crate_pointer_scene(match, *crate, block, look, input.camera), texts, list));
    } else if (const auto* worm = std::get_if<sim::Worm>(&node->kind)) {
        draw_worm(match, id, *worm, ahead, input, pictures, list, refusals);
    } else if (const auto* fire = std::get_if<sim::Fire>(&node->kind)) {
        draw_fire(fire_scene(match, *fire, look), fire_looks_[id], list);
    } else if (const auto* team = std::get_if<sim::Team>(&node->kind)) {
        draw_team(match, *team, input, pictures, list, refusals);
    } else if (const auto* listener = std::get_if<sim::EventListener>(&node->kind);
               listener != nullptr && listener->keys.second == EFFECTS_LISTENER) {
        const PopupColours colours{.background = hud_colour(look, HudColour::BACKGROUND),
                                   .border = hud_colour(look, HudColour::TEXT_BORDER)};
        const auto popup_refused =
            effects_.draw(look.between_steps, match.data.frame.water_level, colours, pictures.popups, list);
        if (popup_refused) {
            refusals.popups = popup_refused;
        }

        for (const Effect& effect : effects_.effects()) {
            if (const auto* popup = std::get_if<ScorePopup>(&effect)) {
                popup_pictures_.insert(popup->picture);
            }
        }
    } else if (const auto* mine = std::get_if<sim::Mine>(&node->kind)) {
        // The mine registry's fuses are drawing's copy, not kept yet: a mine
        // with a negative fuse shows none.
        const ObjectLabels labels = object_labels(match, settings_, look, input.labels);
        pictured_.insert(id);
        refused(draw_mine(mine_scene(match, *mine, drawn(), settings_, look, labels, std::nullopt),
                          pictures.per_object.objects(id), list));
    }

    for (const sim::ObjectId child : node->children.slots()) {
        draw_object(match, child, ahead, input, pictures, list, refusals);
    }
}

void MatchView::draw_team(const sim::MatchState& match, const sim::Team& team, const FrameInput& input,
                          MatchPictures& pictures, renderer::DrawList& list, FrameRefusals& refusals) {
    const TeamLook* view = team_look(team.block.team);
    if (view == nullptr) {
        return;
    }

    const HudLook& look = input.look;
    TeamPictures& drawn_on = pictures.teams;
    // The strip's colours are fixed when it is made, from the same entries.
    const StripColours colours{.border = hud_colour(look, HudColour::TEXT_BORDER),
                               .inside = hud_colour(look, HudColour::BACKGROUND)};

    if (const auto strip = draw_team_strip(team_strip_scene(match, team, *view, look, drawn_on.strip_image()),
                                           drawn_on.strip(), strip_state_, pictures.strip_icons, colours, list);
        !strip && !refusals.team_strip) {
        refusals.team_strip = strip.error();
    }

    lean_ = math::wrapping_add(lean_, draw_team_cursor(team_cursor_scene(match, team, *view, team_seen_, input.cursor,
                                                                         input.camera.x, pictures.target_pictures),
                                                       list));
    const std::string name = team_name(settings_, team.block.team);
    if (const auto ready = draw_ready_prompt(ready_prompt_scene(team, look, name, ready_label_), drawn_on, list);
        !ready && !refusals.ready_prompt) {
        refusals.ready_prompt = ready.error();
    }
}

void MatchView::slide(const sim::MatchState& match, const SlideInput& input) {
    slide_hud(slides_, input.speed, input.panel_key, match.transient.sync.replaying != 0);

    // The teams take message DISPLAY_FRAME after the manager.
    for (const sim::Team* team : teams_in(match)) {
        if (TeamLook* look = team_look(team->block.team)) {
            slide_team_strip(*look, *team, match, team_seen_, input.panel_slide_target, input.speed);
        }
    }
}

void MatchView::cursor_moved(const sim::MatchState& match, std::int32_t team, std::int32_t x) {
    TeamLook* look = team_look(team);
    if (look == nullptr) {
        return;
    }

    const std::vector<const sim::Team*> teams = teams_in(match);
    if (const auto found = std::ranges::find(teams, team, [](const sim::Team* each) { return each->block.team; });
        found != teams.end()) {
        match_view::cursor_moved(*look, **found, match, x);
    }
}

// Message RENDER as the manager takes it: the turn clock, then the board, the replay
// clock, the team panel and the weapon panel, and the message passed to its
// children in their order. Message DISPLAY_FRAME slid the HUD before the frame's steps
// (MatchView::slide).
FrameRefusals MatchView::frame(const sim::MatchState& match, const FrameInput& input, MatchPictures& pictures,
                               renderer::DrawList& list) {
    start_landscape(match);
    FrameRefusals refusals{.board_line = board_line_refusal_, .landscape_view = landscape_refusal_};
    board_line_refusal_.reset();
    landscape_refusal_.reset();
    tags_left_off_ = input.labels.tags_left_off;
    // The frame clears the lean before message RENDER.
    lean_ = 0;
    const sim::Manager* manager = find_manager(match);
    if (manager == nullptr) {
        return refusals;
    }

    const HudLook& look = input.look;
    // A front end's own HUD shows the clock, the board and the panel: theirs
    // are drawn where nothing shows them.
    renderer::DrawList hidden;
    renderer::DrawList& hud_list = input.wa_hud_hidden ? hidden : list;
    hud_scenes_.turn_timer = turn_timer_scene(match, *manager, settings_, look);

    if (const auto drawn = draw_turn_timer(hud_scenes_.turn_timer, timer_, pictures.timer, hud_list); !drawn) {
        refusals.turn_timer = drawn.error();
    }

    BoardScene board = board_scene(match, board_lines_, look, slides_, team_seen_);
    board.line_started = std::exchange(board_line_started_, false);
    hud_scenes_.board = board;

    if (const auto drawn = draw_board(board, pictures.board, hud_list); !drawn) {
        refusals.board = drawn.error();
    }

    if (const auto drawn = draw_replay_clock(replay_clock_scene(match, look, slides_), pictures.board, list); !drawn) {
        refusals.replay_clock = drawn.error();
    }

    hud_scenes_.wormhead = wormhead_hud_scene(match, look, input.waiting_for_others);
    if (const auto drawn = draw_wormhead_hud(hud_scenes_.wormhead, pictures.board, hud_list); !drawn) {
        refusals.wormhead_hud = drawn.error();
    }

    const TeamPanelScene panel =
        team_panel_scene(match, *manager, settings_, look, slides_, pictures.flags, pictures.name_line_height);
    hud_scenes_.team_panel = panel;

    if (const auto drawn = draw_team_panel(match.transient.standings, panel, bars_, pictures.panel, hud_list); !drawn) {
        refusals.team_panel = drawn.error();
    }

    if (input.weapon_panel) {
        WeaponPanelScene weapon_panel = *input.weapon_panel;
        weapon_panel.screen_width = look.view_width;
        weapon_panel.screen_height = look.last_view_height;
        draw_weapon_panel(weapon_panel, list);
    }

    // The manager's children, each kind drawing before its own children as its
    // handler does. The sprite pool and then the landscape's chips, which the
    // stream does not keep, come after the last of the event listeners the
    // manager made (the decor's last).
    const auto pools = [&] {
        sprites_.draw(input.look.between_steps, list);
        chips_.draw(input.look.between_steps, match.data.frame.water_level, MatchLand(match), list);
    };
    sim::LookAhead ahead(match);
    const auto children = match.objects.at(match.objects.root()).children.slots();
    const auto listener = [&](sim::ObjectId child) {
        const ObjectNode* found = match.objects.find(child);
        return found != nullptr && std::holds_alternative<sim::EventListener>(found->kind);
    };
    const auto last_listener = std::ranges::find_if(children.rbegin(), children.rend(), listener);
    const auto pool_after = last_listener == children.rend() ? children.end() : last_listener.base();

    for (auto child = children.begin(); child != children.end(); ++child) {
        if (child == pool_after) {
            pools();
        }

        draw_object(match, *child, ahead, input, pictures, list, refusals);
    }

    if (pool_after == children.end()) {
        pools();
    }

    const auto gone = [&](sim::ObjectId object) { return match.objects.find(object) == nullptr; };
    std::erase_if(projectile_looks_, [&](const auto& entry) { return gone(entry.first); });
    std::erase_if(fire_looks_, [&](const auto& entry) { return gone(entry.first); });
    std::erase_if(pictured_, [&](sim::ObjectId object) {
        if (!gone(object)) {
            return false;
        }

        pictures.per_object.forget(object);
        return true;
    });
    std::set<std::uint32_t> held;

    for (const Effect& effect : effects_.effects()) {
        if (const auto* popup = std::get_if<ScorePopup>(&effect)) {
            held.insert(popup->picture);
        }
    }

    std::erase_if(popup_pictures_, [&](std::uint32_t picture) {
        if (held.contains(picture)) {
            return false;
        }

        pictures.popups.forget_popup(picture);
        return true;
    });
    return refusals;
}

}  // namespace wh::renderer::match_view
