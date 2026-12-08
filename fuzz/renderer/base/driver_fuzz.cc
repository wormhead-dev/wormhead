// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::renderer's display driver. The input sets a
// small back buffer's view centre and clip rectangle and three sky pictures,
// then runs driver calls (fills, both lines, dots, skies, the landscape's
// cells made, restored and drawn) and blits of a small image under every
// transform, with and without a blend table. Invariants: nothing outside the clip
// rectangle is ever written, and the same input draws the same pixels.
#include <wh/math/wrapping.hh>
#include <wh/renderer/cpu/backend.hh>
#include <wh/renderer/driver/sprite_set.hh>
#include <wh/renderer/raster/blit.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <vector>

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

class Input {
public:
    explicit Input(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] bool empty() const { return bytes_.empty(); }

    std::uint8_t byte() {
        if (bytes_.empty()) {
            return 0;
        }

        const std::uint8_t value = bytes_.front();
        bytes_ = bytes_.subspan(1);
        return value;
    }

    std::int32_t word() {
        std::uint32_t value = 0;

        for (int index = 0; index < 4; ++index) {
            value = (value << 8U) | byte();
        }

        return static_cast<std::int32_t>(value);
    }

    // Mostly small coordinates around the buffer, sometimes anything.
    std::int32_t coordinate() {
        constexpr std::int32_t SPAN = 48;
        constexpr std::int32_t BELOW = 16;
        return (byte() & 7U) == 0 ? word() : static_cast<std::int32_t>(byte() % SPAN) - BELOW;
    }

    wh::math::Fixed fixed() {
        return (byte() & 7U) == 0
                   ? wh::math::Fixed::from_raw(word())
                   : wh::math::Fixed::from_int(coordinate()) + wh::math::Fixed::from_raw(word() & 0xFFFF);
    }

private:
    std::span<const std::uint8_t> bytes_;
};

constexpr std::int32_t SURFACE_SIZE = 16;

wh::renderer::BlendTable make_table() {
    wh::renderer::BlendTable table{};
    for (std::size_t index = 0; index < table.size(); ++index) {
        table[index] = static_cast<std::uint8_t>((index * 7) ^ (index >> 8));
    }

    return table;
}

std::vector<std::uint8_t> draw(std::span<const std::uint8_t> bytes) {
    std::vector<std::uint8_t> outcomes;
    const auto note = [&](bool drawn) { outcomes.push_back(drawn ? 1 : 0); };
    static const wh::renderer::BlendTable TABLE = make_table();
    Input input(bytes);
    static const wh::renderer::SpriteSet SPRITES;
    // Skies 8, 64 or 5 wide, up to 40 rows; id 4 is unknown.
    wh::renderer::ImageSet images;
    constexpr std::array<std::int32_t, 3> SKY_WIDTHS{8, 64, 5};

    for (std::uint32_t id = 1; id <= 3; ++id) {
        const std::int32_t width = SKY_WIDTHS[input.byte() % SKY_WIDTHS.size()];
        const std::int32_t height = input.byte() % 40;
        const std::int32_t stride = width + (input.byte() % 3);
        const std::uint8_t seed = input.byte();
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(stride * height));
        for (std::size_t index = 0; index < pixels.size(); ++index) {
            pixels[index] = static_cast<std::uint8_t>((index * seed) % 5);
        }

        images[wh::renderer::ImageId{id}] = {.width = width, .height = height, .stride = stride, .pixels = pixels};
    }

    // The landscape the cells restore from.
    constexpr std::int32_t LAND_WIDTH = 140;
    constexpr std::int32_t LAND_HEIGHT = 80;
    std::vector<std::uint8_t> land_pixels(static_cast<std::size_t>(LAND_WIDTH * LAND_HEIGHT));
    for (std::size_t index = 0; index < land_pixels.size(); ++index) {
        land_pixels[index] = static_cast<std::uint8_t>((index % 7) * (index % 3));
    }

    const wh::renderer::ImageView land{
        .width = LAND_WIDTH, .height = LAND_HEIGHT, .stride = LAND_WIDTH, .pixels = land_pixels};
    wh::renderer::cpu::Backend backend(SURFACE_SIZE, SURFACE_SIZE, SPRITES, images);
    backend.set_view_centre(input.fixed(), input.fixed());
    backend.set_clip_rect(input.fixed(), input.fixed(), input.fixed(), input.fixed());
    const wh::renderer::ClipRect clip = backend.surface().clip();

    std::array<std::uint8_t, 24> image_pixels{};
    for (std::uint8_t& pixel : image_pixels) {
        pixel = (input.byte() & 1U) != 0 ? input.byte() : 0;
    }

    const wh::renderer::ImageView image{.width = 5, .height = 4, .stride = 6, .pixels = image_pixels};

    wh::renderer::IndexedSurface blits(SURFACE_SIZE, SURFACE_SIZE);
    blits.set_clip(clip);

    while (!input.empty()) {
        namespace driver = wh::renderer::driver;
        constexpr std::uint8_t KINDS = 10;

        switch (input.byte() % KINDS) {
        case 0:
            note(backend
                     .draw(driver::FillRect{input.coordinate(), input.coordinate(), input.coordinate(),
                                            input.coordinate(), input.byte()})
                     .has_value());
            break;
        case 1:
            note(
                backend.draw(driver::DrawLine{input.fixed(), input.fixed(), input.fixed(), input.fixed(), input.byte()})
                    .has_value());
            break;
        case 2:
            note(backend
                     .draw(driver::DrawTwoColourLine{input.fixed(), input.fixed(), input.fixed(), input.fixed(),
                                                     input.byte(), input.byte()})
                     .has_value());
            break;
        case 3:
            note(backend
                     .draw(driver::DrawOutlinedDot{input.coordinate(), input.coordinate(), input.byte(), input.byte()})
                     .has_value());
            break;
        case 4:
            note(backend
                     .draw(driver::BlitTiledBackground{input.coordinate(), input.coordinate(),
                                                       wh::renderer::ImageId{1U + (input.byte() % 4U)}})
                     .has_value());
            break;
        case 5: {
            // Up to the landscape picture's size, now and then negative.
            const std::int32_t width = (input.byte() % (LAND_WIDTH + 2)) - 2;
            const std::int32_t height = (input.byte() % (LAND_HEIGHT + 2)) - 2;
            note(backend.build_landscape(width, height).has_value());
            break;
        }
        case 6: {
            const wh::renderer::ClipRect area{.left = wh::math::wrapping_mul(input.coordinate(), 4),
                                              .top = wh::math::wrapping_mul(input.coordinate(), 4),
                                              .right = wh::math::wrapping_mul(input.coordinate(), 4),
                                              .bottom = wh::math::wrapping_mul(input.coordinate(), 4)};
            note(backend.restore_landscape(area, land).has_value());
            break;
        }
        case 7: {
            constexpr std::array<std::uint32_t, 3> MODES{1, 0x100001, 2};
            note(backend
                     .draw(driver::BlitLandscape{input.fixed(), input.fixed(),
                                                 wh::math::wrapping_mul(input.coordinate(), 4),
                                                 MODES[input.byte() % MODES.size()]})
                     .has_value());
            break;
        }
        case 8:
            backend.device_restored();
            break;
        default: {
            const std::int32_t rotation = static_cast<std::int32_t>(input.byte() % 18) - 1;
            const std::int32_t mode = input.byte() % 7;
            note(wh::renderer::blit_rect(blits, {.x = input.coordinate(),
                                                 .y = input.coordinate(),
                                                 .width = input.coordinate(),
                                                 .height = input.coordinate(),
                                                 .source = image,
                                                 .source_x = input.byte() % 8,
                                                 .source_y = input.byte() % 6,
                                                 .table = (input.byte() & 1U) != 0 ? &TABLE : nullptr,
                                                 .transform = (rotation << 16) | mode})
                     .has_value());
            break;
        }
        }
    }

    std::vector<std::uint8_t> pixels(backend.surface().pixels().begin(), backend.surface().pixels().end());
    pixels.insert(pixels.end(), blits.pixels().begin(), blits.pixels().end());
    pixels.insert(pixels.end(), outcomes.begin(), outcomes.end());

    for (std::int32_t y = 0; y < SURFACE_SIZE; ++y) {
        for (std::int32_t x = 0; x < SURFACE_SIZE; ++x) {
            if (x >= clip.left && x < clip.right && y >= clip.top && y < clip.bottom) {
                continue;
            }

            require(backend.surface().at(x, y) == 0 && blits.at(x, y) == 0);
        }
    }

    return pixels;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> bytes(data, size);
    require(draw(bytes) == draw(bytes));
    return 0;
}
