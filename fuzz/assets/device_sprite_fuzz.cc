// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::read_device_sprite. A sprite that reads
// has its frame count's frames when the count is positive, each with
// width * height pixels or none for no area, and the pixels came from the
// record.
#include <wh/assets/sprites/device_sprite.hh>

#include <cstddef>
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
    const auto sprite = assets::read_device_sprite(input, registry);
    if (!sprite) {
        return 0;
    }

    require(sprite->frames.size() == static_cast<std::size_t>(sprite->frame_count > 0 ? sprite->frame_count : 0));
    std::size_t pixels = 0;

    for (const assets::DeviceFrame& frame : sprite->frames) {
        const bool empty = frame.width() == 0 || frame.height() == 0;
        require(empty ? frame.pixels.empty()
                      : frame.pixels.size() ==
                            static_cast<std::size_t>(frame.width()) * static_cast<std::size_t>(frame.height()));
        pixels += frame.pixels.size();
    }

    require(pixels <= input.size());
    return 0;
}
