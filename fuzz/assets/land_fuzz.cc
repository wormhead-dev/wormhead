// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::read_land. A land that reads has at most
// 301 spawn points and keeps only 1-bit masks, and reads the same twice.
#include <wh/assets/maps/land.hh>

#include <cstdint>
#include <exception>
#include <span>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    assets::PaletteRegistry registry(1, 254);
    const auto land = assets::read_land(input, registry);
    assets::PaletteRegistry fresh(1, 254);
    const auto again = assets::read_land(input, fresh);
    require(land.has_value() == again.has_value());

    if (!land) {
        require(again.error().error == land.error().error && again.error().image_error == land.error().image_error);
        const bool picture_error = land.error().error == assets::LandError::ART_UNREADABLE ||
                                   land.error().error == assets::LandError::COLLISION_UNREADABLE ||
                                   land.error().error == assets::LandError::MASK_UNREADABLE;
        require(picture_error == land.error().image_error.has_value());
        return 0;
    }

    require(land->spawn_points.size() <= assets::MAX_LAND_SPAWN_POINTS);
    require(!land->collision || land->collision->bits_per_pixel == 1);
    require(!land->mask || land->mask->bits_per_pixel == 1);
    require(land->theme_directory.size() <= 255 && land->water_directory.size() <= 255);
    require(again->art.pixels == land->art.pixels && again->spawn_points == land->spawn_points);
    return 0;
}
