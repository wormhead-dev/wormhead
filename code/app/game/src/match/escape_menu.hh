// SPDX-License-Identifier: GPL-3.0-or-later
// The Escape menu of a match this machine plays, as WA.exe runs it each
// displayed frame before the frame's keys: Escape opens it, the pointer picks
// in it and in its confirmation, and while it is open it holds the pointer and
// the keyboard over every other part of the match. The engine keeps whether it
// is open; the match's resources keep its pictures.
#pragma once

#include <match/frame_slew.hh>
#include <resources/match_resources.hh>

#include <wh/audio/classic/classic_director.hh>
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/focus/focus_handle.hh>
#include <wh/match_engine/engine.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/sim/state/settings_block.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::game {

// What a frame of the menu asks of the match's front end.
struct EscapeMenuAsks {
    // The window is to be minimised (which WA.exe turns into SC_MINIMIZE).
    bool minimise = false;
    // The volume the slider set, 16.16.
    std::optional<std::int32_t> volume{};
    // Sounds played on the screen as the menu answers a press.
    std::vector<audio::classic::ScreenSound> sounds{};
};

// The match the menu is over.
struct EscapeMenuMatch {
    // Over a network: the match plays on while the menu is open.
    bool online = false;
    // The match's volume, 16.16, which the menu starts at when it opens.
    std::int32_t volume = 0;
};

class EscapeMenu {
public:
    // A frame of the menu over `engine`, before the frame's keys, with the
    // pointer and keys of `input`. `resources` hold the menu's pictures and
    // words, none when the match isn't shown: then only Escape closes it
    // again.
    [[nodiscard]] EscapeMenuAsks frame(match_engine::Engine& engine, controls::MatchInput& input,
                                       controls::Devices& devices, MatchResources* resources,
                                       const sim::SettingsBlock& settings, const EscapeMenuMatch& shown);

    // Which picture the menu shows, from the engine's menu.
    [[nodiscard]] static renderer::match_view::MenuOpen open(const match_engine::Engine& engine);

    // The menu's slides by the frame's `slew`.
    static void slide(const match_engine::Engine& engine, renderer::match_view::PauseMenu& pictures,
                      const FrameSlew& slew);

    // Releases the menu's focus handles after closing it programmatically.
    void release_focus(controls::FocusStacks& focus);

private:
    // The menu's pictures drawn as it opens.
    static void open_pictures(const match_engine::Engine& engine, MatchResources& resources,
                              const sim::SettingsBlock& settings, std::int32_t volume);
    // The menu's places in the pointer's and the keyboard's stacks, taken
    // while it is open and given up the first frame after.
    void follow_focus(const match_engine::Engine& engine, controls::FocusStacks& focus);
    // A press in the menu or the confirmation, carried out on the engine.
    static void answer(const renderer::match_view::MenuPress& press, match_engine::Engine& engine, bool online,
                       EscapeMenuAsks& asks);

    controls::FocusHandle pointer_;
    controls::FocusHandle keyboard_;
};

}  // namespace wh::game
