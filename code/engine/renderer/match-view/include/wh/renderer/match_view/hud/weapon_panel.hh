// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's weapon panel on the screen (wh-controls'
// WeaponPanel): its picture slides in from the right to the screen's middle,
// and while the panel's place is on top of the pointer's focus stack, its
// pointer is drawn over it: the team's cursor in its colour or, with no team,
// the two plain pointer sprites.
#pragma once

#include <wh/renderer/list/draw_list.hh>

#include <cstdint>
#include <span>

namespace wh::renderer::match_view {

struct WeaponPanelScene {
    // The panel, when it is set: how far it has slid in (16.16; zero draws
    // nothing) and its picture's size.
    std::int32_t slide = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    renderer::ImageId image{};
    std::int32_t screen_width = 0;
    std::int32_t screen_height = 0;
    // The panel's place in the pointer's focus stack (negative for none) and
    // the stack's places from its top (the pool's used ids): the pointer is
    // drawn only while the panel's is first.
    std::int32_t place = -1;
    std::span<const std::int16_t> pointer_stack{};
    std::int32_t cursor_x = 0;    // 16.16 in the panel
    std::int32_t cursor_y = 0;
    bool cursor_shown = false;    // the panel is open
    std::int32_t team = 0;        // 0 draws the two plain sprites
    // The team's roster slot (0 to 5, its marker byte in the settings),
    // read only for a team; it picks the team's cursor from sprite 0x20.
    std::uint8_t team_slot = 0;
};

// The weapon panel's drawing on the screen.
void draw_weapon_panel(const WeaponPanelScene& panel, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
