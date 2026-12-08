// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::read_sprite. A sprite that reads keeps
// its tables inside the record; every frame either decodes to width *
// height pixels or fails; a phase always lands on a frame the sprite has.
#include <wh/assets/sprites/sprite.hh>

#include <algorithm>
#include <array>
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

constexpr std::size_t MAX_CHECKED_FRAMES = 64;
constexpr std::array<std::int32_t, 7> PHASES{0, 1, 0x7FFF, 0x8000, 0xFFFF, 0x10000, -0x12345};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    assets::PaletteRegistry registry(1, 254);
    const auto sprite = assets::read_sprite(input, registry);
    if (!sprite) {
        return 0;
    }

    require(sprite->record().size() == input.size());
    require(sprite->index_table().size() == 256 && sprite->index_table()[0] == 0);
    require(sprite->pixel_area_offset() <= input.size());
    require(sprite->frame_table_offset() % 4 == 0 && sprite->frame_table_offset() <= sprite->pixel_area_offset());
    require(sprite->has_blend() ? sprite->frames().size() == 1 : sprite->frames().size() == sprite->frame_count_word());
    require(sprite->palette().size() * 3 + 12 <= input.size());

    const std::size_t checked = std::min(sprite->frames().size(), MAX_CHECKED_FRAMES);
    for (std::size_t index = 0; index < checked; ++index) {
        const auto frame = sprite->frame(index);
        if (frame) {
            require(frame->width >= 0 && frame->height >= 0);
            require(frame->pixels.size() ==
                    static_cast<std::size_t>(frame->width) * static_cast<std::size_t>(frame->height));
        }
    }

    require(!sprite->frame(sprite->frames().size()).has_value());

    const std::size_t choices = std::max<std::size_t>(sprite->frames().size(), 1);

    for (const std::int32_t phase : PHASES) {
        for (const auto rounding : {assets::FrameRounding::TRUNCATE, assets::FrameRounding::ROUND}) {
            const assets::FrameChoice choice = sprite->frame_for_phase(phase, rounding);
            require(choice.frame < choices);

            if (!sprite->has_blend()) {
                require(choice.blend == 0);
            }
        }
    }

    return 0;
}
