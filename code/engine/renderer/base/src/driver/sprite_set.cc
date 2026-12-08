// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/driver/sprite_set.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstddef>
#include <utility>

namespace wh::renderer {

std::expected<StaticSprite, assets::SpriteError> StaticSprite::decode(assets::Sprite sprite,
                                                                      assets::FrameRounding rounding) {
    std::vector<IndexedImage> frames;
    for (std::size_t index = 0; index < sprite.frames().size(); ++index) {
        auto frame = sprite.frame(index);
        if (!frame) {
            return std::unexpected(frame.error());
        }

        frames.push_back({.width = frame->width,
                          .height = frame->height,
                          .stride = frame->width,
                          .pixels = std::move(frame->pixels)});
    }

    return StaticSprite(std::move(sprite), rounding, std::move(frames));
}

std::expected<void, SpriteSetError> SpriteSet::claim(std::uint32_t id) const {
    if (id == 0 || id >= SPRITE_ID_LIMIT) {
        return std::unexpected(SpriteSetError::ID_OUT_OF_RANGE);
    }

    if (statics_[id] || devices_[id]) {
        return std::unexpected(SpriteSetError::ALREADY_REGISTERED);
    }

    return {};
}

std::expected<void, SpriteSetError> SpriteSet::add_static(std::uint32_t id, StaticSprite sprite) {
    return claim(id).transform([&] { statics_[id] = std::make_shared<const StaticSprite>(std::move(sprite)); });
}

std::expected<void, SpriteSetError> SpriteSet::add_device(std::uint32_t id, assets::DeviceSprite sprite) {
    return claim(id).transform([&] { devices_[id] = std::make_shared<const assets::DeviceSprite>(std::move(sprite)); });
}

SpriteKind SpriteSet::kind(std::uint32_t id) const {
    if (id >= SPRITE_ID_LIMIT) {
        return SpriteKind::NONE;
    }

    if (statics_[id]) {
        return SpriteKind::STATIC;
    }

    return devices_[id] ? SpriteKind::DEVICE : SpriteKind::NONE;
}

std::optional<StaticFrame> SpriteSet::static_frame(std::uint32_t id, std::int32_t phase) const {
    const StaticSprite& sprite = *statics_[id];
    const std::size_t frame = sprite.sprite().frame_for_phase(phase, sprite.rounding()).frame;
    if (frame >= sprite.sprite().frames().size()) {
        return std::nullopt;
    }

    const assets::SpriteFrame& rect = sprite.sprite().frames()[frame];
    return StaticFrame{.full_width = sprite.sprite().width(),
                       .full_height = sprite.sprite().height(),
                       .left = rect.left,
                       .top = rect.top,
                       .right = rect.right,
                       .bottom = rect.bottom,
                       .pixels = sprite.frame_image(frame).view()};
}

std::optional<DeviceSpriteFrame> SpriteSet::device_frame(std::uint32_t id, std::int32_t phase) const {
    constexpr std::int32_t PHASE_LAST = 0xFFFF;
    const assets::DeviceSprite& sprite = *devices_[id];
    phase = (sprite.playback & std::to_underlying(assets::SpritePlayback::LOOP)) != 0
                ? phase & PHASE_LAST
                : std::clamp(phase, 0, PHASE_LAST);
    const std::int32_t count = sprite.frame_count;
    std::int32_t frame = 0;

    if ((sprite.playback & std::to_underlying(assets::SpritePlayback::PING_PONG)) != 0) {
        frame = math::wrapping_mul(math::wrapping_sub(2 * count, 1), phase) >> 16;

        if (frame >= count) {
            frame = math::wrapping_sub(math::wrapping_sub(2 * count, frame), 1);
        }
    } else {
        frame = math::wrapping_mul(count, phase) >> 16;
    }

    if (frame < 0 || static_cast<std::size_t>(frame) >= sprite.frames.size()) {
        return std::nullopt;
    }

    const assets::DeviceFrame& picture = sprite.frames[static_cast<std::size_t>(frame)];
    return DeviceSpriteFrame{
        .sprite_width = sprite.width,
        .sprite_height = sprite.height,
        .left = picture.left,
        .top = picture.top,
        .pixels = {
            .width = picture.width(), .height = picture.height(), .stride = picture.width(), .pixels = picture.pixels}};
}

}  // namespace wh::renderer
