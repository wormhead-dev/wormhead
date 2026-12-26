// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/escape_menu.hh>

#include <resources/match_resources.hh>

#include <wh/audio/classic/classic_director.hh>
#include <wh/audio/classic/voice_pool.hh>
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/devices/pointer_buttons.hh>
#include <wh/controls/focus/focus_stack.hh>
#include <wh/controls/focus/focus_stacks.hh>
#include <wh/ids/sound_ids.hh>
#include <wh/match_engine/engine.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/renderer/match_view/hud/phone.hh>
#include <wh/sim/state/settings_block.hh>

#include <cstdint>
#include <vector>

namespace wh::game {

namespace {

namespace match_view = renderer::match_view;
using match_engine::EngineMenu;
using match_view::MenuChoice;
using match_view::MenuOpen;
using match_view::MenuPress;

// The slides don't snap: the game snaps them where one of its settings asks, a
// setting WORMHEAD doesn't have.
constexpr bool SLIDES_SNAP = false;

// The buttons the menu consumes: the primary and the secondary.
constexpr controls::PointerButtons MENU_BUTTONS =
    controls::PointerButtons::from_bits(static_cast<std::uint32_t>(controls::PointerButton::PRIMARY) |
                                        static_cast<std::uint32_t>(controls::PointerButton::SECONDARY));

// The sounds the menu plays: on the screen, priority 8, with the sample's
// full-volume flag; Escape refused plays sound 120 without it.
audio::classic::ScreenSound menu_sound(ids::EffectSample effect) {
    return {.effect = effect, .full_volume = true, .priority = match_view::MENU_SOUND_PRIORITY};
}

constexpr audio::classic::ScreenSound REFUSED_ESCAPE{.effect = ids::EffectSample::WARNING_BEEP,
                                                     .full_volume = false,
                                                     .priority = match_view::MENU_SOUND_PRIORITY,
                                                     .volume = audio::classic::UNIT_VOLUME};

// Escape, or the gamepad's back, in the open menu.
bool backed_out(controls::MatchInput& input, controls::Devices& devices) {
    const bool escape = input.menu_key(devices);
    return input.menu_back(devices) || escape;
}

}  // namespace

EscapeMenuAsks EscapeMenu::frame(match_engine::Engine& engine, controls::MatchInput& input, controls::Devices& devices,
                                 MatchResources* resources, const sim::SettingsBlock& settings,
                                 const EscapeMenuMatch& shown) {
    EscapeMenuAsks asks;
    // A menu that may no longer be open closes first.
    engine.menu_frame();
    controls::FocusStacks& focus = input.focus();
    const bool on_top = focus.pointer.on_top(pointer_) && focus.keyboard.on_top(keyboard_);

    switch (engine.menu()) {
    case EngineMenu::CLOSED:
        // Escape, whatever has the keyboard.
        if (input.menu_key(devices)) {
            if (!engine.open_menu()) {
                asks.sounds.push_back(REFUSED_ESCAPE);
            } else if (resources != nullptr) {
                open_pictures(engine, *resources, settings, shown.volume);
            }
        }

        break;
    case EngineMenu::MAIN:
    case EngineMenu::CONFIRM: {
        if (!on_top) {
            break;
        }

        if (backed_out(input, devices)) {
            engine.close_menu();
            break;
        }

        if (resources == nullptr) {
            break;
        }

        // The pointer's motion read, then used up: the motion is the menu's.
        controls::Pointer& pointer = input.pointer();
        const controls::PointerReading reading = pointer.read(devices);
        controls::Pointer::commit(devices);
        const bool primary = reading.buttons.has(controls::PointerButton::PRIMARY);
        match_view::PauseMenu& pictures = resources->pause_menu();
        const MenuPress press = engine.menu() == EngineMenu::MAIN
                                    ? pictures.press_menu(reading.motion.dx, reading.motion.dy, primary,
                                                          resources->pause_menu_words(), resources->fonts())
                                    : pictures.press_confirmation(reading.motion.dx, reading.motion.dy, primary);
        if (press.consume) {
            pointer.consume(devices, MENU_BUTTONS);
        }

        if (press.kind == MenuPress::Kind::VOLUME) {
            asks.volume = pictures.volume();
        }

        answer(press, engine, shown.online, asks);
        break;
    }
    }

    follow_focus(engine, focus);
    return asks;
}

MenuOpen EscapeMenu::open(const match_engine::Engine& engine) {
    switch (engine.menu()) {
    case EngineMenu::MAIN:
        return MenuOpen::MENU;
    case EngineMenu::CONFIRM:
        return MenuOpen::CONFIRMATION;
    case EngineMenu::CLOSED:
        break;
    }

    return MenuOpen::NONE;
}

void EscapeMenu::slide(const match_engine::Engine& engine, match_view::PauseMenu& pictures, const FrameSlew& slew) {
    pictures.slide(open(engine), slew.speed, slew.slew, SLIDES_SNAP);
}

void EscapeMenu::open_pictures(const match_engine::Engine& engine, MatchResources& resources,
                               const sim::SettingsBlock& settings, std::int32_t volume) {
    const std::vector<match_view::PauseMenuTeam> teams = match_view::pause_menu_teams(engine.match(), settings);
    const match_engine::MenuChoices choices = engine.menu_choices();
    match_view::PauseMenu& pictures = resources.pause_menu();
    pictures.set_volume(volume);
    pictures.open({.wins_shown = settings.menu_without_wins == 0,
                   .teams = teams,
                   .sudden_death = choices.sudden_death,
                   .draw = choices.draw},
                  resources.pause_menu_words(), resources.fonts());
}

void EscapeMenu::release_focus(controls::FocusStacks& focus) {
    focus.pointer.release(pointer_);
    focus.keyboard.release(keyboard_);
}

void EscapeMenu::follow_focus(const match_engine::Engine& engine, controls::FocusStacks& focus) {
    if (engine.menu() == EngineMenu::CLOSED) {
        release_focus(focus);
        return;
    }

    if (!pointer_.held()) {
        pointer_ = focus.pointer.acquire(controls::PAUSE_MENU_PRIORITY);
    }

    if (!keyboard_.held()) {
        keyboard_ = focus.keyboard.acquire(controls::PAUSE_MENU_PRIORITY);
    }
}

void EscapeMenu::answer(const MenuPress& press, match_engine::Engine& engine, bool online, EscapeMenuAsks& asks) {
    if (press.sound) {
        asks.sounds.push_back(menu_sound(*press.sound));
    }

    switch (press.kind) {
    case MenuPress::Kind::ASKED:
        engine.confirm_menu();
        break;
    case MenuPress::Kind::MINIMISE:
        // Offline the menu stays open over the paused match; online it
        // closes, and the match plays on.
        asks.minimise = true;
        if (online) {
            engine.close_menu();
        }

        break;
    case MenuPress::Kind::BACK:
        engine.close_menu();
        break;
    case MenuPress::Kind::CHOSEN:
        if (press.choice == MenuChoice::SUDDEN_DEATH) {
            static_cast<void>(engine.force_sudden_death());
        } else if (press.choice == MenuChoice::DRAW) {
            static_cast<void>(engine.draw_round());
        } else {
            static_cast<void>(engine.quit_round());
        }

        break;
    case MenuPress::Kind::NONE:
    case MenuPress::Kind::VOLUME:
    case MenuPress::Kind::REFUSED:
        break;
    }
}

}  // namespace wh::game
