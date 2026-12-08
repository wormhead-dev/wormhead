// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::program_bitmap. A bitmap found is a view
// into the input; its BMP file is its bytes behind a 14-byte header, and
// reads or fails without reading past itself.
#include <wh/assets/pictures/bmp.hh>
#include <wh/assets/program/program_bitmap.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <tuple>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

// The ids of a few of WA.exe's weapon icons, and one past them.
constexpr std::uint32_t IDS[] = {135, 139, 191, 354, 355};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    for (const std::uint32_t id : IDS) {
        const auto found = assets::program_bitmap(input, id);
        if (!found) {
            continue;
        }

        require(found->data() >= input.data() && found->data() + found->size() <= input.data() + input.size());
        const auto file = assets::bmp_file_of(*found);
        require(file.size() == assets::BMP_FILE_HEADER_SIZE + found->size());
        std::ignore = assets::read_bmp(file, assets::BmpReader::WA);
    }

    std::ignore = assets::read_bmp(assets::bmp_file_of(input), assets::BmpReader::WA);
    return 0;
}
