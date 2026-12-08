// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::read_scheme. A scheme read without the
// RubberWorm import writes back to a file that reads to the same body (less
// the super weapons' powers a v1 file cannot hold), with valid extended
// options; the import never breaks a read that succeeded without it.
#include <wh/assets/game_files/scheme.hh>

#include <algorithm>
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

constexpr std::size_t WEAPON_BYTES = 4;
constexpr std::size_t POWER_BYTE = 1;

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const auto plain = assets::read_scheme(input, {.import_rubberworm = false});
    const auto imported = assets::read_scheme(input, {.import_rubberworm = true});
    require(plain.has_value() == imported.has_value());

    if (!plain) {
        require(plain.error().error == imported.error().error);
        return 0;
    }

    require(!plain->rubberworm_imported);
    require(!assets::first_invalid_extended_option(plain->body.extended()).has_value());

    const assets::SchemeClassification classification = assets::classify_scheme(plain->body);
    require(classification.extended_length <= assets::SCHEME_EXTENDED_SIZE);
    const auto file = assets::write_scheme(plain->body);
    const auto again = assets::read_scheme(file, {.import_rubberworm = false});
    require(again.has_value());
    require(again->file_version == classification.version);
    assets::SchemeBody expected = plain->body;

    if (classification.version == assets::SchemeVersion::V1) {
        for (std::size_t weapon = 0; weapon < assets::SCHEME_SUPER_WEAPON_COUNT; ++weapon) {
            expected.bytes[assets::SCHEME_SUPER_WEAPONS_OFFSET + weapon * WEAPON_BYTES + POWER_BYTE] = 0;
        }
    }

    require(again->body == expected);
    require(assets::classify_scheme(again->body).version == classification.version);
    return 0;
}
