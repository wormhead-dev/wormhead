// SPDX-License-Identifier: GPL-3.0-or-later
#include <art/archive_picture.hh>

#include <utility>

namespace wh::renderer {

std::optional<assets::Image> load_picture(const assets::DirArchive& archive, std::string_view name,
                                          assets::PaletteRegistry& bank) {
    const auto found = archive.find(name);
    if (!found) {
        return std::nullopt;
    }

    const auto record = archive.record(*found);
    if (!record) {
        return std::nullopt;
    }

    auto read = assets::read_image(*record, bank, assets::PixelAlignment::DWORD);
    if (!read) {
        return std::nullopt;
    }

    return std::move(read->image);
}

}  // namespace wh::renderer
