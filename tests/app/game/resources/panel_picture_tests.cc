// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/match_resources.hh>
#include <resources/panel_picture.hh>

#include <wh/assets/text/language.hh>
#include <wh/controls/focus/focus_stack.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/art/ui_palette.hh>
#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numeric>
#include <optional>
#include <string_view>
#include <vector>

namespace {

using wh::assets::BASE_LANGUAGE;
using wh::controls::WeaponPanel;
using wh::game::MatchResources;
using wh::game::PanelPicture;
using wh::math::Fixed;
using wh::testing::SyntheticMatch;

constexpr std::int32_t SCREEN_WIDTH = 640;

// Text drawn as nothing, each character a pixel on.
class NoText final : public wh::renderer::match_view::TextDriver {
public:
    std::optional<Drawn> draw_string(std::int32_t /*font*/, wh::renderer::IndexedSurface& /*surface*/,
                                     std::int32_t /*x*/, std::int32_t /*y*/, std::string_view text) override {
        return Drawn{.stopped_at = static_cast<std::int32_t>(text.size()), .width = 0, .height = 0};
    }

    std::optional<std::int32_t> char_advance(std::int32_t /*font*/, std::uint8_t /*character*/) override { return 1; }
};

// The synthetic match's resources, and this machine's weapon panel on it,
// every alliance's as a recording's is, opened and brought up to date.
struct OpenPanel {
    OpenPanel()
        : resources(MatchResources::load(match.folder(), BASE_LANGUAGE, std::vector(match.land_dat),
                                         match.built->settings, SCREEN_WIDTH)
                        .value()) {
        const wh::sim::MatchState& state = match.built->state;
        panel.start(state, wh::sim::SPECTATOR_PLAYER, true, resources->panel_line_height());
        panel.set_team(state, 1);
        panel.open_panel(pointer);
        panel.update(state, wh::sim::SPECTATOR_PLAYER, true, Fixed::ONE_RAW);
    }

    SyntheticMatch match;
    std::unique_ptr<MatchResources> resources;
    WeaponPanel panel;
    wh::controls::FocusStack pointer;
};

}  // namespace

TEST_CASE("the weapon panel's picture gives the panel's slide target, which the teams' strips slide by", "[game]") {
    OpenPanel open;
    CHECK(open.resources->panel_slide_target() == 0);
    REQUIRE_FALSE(open.resources->follow_panel(open.match.built->state, open.panel, open.pointer));
    REQUIRE(open.panel.slide_target() != 0);
    CHECK(open.resources->panel_slide_target() == open.panel.slide_target());
}

TEST_CASE("the weapon panel's cell under the pointer is framed in its picture", "[game]") {
    OpenPanel open;
    const wh::sim::MatchState& state = open.match.built->state;
    // Each of the UI's colours its own, so a frame shows on the cell.
    wh::renderer::UiPalette colours{};
    std::iota(colours.begin(), colours.end(), 1);
    PanelPicture picture({.ui = colours,
                          .sprites = &open.resources->art().banks.sprites,
                          .art = &open.resources->art().panel,
                          .util_label = "Util",
                          .weapon_names = open.resources->language().weapon_names(),
                          .line_height = open.resources->panel_line_height()});
    NoText text;
    REQUIRE_FALSE(picture.follow(state, open.panel, open.pointer, text));
    const std::vector<std::uint8_t> before(picture.picture().pixels().begin(), picture.picture().pixels().end());

    // The first row's first weapon.
    const wh::controls::WeaponGrid& grid = open.panel.grid();
    REQUIRE(grid.row_count > 0);
    const auto first =
        std::ranges::find_if(grid.cells[0], [](wh::ids::Weapon weapon) { return weapon != wh::ids::Weapon::NONE; });
    REQUIRE(first != grid.cells[0].end());
    const wh::controls::PanelCell cell{.column = static_cast<std::int32_t>(first - grid.cells[0].begin()), .row = 0};
    open.panel.point_at(cell);
    REQUIRE_FALSE(picture.follow(state, open.panel, open.pointer, text));

    // The cell's square, by its middle in the panel's fixed point.
    const auto [middle_x, middle_y] = open.panel.cell_center(cell);
    const std::int32_t centre_x = Fixed::from_raw(middle_x).whole();
    const std::int32_t centre_y = Fixed::from_raw(middle_y).whole();
    const std::int32_t half = WeaponPanel::CELL_SIZE / 2;
    std::size_t changed = 0;
    for (std::int32_t y = centre_y - half; y <= centre_y + half; ++y) {
        for (std::int32_t x = centre_x - half; x <= centre_x + half; ++x) {
            const std::size_t at =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.picture().stride())) +
                static_cast<std::size_t>(x);
            if (before.at(at) != picture.picture().at(x, y)) {
                ++changed;
            }
        }
    }

    CHECK(changed > 0);
}

TEST_CASE("a copied PanelPicture rebinds its scene's pointer stack to its own holders", "[game]") {
    OpenPanel open;
    const wh::controls::FocusHandle low = open.pointer.acquire(10);
    const wh::controls::FocusHandle high = open.pointer.acquire(20);
    REQUIRE(low.held());
    REQUIRE(high.held());

    wh::renderer::UiPalette colours{};
    std::iota(colours.begin(), colours.end(), 1);
    const wh::game::PanelPictureLook look{.ui = colours,
                                          .sprites = &open.resources->art().banks.sprites,
                                          .art = &open.resources->art().panel,
                                          .util_label = "Util",
                                          .weapon_names = open.resources->language().weapon_names(),
                                          .line_height = open.resources->panel_line_height()};
    auto original = std::make_unique<PanelPicture>(look);
    NoText text;
    REQUIRE_FALSE(original->follow(open.match.built->state, open.panel, open.pointer, text));
    const auto original_scene = original->scene(wh::renderer::ImageId{});
    REQUIRE(original_scene.has_value());
    REQUIRE_FALSE(original_scene.value().pointer_stack.empty());
    const std::vector<std::int16_t> expected(original_scene.value().pointer_stack.begin(),
                                             original_scene.value().pointer_stack.end());

    auto copy = std::make_unique<PanelPicture>(*original);
    const auto before_destroy = copy->scene(wh::renderer::ImageId{});
    REQUIRE(before_destroy.has_value());
    CHECK(before_destroy.value().pointer_stack.data() != original_scene.value().pointer_stack.data());
    original.reset();

    const auto after_destroy = copy->scene(wh::renderer::ImageId{});
    REQUIRE(after_destroy.has_value());
    CHECK(std::ranges::equal(after_destroy.value().pointer_stack, expected));
}
