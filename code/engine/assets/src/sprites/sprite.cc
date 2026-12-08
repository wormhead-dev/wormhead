// SPDX-License-Identifier: GPL-3.0-or-later
// The .spr record, the frame a phase shows, and a slot's pixels through
// the rle decoder.
#include <wh/assets/sprites/sprite.hh>

#include <byte_stream.hh>

#include <wh/assets/pictures/rle.hh>

#include <algorithm>

namespace wh::assets {

namespace {

constexpr std::size_t SIZE_FIELD_OFFSET = 4;
constexpr std::size_t FLAGS_OFFSET = 8;
constexpr std::size_t INDEX_TABLE_OFFSET = 10;  // the colour count, then the colours; the index table after parsing
constexpr std::size_t COLOURS_OFFSET = 12;
constexpr std::size_t INDEX_TABLE_SIZE = 256;
constexpr std::uint16_t BLEND_FLAG = 0x8000;
constexpr int BLEND_SHIFT = 11;              // the 7-bit blend ends are in 1/32 of a 16.16 unit
constexpr std::int32_t PHASE_ONE = 0x10000;  // a whole turn of the phase
constexpr std::int32_t PHASE_LAST = 0xFFFF;
constexpr std::int32_t PHASE_HALF = 0x8000;

std::size_t align4(std::size_t offset) { return (offset + 3) & ~std::size_t{3}; }

SpriteError slot_error(rle::DecodeFailure failure) {
    switch (failure) {
    case rle::DecodeFailure::TRUNCATED:
        return SpriteError::TRUNCATED_SLOT;
    case rle::DecodeFailure::REFERENCE_BEFORE_START:
        return SpriteError::SLOT_COPY_BEFORE_START;
    default:  // rle::DecodeFailure::OUTPUT_OVERFLOW
        return SpriteError::SLOT_OVERFLOW;
    }
}

}  // namespace

std::span<const std::uint8_t> Sprite::index_table() const {
    return std::span(record_).subspan(INDEX_TABLE_OFFSET, INDEX_TABLE_SIZE);
}

std::expected<Sprite, SpriteError> read_sprite(std::span<const std::uint8_t> record, PaletteRegistry& registry) {
    const auto size_field = u32_at(record, SIZE_FIELD_OFFSET);
    const auto flags = u16_at(record, FLAGS_OFFSET);
    const auto colour_count = u16_at(record, INDEX_TABLE_OFFSET);
    if (!size_field || !flags || !colour_count) {
        return std::unexpected(SpriteError::TRUNCATED);
    }

    Sprite sprite;
    sprite.size_field_ = *size_field;
    sprite.flags_ = *flags;
    // The record as the game reads it. The index table reaches 266 bytes in,
    // past a short record's end (the game reads unset bytes there), so a
    // shorter record is padded with zeros.
    sprite.record_.assign(record.begin(), record.end());
    sprite.record_.resize(std::max(record.size(), INDEX_TABLE_OFFSET + INDEX_TABLE_SIZE), 0);

    ByteStream stream(record);
    stream.seek(COLOURS_OFFSET);
    const auto triples = stream.take(static_cast<std::size_t>(*colour_count) * 3);
    if (!triples) {
        return std::unexpected(SpriteError::TRUNCATED);
    }

    // The index table goes over the count and the colours already read.
    sprite.record_[INDEX_TABLE_OFFSET] = 0;

    for (std::size_t index = 0; index < *colour_count; ++index) {
        const Rgb colour{(*triples)[3 * index], (*triples)[3 * index + 1], (*triples)[3 * index + 2]};
        sprite.palette_.push_back(colour);
        sprite.record_[INDEX_TABLE_OFFSET + 1 + index] = registry.index_byte(colour);
    }

    if (sprite.compressed()) {
        const auto slot_count = stream.u16();
        if (!slot_count) {
            return std::unexpected(SpriteError::TRUNCATED);
        }

        sprite.slot_table_offset_ = align4(stream.position());
        stream.seek(sprite.slot_table_offset_);

        if (stream.position() != sprite.slot_table_offset_) {
            return std::unexpected(SpriteError::TRUNCATED);
        }

        for (std::size_t slot = 0; slot < *slot_count; ++slot) {
            const auto pixel_offset = stream.u32();
            const auto cache_pointer = stream.u32();
            const auto decoded_size = stream.u32();
            if (!pixel_offset || !cache_pointer || !decoded_size) {
                return std::unexpected(SpriteError::TRUNCATED);
            }

            sprite.slots_.push_back({.pixel_offset = *pixel_offset, .decoded_size = *decoded_size});
        }
    }

    const auto animation_rate = stream.u32();
    const auto playback = stream.u16();
    const auto width = stream.u16();
    const auto height = stream.u16();
    const auto frame_count_word = stream.u16();
    if (!animation_rate || !playback || !width || !height || !frame_count_word) {
        return std::unexpected(SpriteError::TRUNCATED);
    }

    sprite.animation_rate_ = *animation_rate;
    sprite.playback_ = *playback;
    sprite.width_ = *width;
    sprite.height_ = *height;
    sprite.frame_count_word_ = *frame_count_word;
    std::size_t frame_count = *frame_count_word;

    if ((*frame_count_word & BLEND_FLAG) != 0) {
        sprite.has_blend_ = true;
        sprite.blend_start_ = ((*frame_count_word >> 8) & 0x7F) << BLEND_SHIFT;
        sprite.blend_end_ = (*frame_count_word & 0x7F) << BLEND_SHIFT;
        frame_count = 1;
    }

    sprite.frame_count_ = static_cast<std::uint16_t>(frame_count);

    sprite.frame_table_offset_ = align4(stream.position());
    stream.seek(sprite.frame_table_offset_);

    if (stream.position() != sprite.frame_table_offset_) {
        return std::unexpected(SpriteError::TRUNCATED);
    }

    for (std::size_t frame = 0; frame < frame_count; ++frame) {
        const auto pixel_offset = stream.u32();
        const auto left = stream.u16();
        const auto top = stream.u16();
        const auto right = stream.u16();
        const auto bottom = stream.u16();
        if (!pixel_offset || !left || !top || !right || !bottom) {
            return std::unexpected(SpriteError::TRUNCATED);
        }

        sprite.frames_.push_back({.pixel_offset = *pixel_offset,
                                  .left = static_cast<std::int16_t>(*left),
                                  .top = static_cast<std::int16_t>(*top),
                                  .right = static_cast<std::int16_t>(*right),
                                  .bottom = static_cast<std::int16_t>(*bottom)});
    }

    sprite.pixel_area_offset_ = stream.position();
    sprite.record_size_ = record.size();

    if (!sprite.compressed()) {
        // The remap over (size field - pixel area) / 4 groups of
        // 4 bytes, in place, reading the index table from the same buffer.
        // WA.exe's loop counts down to zero after the first group, so no
        // whole group means 2^32 of them.
        const std::size_t area = sprite.pixel_area_offset_;
        if (sprite.size_field_ < area) {
            return std::unexpected(SpriteError::REMAPPED_AREA_INVALID);
        }

        const std::size_t groups = (sprite.size_field_ - area) / 4;
        if (groups == 0 || area + 4 * groups > record.size()) {
            return std::unexpected(SpriteError::REMAPPED_AREA_INVALID);
        }

        for (std::size_t offset = area; offset < area + 4 * groups; ++offset) {
            sprite.record_[offset] = sprite.record_[INDEX_TABLE_OFFSET + sprite.record_[offset]];
        }
    }

    return sprite;
}

std::expected<FrameImage, SpriteError> Sprite::frame(std::size_t index) const {
    if (index >= frames_.size()) {
        return std::unexpected(SpriteError::FRAME_OUT_OF_RANGE);
    }

    const SpriteFrame& entry = frames_[index];
    if (entry.width() < 0 || entry.height() < 0) {
        return std::unexpected(SpriteError::NEGATIVE_FRAME_SIZE);
    }

    FrameImage image{.width = entry.width(), .height = entry.height(), .pixels = {}};
    const std::uint64_t pixel_count =
        std::uint64_t{static_cast<std::uint32_t>(image.width)} * static_cast<std::uint32_t>(image.height);
    const std::span<const std::uint8_t> record = std::span(record_).first(record_size_);

    // Offsets are added in 64 bits, so a huge offset can't wrap round to a
    // place before the pixel area.
    if (!compressed()) {
        const std::uint64_t start = std::uint64_t{pixel_area_offset_} + entry.pixel_offset;
        if (start > record.size() || record.size() - start < pixel_count) {
            return std::unexpected(SpriteError::FRAME_OUTSIDE_PIXELS);
        }

        const auto pixels = record.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(pixel_count));
        image.pixels.assign(pixels.begin(), pixels.end());
        return image;
    }

    // The slot number is the offset's top byte, sign-extended.
    const auto slot = static_cast<std::int8_t>(entry.pixel_offset >> 24);
    const std::uint32_t offset = entry.pixel_offset & 0x00FFFFFF;
    if (slot < 0 || static_cast<std::size_t>(slot) >= slots_.size()) {
        return std::unexpected(SpriteError::SLOT_OUT_OF_RANGE);
    }

    const SpriteSlot& source = slots_[static_cast<std::size_t>(slot)];
    const std::uint64_t stream_start = std::uint64_t{pixel_area_offset_} + source.pixel_offset;
    if (stream_start > record.size()) {
        return std::unexpected(SpriteError::SLOT_OUTSIDE_RECORD);
    }

    rle::Dictionary dictionary{};
    std::ranges::copy(index_table(), dictionary.begin());
    const auto decoded =
        rle::decode(record.subspan(static_cast<std::size_t>(stream_start)), dictionary, source.decoded_size);
    if (!decoded) {
        return std::unexpected(slot_error(decoded.error()));
    }

    if (offset > decoded->pixels.size() || decoded->pixels.size() - offset < pixel_count) {
        return std::unexpected(SpriteError::FRAME_OUTSIDE_PIXELS);
    }

    const auto pixels = std::span(decoded->pixels).subspan(offset, static_cast<std::size_t>(pixel_count));
    image.pixels.assign(pixels.begin(), pixels.end());
    return image;
}

FrameChoice Sprite::frame_for_phase(std::int32_t phase, FrameRounding rounding) const {
    if ((playback_ & std::to_underlying(SpritePlayback::LOOP)) != 0) {
        phase &= PHASE_LAST;
    } else {
        phase = std::clamp(phase, 0, PHASE_LAST);
    }

    if ((playback_ & std::to_underlying(SpritePlayback::PING_PONG)) != 0) {
        phase = (phase & PHASE_LAST) * 2;

        if (phase >= PHASE_ONE) {
            phase = 2 * PHASE_ONE - 2 - phase;
        }
    }

    if (has_blend_) {
        // A 64-bit product, of which WA.exe keeps bits 16-47.
        const std::int64_t product = static_cast<std::int64_t>(blend_end_ - blend_start_) * phase;
        return {.frame = 0, .blend = blend_start_ + static_cast<std::int32_t>(product >> 16)};
    }

    const auto count = static_cast<std::int32_t>(frame_count_);

    if (rounding == FrameRounding::ROUND) {
        const std::int32_t frame = (count * phase + PHASE_HALF) >> 16;
        return {.frame = frame == count ? 0 : static_cast<std::size_t>(frame), .blend = 0};
    }

    return {.frame = static_cast<std::size_t>((count * phase) >> 16), .blend = 0};
}

}  // namespace wh::assets
