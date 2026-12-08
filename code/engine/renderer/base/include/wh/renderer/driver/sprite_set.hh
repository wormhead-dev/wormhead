// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::SpriteSet -- the sprites the display driver draws by number:
// static sprites with their frames decoded, and device sprites (the water's
// layer.spr and the theme's back.spr). The driver's animated table has no
// producer in WA.exe 3.8.1 (nothing registers into it) and is not modelled.
#pragma once

#include <wh/assets/sprites/device_sprite.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/renderer/driver/sources.hh>
#include <wh/renderer/raster/indexed_image.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace wh::renderer {

// A static sprite with every frame decoded, as the resolver reads it
class StaticSprite {
public:
    // Decodes every frame; fails as the first frame that does not decode.
    [[nodiscard]] static std::expected<StaticSprite, assets::SpriteError> decode(assets::Sprite sprite,
                                                                                 assets::FrameRounding rounding);

    [[nodiscard]] const assets::Sprite& sprite() const { return sprite_; }

    [[nodiscard]] assets::FrameRounding rounding() const { return rounding_; }

    // A frame's pixels, its own width wide.
    [[nodiscard]] const IndexedImage& frame_image(std::size_t frame) const { return frames_[frame]; }

private:
    StaticSprite(assets::Sprite sprite, assets::FrameRounding rounding, std::vector<IndexedImage> frames)
        : sprite_(std::move(sprite))
        , rounding_(rounding)
        , frames_(std::move(frames)) {}

    assets::Sprite sprite_;
    assets::FrameRounding rounding_;
    std::vector<IndexedImage> frames_;
};

enum class SpriteSetError : std::uint8_t {
    ID_OUT_OF_RANGE,  // 0 or past 0x3FF
    ALREADY_REGISTERED,
};

class SpriteSet final : public SpriteSource {
public:
    [[nodiscard]] std::expected<void, SpriteSetError> add_static(std::uint32_t id, StaticSprite sprite);
    [[nodiscard]] std::expected<void, SpriteSetError> add_device(std::uint32_t id, assets::DeviceSprite sprite);

    [[nodiscard]] SpriteKind kind(std::uint32_t id) const override;
    // The frame the driver picks for a static sprite.
    [[nodiscard]] std::optional<StaticFrame> static_frame(std::uint32_t id, std::int32_t phase) const override;
    // The frame the driver picks for a device sprite.
    [[nodiscard]] std::optional<DeviceSpriteFrame> device_frame(std::uint32_t id, std::int32_t phase) const override;

private:
    [[nodiscard]] std::expected<void, SpriteSetError> claim(std::uint32_t id) const;

    std::array<std::shared_ptr<const StaticSprite>, SPRITE_ID_LIMIT> statics_{};
    std::array<std::shared_ptr<const assets::DeviceSprite>, SPRITE_ID_LIMIT> devices_{};
};

}  // namespace wh::renderer
