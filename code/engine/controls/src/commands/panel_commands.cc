// SPDX-License-Identifier: GPL-3.0-or-later
#include <commands/match_view.hh>
#include <commands/panel.hh>
#include <commands/pixels.hh>
#include <commands/producers.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/messages/weapon_choice.hh>
#include <wh/sim/state/round_gate.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <utility>

namespace wh::controls {

namespace {

constexpr std::int32_t FAST_CURSOR_FACTOR = 4;
constexpr std::int32_t FIRST_KIND = 1;
constexpr std::int32_t LAST_KIND = 70;
constexpr PointerButtons BOTH_CLICKS = PointerButtons::from_bits(3);
constexpr PointerButtons SECOND_CLICK = PointerButtons::from_bits(2);
constexpr PointerButtons FIRST_CLICK = PointerButtons::from_bits(1);

// The keys that close the panel (WA.exe's actions 4, 2, 6, 7, 8, 9, 5 and 1,
// held).
constexpr std::array CANCELLING{Action::JUMP,   Action::FIRE,     Action::WALK_LEFT, Action::WALK_RIGHT,
                                Action::AIM_UP, Action::AIM_DOWN, Action::BACKFLIP,  Action::NEXT_WORM};

// The team's commands for the panel.
class TeamSource final : public PanelSource {
public:
    TeamSource(ProduceContext& context, const sim::Team& team) : context_(context), team_(team) {}

    [[nodiscard]] std::int32_t team() const override { return team_.block.team; }

    [[nodiscard]] bool can_activate() override { return true; }

    [[nodiscard]] bool has_no_weapons() override {
        for (std::int32_t kind = FIRST_KIND; kind <= LAST_KIND; ++kind) {
            if (available_ammo(context_.match, team_.block.team, sim::weapon_kind(kind)) != 0) {
                return false;
            }
        }

        return true;
    }

    [[nodiscard]] bool activation_blocked() override {
        const sim::MatchState& match = context_.match;
        if (match.settings.rules().panel_always_opens() || match.settings.walk_pause > 0) {
            return true;
        }

        const sim::TeamBlock& block = team_.block;
        const sim::WormRecord* record = worm_record(match, block.team, block.worm);
        return block.worm > 0 && record != nullptr && record->turn_running == 0 && block.weapon_choice_open != 0 &&
               block.ammo_owed == 0;
    }

    [[nodiscard]] bool cancelled() override {
        return std::ranges::any_of(CANCELLING, [this](Action action) { return context_.held(action); });
    }

private:
    ProduceContext& context_;
    const sim::Team& team_;
};

// The manager's: it opens the panel only while nothing above it has the
// pointer, and chooses nothing.
class ManagerSource final : public PanelSource {
public:
    ManagerSource(ProduceContext& context, FocusHandle place) : context_(context), place_(place) {}

    [[nodiscard]] std::int32_t team() const override { return 0; }

    [[nodiscard]] bool can_activate() override { return context_.focus.pointer.on_top(place_); }

    // No alliance has any.
    [[nodiscard]] bool has_no_weapons() override {
        const sim::MatchState& match = context_.match;
        const auto& inventories = match.data.teams.inventories;
        const std::size_t alliances = std::min<std::size_t>(match.settings.alliance_count, inventories.size());
        for (std::size_t alliance = 0; alliance < alliances; ++alliance) {
            const sim::WeaponCounts counts = sim::alliance_stock(match, alliance);
            if (std::any_of(counts.begin() + FIRST_KIND, counts.begin() + LAST_KIND + 1,
                            [](std::int32_t count) { return count != 0; })) {
                return false;
            }
        }

        return true;
    }

    [[nodiscard]] bool activation_blocked() override { return false; }

    [[nodiscard]] bool cancelled() override { return false; }

private:
    ProduceContext& context_;
    FocusHandle place_;
};

}  // namespace

void keep_panel_context(ActionReader& reader, const WeaponPanel& panel, bool own_panel) {
    if (!own_panel) {
        return;
    }

    ContextStack& contexts = reader.contexts();

    if (panel.open()) {
        contexts.push(Context::PANEL, Capture::BOUND);
    } else {
        contexts.pop(Context::PANEL);
    }
}

std::optional<sim::Weapon> process_panel(ProduceContext& context, PanelSource& source) {
    WeaponPanel& panel = context.panel;
    const sim::MatchState& match = context.match;
    if ((panel.team() != 0) != (source.team() != 0)) {
        return std::nullopt;
    }

    if (!panel.matches_own_alliance(match) && !context.playback &&
        !match.settings.rules().panel_shows_every_alliance()) {
        panel.close(context.focus.pointer);
        keep_panel_context(context.reader, panel, context.own_panel);
        return std::nullopt;
    }

    if (!panel.open()) {
        if (!source.can_activate()) {
            return std::nullopt;
        }

        const PointerReading reading = context.pointer.read(context.devices);
        if (!reading.buttons.has(PointerButton::SECONDARY) || source.has_no_weapons()) {
            return std::nullopt;
        }

        context.pointer.consume(context.devices, BOTH_CLICKS);
        Pointer::commit(context.devices);

        if (source.team() != 0) {
            panel.set_team(match, source.team());
        } else if (panel.active_count() == 0) {
            context.cues.push_back(PanelCue::REFUSED);
            return std::nullopt;
        }

        panel.open_panel(context.focus.pointer);
        keep_panel_context(context.reader, panel, context.own_panel);

        if (source.activation_blocked()) {
            return std::nullopt;
        }
    }

    if (!context.focus.pointer.on_top(panel.place())) {
        return std::nullopt;
    }

    const PointerReading reading = context.pointer.read(context.devices);
    Pointer::commit(context.devices);
    context.pointer.consume(context.devices, SECOND_CLICK);

    const bool close_asked = context.own_panel && panel.take_close();
    if (reading.buttons.has(PointerButton::SECONDARY) || source.cancelled() || close_asked ||
        (context.own_panel && context.pressed(Action::PANEL_CLOSE))) {
        panel.close(context.focus.pointer);
        keep_panel_context(context.reader, panel, context.own_panel);
        return std::nullopt;
    }

    panel.push_motion(to_fixed(reading.motion.dx), to_fixed(reading.motion.dy));
    panel.apply_motion();
    context.pointer.consume(context.devices, FIRST_CLICK);
    bool picked = reading.buttons.has(PointerButton::PRIMARY);

    // A front end's own panel: its keys move the lit cell and pick, and it
    // asks for picks of the cells it points at.
    if (context.own_panel) {
        const auto pressed = [&context](Action action) { return context.pressed(action) ? 1 : 0; };
        const std::int32_t columns = pressed(Action::PANEL_RIGHT) - pressed(Action::PANEL_LEFT);
        const std::int32_t rows = pressed(Action::PANEL_DOWN) - pressed(Action::PANEL_UP);
        if (columns != 0 || rows != 0) {
            panel.step(columns, rows);
        }

        const bool asked = panel.take_pick();
        const bool key = context.pressed(Action::PANEL_PICK);
        picked = picked || asked || key;
    }

    if (!picked) {
        return std::nullopt;
    }

    const std::int32_t alliance = panel.alliance_under_cursor();
    if (alliance >= 0) {
        // Only an alliance this machine's player has a team in, but any while
        // a spectator plays a recording.
        if (!(context.playback && context.player == sim::SPECTATOR_PLAYER) &&
            !player_in_alliance(match, context.player, panel.active_alliance(alliance))) {
            return std::nullopt;
        }

        context.cues.push_back(PanelCue::TAKEN);
        panel.choose_alliance(alliance);
        return std::nullopt;
    }

    if (panel.hovered_weapon() != sim::Weapon::NONE && panel.matches_own_alliance(match)) {
        context.cues.push_back(PanelCue::TAKEN);
        return panel.hovered_weapon();
    }

    context.cues.push_back(PanelCue::REFUSED);
    return std::nullopt;
}

void produce_panel(ProduceContext& context, const sim::Team& team, TeamInput& /*input*/) {
    TeamSource source(context, team);
    if (const std::optional<sim::Weapon> weapon = process_panel(context, source)) {
        context.push(
            sim::SelectWeapon{.team = team.block.team, .worm = team.block.worm, .weapon = *weapon, .announce = 1});
        context.panel_chose = true;
    }
}

void produce_manager_panel(ProduceContext& context, FocusHandle place) {
    // The manager's choice would send nothing: the game does nothing with it.
    ManagerSource source(context, place);
    static_cast<void>(process_panel(context, source));
}

// A team's message DISPLAY_FRAME: whether the panel's team may choose now, which a change
// refreshes.
void team_frame(ProduceContext& context, const sim::Team& team) {
    WeaponPanel& panel = context.panel;
    if (panel.team() != team.block.team) {
        return;
    }

    const sim::MatchState& match = context.match;
    const sim::TeamBlock& block = team.block;
    const sim::WormRecord* record = worm_record(match, block.team, block.worm);
    const bool may_choose = !context.playback && context.player == block.player &&
                            match.transient.sync.replaying == 0 && block.has_turn != 0 && block.ammo_owed == 0 &&
                            block.worm_done == 0 && record != nullptr && record->turn_running == 0 &&
                            (block.weapon_choice_open != 0 || record->control_state == sim::WormState::AWAITING_SPAWN);
    panel.set_may_choose(may_choose, match.setup.has_display);
}

// A team's message POINTER_MOVED: the open panel's pointer, then the cursor's move
// between steps.
void team_cursor_frame(ProduceContext& context, const sim::Team& team, TeamInput& input, std::int32_t step_state) {
    WeaponPanel& panel = context.panel;
    if (panel.team() == team.block.team && panel.open() && panel.matches_own_alliance(context.match)) {
        const PointerReading reading = context.pointer.read(context.devices);
        Pointer::commit(context.devices);
        panel.push_motion(to_fixed(reading.motion.dx), to_fixed(reading.motion.dy));
    }

    move_cursor_frame(context, team, input, step_state);
}

// The cursor follows the pointer every displayed frame, so the step's producer
// finds it moved and sends where it is.
void move_cursor_frame(ProduceContext& context, const sim::Team& team, TeamInput& input, std::int32_t step_state) {
    const sim::MatchState& match = context.match;
    const sim::TeamBlock& block = team.block;

    // WA.exe also returns during an instant replay, which its one caller
    // (message POINTER_MOVED) is not sent in.
    if (context.player != block.player || block.has_turn == 0 || block.worm_done != 0 || block.walking_shots != 0) {
        return;
    }

    const sim::WormRecord* record = worm_record(match, block.team, block.worm);
    if (record == nullptr || record->turn_running != 0 || !input.turn.held() ||
        !context.focus.turn.on_top(input.turn) || !input.aims_with_cursor || !input.pointer.held() ||
        !context.focus.pointer.on_top(input.pointer)) {
        return;
    }

    if (step_state >= 0 && input.keyboard.held() && context.focus.keyboard.on_top(input.keyboard)) {
        // The direction and the girder's shape keys, written to the team's own
        // fields without a command: only while the engine steps a frame at a
        // time. Either way the pointer moves the cursor after them.
        context.note("the cursor's keys between steps while the engine steps frames");
    }

    const PointerReading reading = context.pointer.read(context.devices);
    Pointer::commit(context.devices);
    std::int32_t dx = reading.motion.dx;
    std::int32_t dy = reading.motion.dy;

    if (reading.buttons.has(PointerButton::TERTIARY)) {
        dx = math::wrapping_mul(dx, FAST_CURSOR_FACTOR);
        dy = math::wrapping_mul(dy, FAST_CURSOR_FACTOR);
    }

    if (context.held(Action::CURSOR_FAST)) {
        dx = math::wrapping_mul(dx, FAST_CURSOR_FACTOR);
        dy = math::wrapping_mul(dy, FAST_CURSOR_FACTOR);
    }

    Cursor& cursor = context.cursor;
    cursor.x = saturated(cursor.x, to_fixed(dx));
    cursor.y = saturated(cursor.y, to_fixed(dy));
    // Always the wide rule here, whatever the logic version.
    cursor.x = std::max(cursor.x, math::wrapping_add(match.setup.map_left.raw(), -4 * math::Fixed::ONE_RAW));
    cursor.x = std::min(cursor.x, math::wrapping_add(match.setup.map_right.raw(), 4 * math::Fixed::ONE_RAW - 1));
    // Two above the water, wrapping as WA.exe's subtract and shift do.
    cursor.y = std::min(cursor.y, to_fixed(math::wrapping_add(match.data.frame.water_level, -2)));
    cursor.y = std::max(cursor.y, match.setup.has_border ? 0 : -0x100 * math::Fixed::ONE_RAW);
    // The arrow's turn, which the view reads against the team's weapon.
    context.actions.emplace_back(CursorArrowFaces{.team = block.team, .x = cursor.x});

    if (!keep_girder_in_view(match, team, cursor)) {
        context.note("a girder's cursor without its target image");
    }

    // The camera keeps a moved cursor in view, unless Scroll Lock holds it.
    if (!context.held(Action::CAMERA_SCROLL_LOCK) && (dx != 0 || dy != 0)) {
        context.actions.emplace_back(FollowCursor{.x = cursor.x, .y = cursor.y});
    }
}

}  // namespace wh::controls
