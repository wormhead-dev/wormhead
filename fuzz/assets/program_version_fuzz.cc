// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::program_version. A program reads as a
// version or as an error, without reading past itself; one with a version
// has a version resource that program_resource finds in the input.
#include <wh/assets/program/program_resource.hh>
#include <wh/assets/program/program_version.hh>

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
    if (assets::program_version(input).has_value()) {
        const auto found = assets::program_resource(input, assets::RT_VERSION_TYPE, assets::VERSION_RESOURCE_ID);
        require(found.has_value());
        require(found->data() >= input.data() && found->data() + found->size() <= input.data() + input.size());
    }

    return 0;
}
