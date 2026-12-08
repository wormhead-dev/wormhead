// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's score popup (kind 29): the figure a drowned worm
// leaves, rising and wobbling from the map's bottom until it meets the water.
// Message PRESENTATION moves it with the effects' generator; message RENDER draws its text, in
// the team's colour, at its place ahead by the display's place between steps,
// as a world picture (type 2).
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/sort_key.hh>
#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/sim/events/effects_thrown.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

namespace wh::renderer::match_view {

struct ScorePopup {
    std::string text{};          // 16 bytes at most
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};
    std::int32_t slot = 0;       // the font slot WA.exe's table gives its colour
    std::int32_t handle = 0;     // its draw order among the popups
    std::int32_t face = 0;       // its text's style, from its colour
    std::uint32_t picture = 0;   // which text is its own, as the view numbered it

    friend bool operator==(const ScorePopup&, const ScorePopup&) = default;
};

// Where a popup's text is drawn: its own text object.
class PopupPicture {
public:
    virtual ~PopupPicture() = default;
    [[nodiscard]] virtual std::expected<TextResult, TextImageError> render(const TextRequest& request) = 0;

protected:
    PopupPicture() = default;
    PopupPicture(const PopupPicture&) = default;
    PopupPicture(PopupPicture&&) = default;
    PopupPicture& operator=(const PopupPicture&) = default;
    PopupPicture& operator=(PopupPicture&&) = default;
};

// Each popup's own text (made in kind 4 and the popup's face), by the number
// the view gave it, until it is forgotten.
class PopupPictureStore {
public:
    virtual ~PopupPictureStore() = default;
    [[nodiscard]] virtual PopupPicture& popup(std::uint32_t picture, std::int32_t face) = 0;
    virtual void forget_popup(std::uint32_t picture) = 0;

protected:
    PopupPictureStore() = default;
    PopupPictureStore(const PopupPictureStore&) = default;
    PopupPictureStore(PopupPictureStore&&) = default;
    PopupPictureStore& operator=(const PopupPictureStore&) = default;
    PopupPictureStore& operator=(PopupPictureStore&&) = default;
};

// A drowned worm's figure: its font is the slot of the worm's colour in the
// style the frontend's text size picks, drawn in that font's face and slot;
// nothing for a colour past the style's slots (WA.exe reads past its table).
[[nodiscard]] std::optional<ScorePopup> score_popup(const sim::DamageFigureRises& figure, bool large_text,
                                                    std::uint32_t picture);

// Message PRESENTATION: false once the popup has reached the water line and goes.
[[nodiscard]] bool step_score_popup(ScorePopup& popup, std::int32_t water_line, std::uint32_t& random);

// Message RENDER: drawn while above the water, through `background` and `border`
[[nodiscard]] std::expected<void, TextImageError> draw_score_popup(const ScorePopup& popup, std::int32_t between_steps,
                                                                   std::int32_t water_line, std::int32_t background,
                                                                   std::int32_t border, PopupPicture& picture,
                                                                   renderer::DrawList& list);

}  // namespace wh::renderer::match_view
