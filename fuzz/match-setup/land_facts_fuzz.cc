// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::match_setup::read_land_facts. A file that reads
// has at most 301 spawn points and no more collision rows than its stride
// and height hold, and reads the same twice; one that does not read stops
// the setup.
#include <wh/assets/maps/land.hh>
#include <wh/match_setup/match_land.hh>
#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/state/landscape.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>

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
    const auto read = wh::match_setup::read_land_facts(input);
    const auto again = wh::match_setup::read_land_facts(input);
    require(read == again);

    if (!read) {
        require(read.error().blocker == wh::sim::setup::SetupBlocker::UNPORTED);
        return 0;
    }

    require(read->facts.spawn_points.size() <= wh::assets::MAX_LAND_SPAWN_POINTS);
    const wh::sim::CollisionMask& collision = read->facts.collision;
    require(collision.rows.size() <= collision.stride * static_cast<std::size_t>(collision.height));
    return 0;
}
