// SPDX-License-Identifier: GPL-3.0-or-later
// What wh::renderer::match_view's drawing of the match's objects (oil drums,
// gravestones, mines, crates and fires) shares: the sprite an object shows
// under water, the match's switches for the labels over them, and the text
// pictures the labels are drawn into.
#pragma once

#include <wh/renderer/match_view/text/text_image.hh>

#include <cstdint>
#include <expected>

namespace wh::renderer::match_view {

// The sprite an object shows under water (or, for a mine, while its impulse is
// halved). The low word picks the picture; the high word, the record's flags,
// is kept.
[[nodiscard]] std::uint32_t underwater_sprite(std::uint32_t sprite);

// The match's switches for the labels over objects.
struct ObjectLabels {
    // How many of a worm's tags are left off and its compact tags: objects are
    // labelled while fewer than three are left off, two with the compact tags.
    std::int32_t tags_left_off = 0;
    bool compact_tags = false;
    bool tags_see_through = false;    // a crate's contents see-through as the tags are
    bool precise = false;          // the frontend's option, or a recording playing: the precise readouts
    bool contents_shown = false;   // every crate's contents shown
    std::int32_t frame_count = 0;  // labels blink every 25
    std::int32_t background = 0;
    std::int32_t border = 0;
    std::int32_t highlight = 0;    // the blinking border
};

// Whether objects are labelled at all.
[[nodiscard]] bool labels_shown(const ObjectLabels& labels);

// The text objects the labels are drawn into.
enum class ObjectText : std::uint8_t {
    MINE_FUSE,
    CRATE_CONTENTS,
    CRATE_DISTANCE,
    CRATE_TIMER,
};

// Where the labels are drawn: wh::renderer::match_view's own pictures or a
// game's text objects.
class ObjectPictures {
public:
    virtual ~ObjectPictures() = default;
    [[nodiscard]] virtual std::expected<TextResult, TextImageError> render(ObjectText text,
                                                                           const TextRequest& request) = 0;

protected:
    ObjectPictures() = default;
    ObjectPictures(const ObjectPictures&) = default;
    ObjectPictures(ObjectPictures&&) = default;
    ObjectPictures& operator=(const ObjectPictures&) = default;
    ObjectPictures& operator=(ObjectPictures&&) = default;
};

enum class ObjectDrawError : std::uint8_t {
    // An oil drum's dent count divided by a zero limit, or a quotient past 32
    // bits: WA.exe's division faults there.
    DENT_DIVIDE_FAULT,
    // A label's text picture refused it (TextImageError).
    TEXT_FONT_OUT_OF_TABLE,
    TEXT_NO_FONT,
};

[[nodiscard]] ObjectDrawError object_error(TextImageError error);

}  // namespace wh::renderer::match_view
