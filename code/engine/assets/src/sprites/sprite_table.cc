// SPDX-License-Identifier: GPL-3.0-or-later
// The sprite tables' walk: an entry with a fallback file is tried again
// with it. The tables themselves are in sprite_table_data.cc.
#include <wh/assets/sprites/sprite_table.hh>

namespace wh::assets {

std::optional<DirArchive::Entry> find_sprite(const DirArchive& archive, const SpriteTableEntry& entry) {
    if (const auto found = archive.find(entry.file)) {
        return *found;
    }

    if (entry.fallback.empty()) {
        return std::nullopt;
    }

    if (const auto found = archive.find(entry.fallback)) {
        return *found;
    }

    return std::nullopt;
}

}  // namespace wh::assets
