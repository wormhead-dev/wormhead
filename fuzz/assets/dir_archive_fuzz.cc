// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::DirArchive. An archive that opens finds
// every lower-case entry it lists, in its own bucket, as the first of that
// name in the chain, and a record is returned exactly when it is inside the
// file. An archive that opens is also read as a theme (Level.dir): the
// objects come in pairs, are 8-bit and stay within the theme budget.
#include <wh/assets/dir_archive.hh>
#include <wh/assets/maps/level_objects.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <string_view>
#include <vector>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

bool plain_lower_case(std::string_view name) {
    return name.size() <= assets::MAX_LOOKUP_NAME && std::ranges::none_of(name, [](char character) {
               return character == '|' || (character >= 'A' && character <= 'Z');
           });
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const auto archive = assets::DirArchive::open(std::vector<std::uint8_t>(data, data + size));
    if (!archive) {
        return 0;
    }

    require(archive->declared_size() <= size);
    std::uint16_t previous_bucket = 0;

    for (const assets::DirArchive::Entry& entry : archive->entries()) {
        require(entry.bucket >= previous_bucket && entry.bucket < assets::DIR_BUCKET_COUNT);
        previous_bucket = entry.bucket;
        const auto record = archive->record(entry);
        require(record.has_value() == (std::uint64_t{entry.offset} + entry.size <= size));

        if (!plain_lower_case(entry.name) || assets::dir_name_hash(entry.name) != entry.bucket) {
            continue;
        }

        const auto found = archive->find(entry.name);
        require(found.has_value() && found->bucket == entry.bucket && found->name == entry.name);
        const auto first = std::ranges::find_if(archive->entries(), [&](const assets::DirArchive::Entry& other) {
            return other.bucket == entry.bucket && other.name == entry.name;
        });
        require(first->offset == found->offset && first->size == found->size);
    }

    assets::PaletteRegistry registry(1, 255);
    const auto objects = assets::read_level_objects(*archive, registry);
    if (objects) {
        require(objects->size() % 2 == 0 && objects->size() <= 2 * assets::MAX_LEVEL_OBJECT_NAMES);
        std::uint64_t bytes = 0;

        for (const assets::LevelObject& object : *objects) {
            require(object.picture.bits_per_pixel == 8);
            bytes += object.picture.pixels.size();
        }

        require(bytes <= assets::MAX_LEVEL_OBJECT_BYTES);
    }

    return 0;
}
