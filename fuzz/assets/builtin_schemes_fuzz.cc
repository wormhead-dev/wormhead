// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::BuiltinSchemes::read and the lookup of a
// resource by its type's name. A resource found lies inside the program, and
// the program reads as the 17 built-ins or as an error; every built-in read
// is a whole scheme file, and loads.
#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/program/program_resource.hh>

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

void require_inside(std::span<const std::uint8_t> part, std::span<const std::uint8_t> input) {
    require(part.data() >= input.data() && part.data() + part.size() <= input.data() + input.size());
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    for (const assets::BuiltinScheme& builtin : assets::builtin_schemes()) {
        if (const auto found = assets::program_resource(input, "schemes", builtin.resource_id)) {
            require_inside(*found, input);
        }
    }

    if (const auto schemes = assets::BuiltinSchemes::read(input)) {
        for (const assets::BuiltinScheme& builtin : assets::builtin_schemes()) {
            const auto file = schemes->file(builtin.index);
            require(assets::is_builtin_scheme_file(file));
            static_cast<void>(schemes->load(builtin.index));
        }
    }

    return 0;
}
