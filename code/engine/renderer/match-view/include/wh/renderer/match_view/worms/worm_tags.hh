// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's worm texts, from its message-3 handler: the tags
// over the worm (the jet pack's fuel, its name, its team's name and its
// health), the damage figure rising from it and, for a worm off the map, the
// marker at the map's edge with its distance. Each text is drawn into one of
// the worm's five text pictures and its record names the picture.
#pragma once

#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/renderer/match_view/worms/worm_draw.hh>

#include <cstdint>
#include <expected>
#include <string>

namespace wh::renderer::match_view {

// The worm's text pictures.
enum class WormText : std::uint8_t {
    NAME,
    TEAM,
    JET_PACK,  // the fuel
    HEALTH,
    POPUP,     // the damage figure, and the distance off the map
};

// Where a worm's texts are drawn: into wh::renderer::match_view's own pictures
// (WormTextImages), or a game's text objects.
class WormTextPictures {
public:
    virtual ~WormTextPictures() = default;

    [[nodiscard]] virtual std::expected<TextResult, TextImageError> render(WormText text,
                                                                           const TextRequest& request) = 0;

protected:
    WormTextPictures() = default;
    WormTextPictures(const WormTextPictures&) = default;
    WormTextPictures(WormTextPictures&&) = default;
    WormTextPictures& operator=(const WormTextPictures&) = default;
    WormTextPictures& operator=(WormTextPictures&&) = default;
};

// A worm's five text pictures.
struct WormTexts {
    TextImage name;
    TextImage team;
    TextImage jet_pack;
    TextImage health;
    TextImage popup;
};

// A worm's pictures, drawn through a display driver's text slots.
class WormTextImages final : public WormTextPictures {
public:
    WormTextImages(WormTexts& texts, TextDriver& driver) : texts_(&texts), driver_(&driver) {}

    [[nodiscard]] std::expected<TextResult, TextImageError> render(WormText text, const TextRequest& request) override;

private:
    WormTexts* texts_;
    TextDriver* driver_;
};

// The tags over the worm.
[[nodiscard]] std::expected<void, WormDrawError> draw_tags(const WormScene& worm, WormTextPictures& texts,
                                                           renderer::DrawList& list);

// The damage figure rising from the worm.
[[nodiscard]] std::expected<void, WormDrawError> draw_damage(const WormScene& worm, WormTextPictures& texts,
                                                             renderer::DrawList& list);

// The marker 48 pixels inside the map's edge, turned the way the worm flies,
// and its distance in tens of pixels 32 pixels behind it.
[[nodiscard]] std::expected<void, WormDrawError> draw_off_map(const WormScene& worm, WormTextPictures& texts,
                                                              renderer::DrawList& list);

// The decimal digits, a '-' first when negative; for INT32_MIN, which stays
// negative when negated, the bytes its negative remainders give.
[[nodiscard]] std::string decimal(std::int32_t value);

}  // namespace wh::renderer::match_view
