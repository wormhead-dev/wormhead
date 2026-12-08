// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/pictures/palette_registry.hh>
#include <wh/controls/focus/focus_stack.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/ids/weapon.hh>
#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/art/ui_palette.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/hud/weapon_panel.hh>
#include <wh/renderer/match_view/hud/weapon_panel_picture.hh>
#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/state/match_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace wh::game {

// The function-key groups' labels: the utilities' first, then F1 to F12.
inline constexpr std::size_t PANEL_GROUP_COUNT = 13;

// What the weapon panel's picture looks like in a round: the UI colours, the
// sprites' bank, which gives the hatch and the labels' greying, the weapons'
// icons and short names, the utilities' row's label and font 15's line.
struct PanelPictureLook {
    renderer::UiPalette ui{};
    const assets::PaletteRegistry* sprites = nullptr;
    const renderer::PanelArt* art = nullptr;
    std::string_view util_label{};
    // By weapon kind; they outlive the picture.
    std::span<const std::string_view> weapon_names{};
    std::int32_t line_height = 0;
};

// The weapon panel's picture in a match this machine plays, which WA keeps for
// it (256 by 480), drawn as WA draws it while the panel is used (wh-controls'
// PanelRedraw), and what a frame draws of the panel.
class PanelPicture {
public:
    explicit PanelPicture(const PanelPictureLook& look);
    // Its look points into its own colours, labels and icons.
    PanelPicture(const PanelPicture&) = delete;
    PanelPicture(PanelPicture&&) = delete;
    PanelPicture& operator=(const PanelPicture&) = delete;
    PanelPicture& operator=(PanelPicture&&) = delete;
    ~PanelPicture() = default;

    // The panel after a frame's keys: what WA redrew of the picture since,
    // drawn now from the panel and the match in `text`; and the frame's
    // panel and the pointer's places from the top. The first refusal of the
    // redraws, if any: WA goes on.
    [[nodiscard]] std::optional<renderer::match_view::WeaponPanelError> follow(const sim::MatchState& match,
                                                                               controls::WeaponPanel& panel,
                                                                               const controls::FocusStack& pointer,
                                                                               renderer::match_view::TextDriver& text);

    // What the frame draws, the picture by `image`; none before the first
    // follow.
    [[nodiscard]] std::optional<renderer::match_view::WeaponPanelScene> scene(renderer::ImageId image) const;

    // The panel's slide target, which the teams' strips slide by.
    [[nodiscard]] std::int32_t slide_target() const { return slide_target_; }

    [[nodiscard]] const renderer::IndexedSurface& picture() const { return picture_; }

private:
    [[nodiscard]] renderer::match_view::WeaponPanelPictureScene picture_scene(const sim::MatchState& match,
                                                                              const controls::WeaponPanel& panel);

    renderer::UiPalette ui_{};
    renderer::match_view::WeaponPanelLook look_;
    std::array<std::string_view, PANEL_GROUP_COUNT> labels_{};
    std::vector<renderer::match_view::WeaponIcons> icons_;
    std::span<const std::string_view> weapon_names_;
    std::int32_t line_height_ = 0;
    // Each alliance's colour number: its last team's roster byte.
    std::array<std::int32_t, controls::WeaponPanel::MAX_ALLIANCES> alliance_colours_{};
    std::array<std::int32_t, controls::WeaponPanel::MAX_ALLIANCES> active_colours_{};
    std::array<bool, ids::WEAPON_COUNT> unusable_{};
    renderer::IndexedSurface picture_;
    std::optional<renderer::match_view::WeaponPanelScene> scene_;
    std::vector<std::int16_t> holders_;
    std::int32_t slide_target_ = 0;
};

}  // namespace wh::game
