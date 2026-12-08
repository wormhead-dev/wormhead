// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::sprite -- WA.exe 3.8.1's .spr sprites: a strip of frames with
// one palette, and which frame a phase shows.
//
// Layout of a record, little endian, offsets from its start:
//   0   "SPR\x1A" (never checked)
//   4   u32 size: the remapped pixel area ends here (the archive's own size
//       for the record may be a few bytes more)
//   8   u16 flags: 0x4000 compressed (low byte 8, 0x8000 palette, as .img)
//   10  u16 colour count, then that many RGB triples
//   [compressed] u16 slot count, aligned to 4, then per slot 12 bytes:
//       u32 offset of its compressed pixels, u32 (0 on disk, unused when
//       read), u32 decoded size
//   u32 animation rate, u16 playback flags, u16 width, u16 height,
//   u16 frame count (with bit 15 set: one frame and a blend range, start
//   in bits 8-14 and end in bits 0-6, each times 2048)
//   aligned to 4: per frame 12 bytes: u32 pixel offset, s16 left, top,
//   right, bottom
//   then the pixels: compressed, one rle stream per slot and each frame at
//   offset & 0xFFFFFF of the slot in its byte 3; otherwise each frame's
//   (right - left) * (bottom - top) bytes at its offset.
//
// WA.exe parses the record in place: it writes the index table over the
// palette count and the colours it has read (byte 10 + v is the index for
// file pixel v), and maps the uncompressed pixels through that table. The
// table's bytes past the colour count are whatever the record holds there,
// so a pixel above the colour count maps to a byte of the record. The reader
// keeps the record and does the same, which makes every pixel WA.exe would
// draw come out the same, those included.
#pragma once

#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/pictures/rgb.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <utility>
#include <vector>

namespace wh::assets {

inline constexpr std::uint32_t SPRITE_MAGIC = 0x1A525053;  // "SPR\x1A"

enum class SpriteFlag : std::uint16_t {
    COMPRESSED = 0x4000,
};

// How a sprite's phase runs through its frames (the record's playback
// flags). Retail sprites use 0, LOOP and LOOP | PING_PONG; one has 0x300,
// whose bits nothing reads.
enum class SpritePlayback : std::uint16_t {
    LOOP = 0x0001,       // the phase wraps; otherwise it stops at the ends
    PING_PONG = 0x0002,  // the frames run forward, then back
};

struct SpriteFrame {
    std::uint32_t pixel_offset = 0;  // compressed: slot in bits 24-31 (signed), offset in bits 0-23
    std::int16_t left = 0;
    std::int16_t top = 0;
    std::int16_t right = 0;
    std::int16_t bottom = 0;

    [[nodiscard]] std::int32_t width() const { return right - left; }

    [[nodiscard]] std::int32_t height() const { return bottom - top; }
};

struct SpriteSlot {
    std::uint32_t pixel_offset = 0;  // of its compressed pixels, from the start of the pixel area
    std::uint32_t decoded_size = 0;  // what WA.exe allocates for the decoded pixels
};

// One frame's pixels, `width` bytes per row, already palette indices.
struct FrameImage {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> pixels;
};

enum class SpriteError : std::uint8_t {
    TRUNCATED,               // a header field or table runs past the record
    REMAPPED_AREA_INVALID,  // the size field leaves no whole pixel group (WA.exe loops 2^32 times) or ends
                            // past the record
    FRAME_OUT_OF_RANGE,  // frame() asked for a frame the sprite does not have
    NEGATIVE_FRAME_SIZE,  // right < left or bottom < top
    FRAME_OUTSIDE_PIXELS,  // the frame's pixels end past the record or the decoded slot
    SLOT_OUT_OF_RANGE,  // a compressed frame names a slot the sprite does not have
    SLOT_OUTSIDE_RECORD,  // a slot's compressed pixels start past the record
    TRUNCATED_SLOT,  // a slot's compressed pixels have no end code
    SLOT_COPY_BEFORE_START,  // a copy reaches before the slot's first pixel
    SLOT_OVERFLOW,  // a slot decodes to more than its decoded size
};

// Where a phase lands: the frame, and for a sprite with a blend range the
// blend value.
struct FrameChoice {
    std::size_t frame = 0;
    std::int32_t blend = 0;
};

// FrameRounding is the registration flag bit 0 that the sprite table gives
// each sprite: ROUND picks the nearest frame and wraps the last half-frame
// to frame 0.
enum class FrameRounding : std::uint8_t {
    TRUNCATE,
    ROUND,
};

class Sprite {
public:
    [[nodiscard]] std::uint16_t flags() const { return flags_; }

    [[nodiscard]] bool compressed() const { return (flags_ & std::to_underlying(SpriteFlag::COMPRESSED)) != 0; }

    [[nodiscard]] std::uint32_t size_field() const { return size_field_; }

    [[nodiscard]] std::span<const Rgb> palette() const { return palette_; }

    // The u32 the animation code advances the phase by.
    [[nodiscard]] std::uint32_t animation_rate() const { return animation_rate_; }

    [[nodiscard]] std::uint16_t playback() const { return playback_; }

    [[nodiscard]] std::uint16_t width() const { return width_; }

    [[nodiscard]] std::uint16_t height() const { return height_; }

    // The frame count word as stored, bit 15 included.
    [[nodiscard]] std::uint16_t frame_count_word() const { return frame_count_word_; }

    // The frames a phase runs through: the frame count, 1 with a blend
    // range, at most a registration's frame limit.
    [[nodiscard]] std::uint16_t frame_count() const { return frame_count_; }

    // What a registration with a frame limit does: a nonzero limit below
    // the frame count becomes the count. The frames themselves all stay.
    void limit_frame_count(std::uint16_t limit) {
        if (limit != 0 && frame_count_ > limit) {
            frame_count_ = limit;
        }
    }

    [[nodiscard]] bool has_blend() const { return has_blend_; }

    [[nodiscard]] std::int32_t blend_start() const { return blend_start_; }

    [[nodiscard]] std::int32_t blend_end() const { return blend_end_; }

    [[nodiscard]] std::span<const SpriteFrame> frames() const { return frames_; }

    [[nodiscard]] std::span<const SpriteSlot> slots() const { return slots_; }

    // The record after WA.exe's in-place parse: the index table at 10, the
    // uncompressed pixels mapped.
    [[nodiscard]] std::span<const std::uint8_t> record() const { return std::span(record_).first(record_size_); }

    [[nodiscard]] std::size_t frame_table_offset() const { return frame_table_offset_; }

    [[nodiscard]] std::size_t slot_table_offset() const { return slot_table_offset_; }

    [[nodiscard]] std::size_t pixel_area_offset() const { return pixel_area_offset_; }

    // The 256-byte index table (record bytes 10 to 265).
    [[nodiscard]] std::span<const std::uint8_t> index_table() const;

    // The pixels of frame `index`. A compressed frame decodes its slot.
    [[nodiscard]] std::expected<FrameImage, SpriteError> frame(std::size_t index) const;

    // The frame a phase (16.16, one turn = 0x10000) shows.
    [[nodiscard]] FrameChoice frame_for_phase(std::int32_t phase, FrameRounding rounding) const;

private:
    friend std::expected<Sprite, SpriteError> read_sprite(std::span<const std::uint8_t> record,
                                                          PaletteRegistry& registry);

    std::vector<std::uint8_t> record_;  // padded to the end of the index table
    std::size_t record_size_ = 0;  // the record's own length
    std::vector<Rgb> palette_;
    std::vector<SpriteFrame> frames_;
    std::vector<SpriteSlot> slots_;
    std::uint32_t size_field_ = 0;
    std::uint32_t animation_rate_ = 0;
    std::uint16_t flags_ = 0;
    std::uint16_t playback_ = 0;
    std::uint16_t width_ = 0;
    std::uint16_t height_ = 0;
    std::uint16_t frame_count_word_ = 0;
    std::uint16_t frame_count_ = 0;
    bool has_blend_ = false;
    std::int32_t blend_start_ = 0;
    std::int32_t blend_end_ = 0;
    std::size_t frame_table_offset_ = 0;
    std::size_t slot_table_offset_ = 0;
    std::size_t pixel_area_offset_ = 0;
};

// Parses a sprite record (as a .dir archive stores it) and adds its colours
// to `registry`. The colours are added first, so a record that fails later
// has still added them.
[[nodiscard]] std::expected<Sprite, SpriteError> read_sprite(std::span<const std::uint8_t> record,
                                                             PaletteRegistry& registry);

}  // namespace wh::assets
