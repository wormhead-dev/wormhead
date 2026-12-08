// SPDX-License-Identifier: GPL-3.0-or-later Every named field of the match
// settings block (settings_block.hh), and the ranges after
// SettingsBlock::local_player's byte that are masked when two blocks are
// compared, for reports that say which field differs. The checks inside WA.exe,
// the tests and the setup tools share the table (docs/design/setup.md, 6.7).
#pragma once

#include <cstddef>
#include <span>
#include <string_view>

namespace wh::sim {

struct SettingsField {
    std::size_t offset = 0;  // the first element's, in the block
    std::size_t size = 0;    // one element's
    std::string_view name;
    // A field of a repeated record (a participant, a roster record, one of
    // its worms, an alliance row) has `count` elements, `stride` bytes apart;
    // a plain field has one.
    std::size_t count = 1;
    std::size_t stride = 0;
    // A mask: bytes from SettingsBlock::local_player on that do not come from
    // the match's request (the host's paths and options, the music picks);
    // `writer` says what writes them. A named field has no writer.
    bool mask = false;
    std::string_view writer;
};

// The table: every named field once and every mask, sorted by the offset of
// their first element, no two elements overlapping, all inside the block.
[[nodiscard]] std::span<const SettingsField> settings_fields();

}  // namespace wh::sim
