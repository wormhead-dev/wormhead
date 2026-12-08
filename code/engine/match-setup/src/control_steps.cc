// SPDX-License-Identifier: GPL-3.0-or-later
#include <control_steps.hh>

#include <wh/match_setup/quick_options.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>

namespace wh::match_setup::steps {

std::size_t picture_of(std::span<const std::int32_t> pictures, std::int32_t value) {
    return static_cast<std::size_t>(std::distance(pictures.begin(), std::ranges::upper_bound(pictures, value)) - 1);
}

std::size_t step_index(std::size_t picture, std::size_t count, StepWay way, StepEnds ends) {
    const std::size_t last = count - 1;
    if (way == StepWay::UP) {
        if (picture < last) {
            return picture + 1;
        }

        return ends == StepEnds::WRAP ? 0 : picture;
    }

    if (picture > 0) {
        return picture - 1;
    }

    return ends == StepEnds::WRAP ? last : picture;
}

std::int32_t step_number(std::span<const std::int32_t> presets, std::int32_t value, StepWay way, StepEnds ends) {
    if (way == StepWay::UP) {
        const auto above = std::ranges::upper_bound(presets, value);
        if (above != presets.end()) {
            return *above;
        }

        return ends == StepEnds::WRAP ? presets.front() : value;
    }

    const auto below = std::ranges::lower_bound(presets, value);
    if (below != presets.begin()) {
        return *std::prev(below);
    }

    return ends == StepEnds::WRAP ? presets.back() : value;
}

std::int32_t step_picture(std::span<const std::int32_t> pictures, std::int32_t value, StepWay way, StepEnds ends) {
    return pictures[step_index(picture_of(pictures, value), pictures.size(), way, ends)];
}

}  // namespace wh::match_setup::steps
