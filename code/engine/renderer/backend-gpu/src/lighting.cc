// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/gpu/lighting.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace wh::renderer::gpu {

namespace {

constexpr std::uint32_t WHOLE = 256;

// What the lights give pixel (x, y), per channel in 256ths: the sum over the
// first MOST_LIGHTS lights of colour * strength * light_reach() / 65536.
std::array<std::uint32_t, 3> light_given(std::span<const Light> lights, std::int32_t x, std::int32_t y) {
    std::array<std::uint64_t, 3> given{};

    for (const Light& shown : lights.first(std::min(lights.size(), MOST_LIGHTS))) {
        const std::uint32_t reach = light_reach(shown, x, y) * std::min(shown.strength, WHOLE);
        given.at(0) += static_cast<std::uint64_t>(shown.colour.red) * reach;
        given.at(1) += static_cast<std::uint64_t>(shown.colour.green) * reach;
        given.at(2) += static_cast<std::uint64_t>(shown.colour.blue) * reach;
    }

    std::array<std::uint32_t, 3> left{};
    for (std::size_t channel = 0; channel < left.size(); ++channel) {
        left.at(channel) = static_cast<std::uint32_t>(given.at(channel) / (std::uint64_t{WHOLE} * WHOLE));
    }

    return left;
}

}  // namespace

std::uint32_t light_reach(const Light& light, std::int32_t x, std::int32_t y) {
    const std::int32_t radius = std::clamp(light.radius, 0, MOST_LIGHT_RADIUS);
    const std::int64_t apart_x =
        static_cast<std::int64_t>(x) - std::clamp(light.x, -LIGHT_CENTRE_BOUND, LIGHT_CENTRE_BOUND);
    const std::int64_t apart_y =
        static_cast<std::int64_t>(y) - std::clamp(light.y, -LIGHT_CENTRE_BOUND, LIGHT_CENTRE_BOUND);
    if (radius == 0 || std::abs(apart_x) >= radius || std::abs(apart_y) >= radius) {
        return 0;
    }

    const auto reach = static_cast<std::uint32_t>(radius * radius);
    const auto distance = static_cast<std::uint32_t>((apart_x * apart_x) + (apart_y * apart_y));
    if (distance >= reach) {
        return 0;
    }

    const std::uint32_t fall = ((reach - distance) * WHOLE) / reach;
    return (fall * fall) / WHOLE;
}

std::array<std::uint32_t, 3> light_at(const Lighting& lighting, std::span<const Light> lights, std::int32_t x,
                                      std::int32_t y, Layer layer) {
    constexpr std::uint32_t BRIGHTEST = 1024;
    if (!in_world(layer)) {
        return {WHOLE, WHOLE, WHOLE};
    }

    const std::array<std::uint32_t, 3> given = light_given(lights, x, y);
    const std::uint32_t most = std::clamp(lighting.most, WHOLE, BRIGHTEST);
    std::array<std::uint32_t, 3> taken{};

    for (std::size_t channel = 0; channel < 3; ++channel) {
        std::uint32_t added = given.at(channel);
        if (layer == Layer::BACK) {
            added = (added * std::min(lighting.back_share, WHOLE)) / WHOLE;
        }

        const std::uint32_t ambient = std::clamp(lighting.ambient.at(channel), LEAST_AMBIENT, WHOLE);
        taken.at(channel) = std::min(ambient + added, most);
    }

    return taken;
}

}  // namespace wh::renderer::gpu
