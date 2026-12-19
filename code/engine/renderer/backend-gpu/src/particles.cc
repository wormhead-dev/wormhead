// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/gpu/particles.hh>

#include <algorithm>
#include <cstdint>

namespace wh::renderer::gpu {

std::uint32_t particle_cover(const Particle& particle, std::int32_t x, std::int32_t y) {
    constexpr std::int32_t UNIT = 16;
    constexpr std::int64_t WHOLE = 256;
    const std::int32_t reach = std::clamp(particle.radius, 1, MOST_PARTICLE_RADIUS) * UNIT;
    const std::int64_t apart_x =
        (std::int64_t{x} * UNIT) + (UNIT / 2) - std::clamp(particle.x, -PARTICLE_CENTRE_BOUND, PARTICLE_CENTRE_BOUND);
    const std::int64_t apart_y =
        (std::int64_t{y} * UNIT) + (UNIT / 2) - std::clamp(particle.y, -PARTICLE_CENTRE_BOUND, PARTICLE_CENTRE_BOUND);
    if (apart_x <= -reach || apart_x >= reach || apart_y <= -reach || apart_y >= reach) {
        return 0;
    }

    const std::int64_t inside = (std::int64_t{reach} * reach) - (apart_x * apart_x) - (apart_y * apart_y);
    return static_cast<std::uint32_t>(std::clamp<std::int64_t>((inside * UNIT) / reach, 0, WHOLE));
}

}  // namespace wh::renderer::gpu
