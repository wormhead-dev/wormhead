// SPDX-License-Identifier: GPL-3.0-or-later
// What a backend draws from, as the display driver finds it: the sprites
// registered by number (the static, animated and device tables) and the
// pictures the text and HUD calls name. Both are interfaces so a game whose own
// code owns those buffers can hand them over without copies; SpriteSet and
// ImageSet are the owning versions the library's tests and the games use.
#pragma once

#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_image.hh>

#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <utility>

namespace wh::renderer {

// WA.exe's sprite numbers, 1..0x3FF.
inline constexpr std::uint32_t SPRITE_ID_LIMIT = 0x400;

// A static sprite's frame as the driver hands it over: the sprite's whole size,
// where the frame lies in it, and the frame's pixels, right - left wide.
struct StaticFrame {
    std::int32_t full_width = 0;
    std::int32_t full_height = 0;
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
    ImageView pixels{};
};

// A device sprite's frame as the driver hands it over: the sprite's size, where
// the frame lies in it, and the frame's surface.
struct DeviceSpriteFrame {
    std::int32_t sprite_width = 0;
    std::int32_t sprite_height = 0;
    std::int32_t left = 0;
    std::int32_t top = 0;
    ImageView pixels{};
};

// Which of the driver's tables holds a sprite number.
enum class SpriteKind : std::uint8_t {
    NONE,
    STATIC,  // the static or the animated table
    DEVICE,  // the device table
};

class SpriteSource {
public:
    SpriteSource() = default;
    SpriteSource(const SpriteSource&) = default;
    SpriteSource(SpriteSource&&) = default;
    SpriteSource& operator=(const SpriteSource&) = default;
    SpriteSource& operator=(SpriteSource&&) = default;
    virtual ~SpriteSource() = default;

    // The table that holds `id` (1..0x3FF), the static and animated tables
    // first.
    [[nodiscard]] virtual SpriteKind kind(std::uint32_t id) const = 0;
    // The frame `phase` picks of a static sprite; nothing when it picks one
    // the sprite does not have.
    [[nodiscard]] virtual std::optional<StaticFrame> static_frame(std::uint32_t id, std::int32_t phase) const = 0;
    // The same for a device sprite.
    [[nodiscard]] virtual std::optional<DeviceSpriteFrame> device_frame(std::uint32_t id, std::int32_t phase) const = 0;
};

class ImageSource {
public:
    ImageSource() = default;
    ImageSource(const ImageSource&) = default;
    ImageSource(ImageSource&&) = default;
    ImageSource& operator=(const ImageSource&) = default;
    ImageSource& operator=(ImageSource&&) = default;
    virtual ~ImageSource() = default;

    // The picture a call names, or nothing.
    [[nodiscard]] virtual std::optional<ImageView> find(ImageId image) const = 0;
};

// Pictures the set owns, by number.
class ImageSet final : public ImageSource {
public:
    ImageSet() = default;

    ImageSet(std::initializer_list<std::pair<const ImageId, IndexedImage>> images) : images_(images) {}

    IndexedImage& operator[](ImageId image) { return images_[image]; }

    [[nodiscard]] std::optional<ImageView> find(ImageId image) const override;

private:
    std::map<ImageId, IndexedImage> images_;
};

}  // namespace wh::renderer
