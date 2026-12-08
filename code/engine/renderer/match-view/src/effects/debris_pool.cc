// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/effects/debris_pool.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;

std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

// A 16.16 value's high word, read signed.
std::int32_t high_word(Fixed value) { return static_cast<std::int16_t>(value.whole()); }

}  // namespace

void DebrisPool::remove(std::size_t index) {
    --count_;
    pixels_[index] = pixels_[count_];
}

// The debris pool's message SPAWN_DEBRIS.
bool DebrisPool::add(Fixed x, Fixed y, Fixed speed_x, Fixed speed_y, std::int32_t colour, const LandProbe& land) {
    if (count_ >= CAPACITY) {
        return false;
    }

    pixels_[count_++] = {.x = x,
                         .y = y,
                         .speed_x = speed_x,
                         .speed_y = speed_y,
                         .colour = colour,
                         .inside_land = land.solid_at(high_word(x), high_word(y))};
    return true;
}

bool DebrisPool::restore(const DebrisPixel& pixel) {
    if (count_ >= CAPACITY) {
        return false;
    }

    pixels_[count_++] = pixel;
    return true;
}

// Message PRESENTATION: every pixel falls; then each is probed at its whole place and
// a gone one is replaced by the last, which is probed next.
void DebrisPool::tick(Fixed gravity, std::int32_t water_line, const LandProbe& land) {
    for (DebrisPixel& pixel : std::span(pixels_).first(count_)) {
        pixel.speed_y += gravity;
        pixel.x += pixel.speed_x;
        pixel.y += pixel.speed_y;
    }

    for (std::size_t index = 0; index < count_;) {
        DebrisPixel& pixel = pixels_[index];
        const std::int32_t solid = land.solid_at(high_word(pixel.x), high_word(pixel.y));
        if (high_word(pixel.y) > water_line || (solid != 0 && pixel.inside_land == 0)) {
            remove(index);
        } else {
            pixel.inside_land = solid;
            ++index;
        }
    }
}

// Message RENDER: each pixel probed and drawn at its place between steps; a gone
// one is replaced by the last, which waits for the next frame.
void DebrisPool::draw(std::int32_t between_steps, std::int32_t water_line, const LandProbe& land,
                      renderer::DrawList& list) {
    constexpr std::int32_t FIRST_KEY = 0x60000;

    for (std::size_t index = 0; index < count_; ++index) {
        DebrisPixel& pixel = pixels_[index];
        const std::int32_t x = wrapping_add(scaled(pixel.speed_x.raw(), between_steps), pixel.x.raw());
        const std::int32_t y = wrapping_add(scaled(pixel.speed_y.raw(), between_steps), pixel.y.raw());
        const std::int32_t solid = land.solid_at(x >> Fixed::WHOLE_SHIFT, y >> Fixed::WHOLE_SHIFT);
        if ((y >> Fixed::WHOLE_SHIFT) > water_line || (solid != 0 && pixel.inside_land == 0)) {
            remove(index);
            continue;
        }

        pixel.inside_land = solid;
        static_cast<void>(list.push(
            renderer::OutlinedDot{.key = renderer::SortKey{wrapping_add(static_cast<std::int32_t>(index), FIRST_KEY)},
                                  .fill_colour = pixel.colour,
                                  .outline_colour = pixel.colour,
                                  .x = Fixed::from_raw(x),
                                  .y = Fixed::from_raw(y)}));
    }
}

}  // namespace wh::renderer::match_view
