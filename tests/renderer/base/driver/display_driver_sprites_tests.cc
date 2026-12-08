// SPDX-License-Identifier: GPL-3.0-or-later
// The display driver's picture calls: sprites by number (static and device),
// placed and turned by their flags, masked, blended, dithered and tiled;
// pictures; and their faults. The expected pictures were worked out by hand
// from what the original game draws.
#include <wh/renderer/cpu/backend.hh>
#include <wh/renderer/driver/sprite_set.hh>

#include <support/picture.hh>
#include <support/sprite_record.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::ImageSet;
using wh::renderer::RasterError;
using wh::renderer::SpriteSet;
using wh::renderer::StaticSprite;
using wh::renderer::cpu::Backend;
using wh::renderer::testing::FrameRecord;
using wh::renderer::testing::picture;
using wh::renderer::testing::read_test_sprite;
using wh::renderer::testing::sprite_record;
namespace driver = wh::renderer::driver;

namespace {

constexpr std::uint32_t NUMBERS_ID = 7;
constexpr std::uint32_t STEPS_ID = 8;
constexpr std::uint32_t TALL_ID = 9;
constexpr std::uint32_t EMPTY_ID = 10;
constexpr std::uint32_t FRAMELESS_ID = 11;
constexpr std::uint32_t FLAT_ID = 12;
constexpr std::uint32_t NEGATIVE_DEVICE_ID = 622;
constexpr std::uint32_t SLOW_ID = 469;
constexpr std::uint32_t DEVICE_ID = 620;
constexpr std::uint32_t BLANK_DEVICE_ID = 621;

StaticSprite decoded(const std::vector<std::uint8_t>& record) {
    auto sprite = StaticSprite::decode(read_test_sprite(record), wh::assets::FrameRounding::TRUNCATE);
    REQUIRE(sprite.has_value());
    return std::move(*sprite);
}

// Sprite 7: 6 x 4 with one 3 x 2 frame at (1, 1): 1 2 3 / 4 5 6.
// Sprites 8 and 469: four 1 x 1 frames of 1, 2, 3 and 4.
// Sprite 9: 1 x 200, one frame of 200 pixels of 5.
// Sprite 10: a frame with no width. Sprite 11: no frames.
// Device 620: 4 x 2 with frames 2 x 1 (3, 0) and 1 x 1 (0 = the key); 621 with a frame of no width.
const SpriteSet& sprites() {
    static const std::unique_ptr<SpriteSet> SET = [] {
        auto made = std::make_unique<SpriteSet>();
        REQUIRE(made->add_static(NUMBERS_ID, decoded(sprite_record(6, 4, {{1, 1, 4, 3, {1, 2, 3, 4, 5, 6}}}))));
        const std::vector<FrameRecord> steps{
            {0, 0, 1, 1, {1}}, {0, 0, 1, 1, {2}}, {0, 0, 1, 1, {3}}, {0, 0, 1, 1, {4}}};
        REQUIRE(made->add_static(STEPS_ID, decoded(sprite_record(1, 1, steps))));
        REQUIRE(made->add_static(SLOW_ID, decoded(sprite_record(1, 1, steps))));
        REQUIRE(made->add_static(TALL_ID,
                                 decoded(sprite_record(1, 200, {{0, 0, 1, 200, std::vector<std::uint8_t>(200, 5)}}))));
        REQUIRE(made->add_static(EMPTY_ID, decoded(sprite_record(2, 2, {{1, 0, 1, 2, {}}}))));
        REQUIRE(made->add_static(FRAMELESS_ID, decoded(sprite_record(2, 2, {}))));
        REQUIRE(made->add_static(FLAT_ID, decoded(sprite_record(2, 2, {{0, 1, 2, 1, {}}}))));
        REQUIRE(made->add_device(
            NEGATIVE_DEVICE_ID,
            wh::assets::DeviceSprite{
                .header = 0, .playback = 0, .width = 1, .height = 1, .frame_count = -2, .frames = {}}));
        wh::assets::DeviceSprite device{
            .header = 0, .playback = 0, .width = 4, .height = 2, .frame_count = 3, .frames = {}};
        device.frames.push_back({.left = 0, .top = 0, .right = 2, .bottom = 1, .pixels = {3, 0}});
        device.frames.push_back({.left = 1, .top = 1, .right = 2, .bottom = 2, .pixels = {9}});
        REQUIRE(made->add_device(DEVICE_ID, device));
        wh::assets::DeviceSprite blank{
            .header = 0, .playback = 0, .width = 2, .height = 2, .frame_count = 1, .frames = {}};
        blank.frames.push_back({.left = 1, .top = 0, .right = 1, .bottom = 2, .pixels = {}});
        REQUIRE(made->add_device(BLANK_DEVICE_ID, blank));
        return made;
    }();
    return *SET;
}

const ImageSet& images() {
    static const ImageSet SET{{ImageId{5}, {.width = 4, .height = 2, .stride = 4, .pixels = {1, 0, 2, 3, 4, 5, 0, 6}}}};
    return SET;
}

std::unique_ptr<Backend> backend(std::int32_t width = 10, std::int32_t height = 8) {
    return std::make_unique<Backend>(width, height, sprites(), images());
}

driver::DrawSprite sprite_at(std::int32_t x, std::int32_t y, std::uint32_t handle, std::int32_t phase = 0) {
    return {.x = Fixed::from_int(x), .y = Fixed::from_int(y), .sprite = handle, .phase = phase};
}

std::vector<std::string> drawn(Backend& target, const driver::Call& call) {
    REQUIRE(target.draw(call).has_value());
    return picture(target.surface());
}

}  // namespace

TEST_CASE("a sprite's frame is placed inside the sprite centred on the call", "[sprites]") {
    const auto target = backend();
    target->set_view_centre(Fixed::from_int(1), Fixed::from_int(0));
    CHECK(drawn(*target, sprite_at(4, 4, NUMBERS_ID)) ==
          std::vector<std::string>{"..........", "..........", "..........", "...123....", "...456....", "..........",
                                   "..........", ".........."});
}

TEST_CASE("the mirror flags turn the frame inside the sprite", "[sprites]") {
    const auto mirrored_x = backend();
    CHECK(drawn(*mirrored_x, sprite_at(5, 4, NUMBERS_ID | 0x40000U))[3] == "....321...");
    CHECK(picture(mirrored_x->surface())[4] == "....654...");
    const auto mirrored_both = backend();
    CHECK(drawn(*mirrored_both, sprite_at(5, 4, NUMBERS_ID | 0xC0000U))[3] == "....654...");
    CHECK(picture(mirrored_both->surface())[4] == "....321...");
    const auto mirrored_y = backend();
    CHECK(drawn(*mirrored_y, sprite_at(5, 4, NUMBERS_ID | 0x80000U))[3] == "...456....");
    CHECK(picture(mirrored_y->surface())[4] == "...123....");
}

TEST_CASE("the quarter-turn flag turns the frame by the phase's quarter", "[sprites]") {
    const auto half = backend();
    CHECK(drawn(*half, sprite_at(5, 4, NUMBERS_ID | 0x1000000U, 0))[3] == "....654...");
    CHECK(picture(half->surface())[4] == "....321...");
    const auto right = backend();
    const std::vector<std::string> turned = drawn(*right, sprite_at(5, 4, NUMBERS_ID | 0x1000000U, 0x4000));
    CHECK(turned[2] == "....41....");
    CHECK(turned[3] == "....52....");
    CHECK(turned[4] == "....63....");
    const auto left = backend();
    const std::vector<std::string> other = drawn(*left, sprite_at(5, 4, NUMBERS_ID | 0x1000000U, 0xC000));
    CHECK(other[3] == "....36....");
    CHECK(other[4] == "....25....");
    CHECK(other[5] == "....14....");
    const auto none = backend();
    CHECK(drawn(*none, sprite_at(5, 4, NUMBERS_ID | 0x1000000U, 0x8000))[3] == "...123....");
    // A negative quarter turns nothing.
    const auto negative = backend();
    CHECK(drawn(*negative, sprite_at(5, 4, NUMBERS_ID | 0x1000000U, -0x3000))[3] == "...123....");
}

TEST_CASE("the quarter turns with mirrors place the turned frame", "[sprites]") {
    for (const std::uint32_t flags : {0x40000U, 0x80000U, 0xC0000U}) {
        for (const std::int32_t phase : {0, 0x4000, 0xC000}) {
            const auto target = backend();
            REQUIRE(target->draw(sprite_at(5, 4, NUMBERS_ID | 0x1000000U | flags, phase)).has_value());
            std::int32_t lit = 0;

            for (const std::string& row : picture(target->surface())) {
                lit += static_cast<std::int32_t>(std::ranges::count_if(row, [](char pixel) { return pixel != '.'; }));
            }

            CHECK(lit == 6);
        }
    }

    const auto anti = backend();
    const std::vector<std::string> turned = drawn(*anti, sprite_at(5, 4, NUMBERS_ID | 0x1000000U | 0x40000U, 0xC000));
    CHECK(turned[3] == "....63....");
    CHECK(turned[4] == "....52....");
    CHECK(turned[5] == "....41....");
    const auto transposed = backend();
    const std::vector<std::string> flipped =
        drawn(*transposed, sprite_at(5, 4, NUMBERS_ID | 0x1000000U | 0x80000U, 0xC000));
    CHECK(flipped[2] == "....14....");
    CHECK(flipped[3] == "....25....");
    CHECK(flipped[4] == "....36....");
}

TEST_CASE("the phase picks the frame, reversed and bounced by the flags", "[sprites]") {
    const auto frame_shown = [](std::uint32_t handle, std::int32_t phase) {
        const auto target = backend(2, 2);
        REQUIRE(target->draw(sprite_at(0, 0, handle, phase)).has_value());
        return static_cast<int>(target->surface().at(0, 0));
    };
    CHECK(frame_shown(STEPS_ID, 0x4000) == 2);
    CHECK(frame_shown(STEPS_ID | 0x800000U, 0x4000) == 4);
    // Sprites 469 to 471 reverse at 4/9 of the speed: 0xC000 * 8 / 18.
    CHECK(frame_shown(SLOW_ID | 0x800000U, 0x4000) == 2);
    CHECK(frame_shown(SLOW_ID, 0x4000) == 2);
    CHECK(frame_shown(STEPS_ID | 0x2000000U, 0x10000) == 1);
    CHECK(frame_shown(STEPS_ID | 0x2000000U, 0x8000) == 2);
    // Folded into 0x507, whose bit 0x400 moves to 0x8000: 0x8107.
    CHECK(frame_shown(STEPS_ID | 0x2000000U, 0x640) == 3);
}

TEST_CASE("a masked sprite is recoloured through the mask row", "[sprites]") {
    const auto target = backend();
    wh::renderer::BlendTable gamma{};

    for (std::size_t source = 1; source < 256; ++source) {
        gamma[(3U << 8U) + source] = static_cast<std::uint8_t>(source + 20);
    }

    target->set_blend_tables(gamma, wh::renderer::BlendTable{}, 3);
    REQUIRE(target->draw(sprite_at(5, 4, NUMBERS_ID | 0x400000U)).has_value());
    CHECK(target->surface().at(3, 3) == 21);
    CHECK(target->surface().at(5, 4) == 26);
    // Taller than the 128-row mask buffer, and tiled: its rows 130 on lie
    // past the buffer.
    CHECK(target->draw(sprite_at(5, -30, TALL_ID | 0x400000U | 0x10000U)) ==
          std::unexpected(RasterError::BLIT_SOURCE_OUTSIDE));
}

TEST_CASE("the blend flags draw through the blend tables", "[sprites]") {
    wh::renderer::BlendTable gamma{};
    wh::renderer::BlendTable linear{};

    for (std::size_t source = 0; source < 256; ++source) {
        gamma[source] = static_cast<std::uint8_t>(source + 100);
        linear[source] = static_cast<std::uint8_t>(source + 200);
    }

    const auto target = backend();
    target->set_blend_tables(gamma, linear, 0);
    REQUIRE(target->draw(sprite_at(5, 4, NUMBERS_ID | 0x200000U)).has_value());
    CHECK(target->surface().at(3, 3) == 101);
    REQUIRE(target->draw(sprite_at(5, 6, NUMBERS_ID | 0x4000000U)).has_value());
    CHECK(target->surface().at(3, 5) == 201);
}

TEST_CASE("a dithered sprite draws one checkerboard half, shifted by the frame toggle", "[sprites]") {
    const auto even = backend();
    CHECK(drawn(*even, sprite_at(5, 4, NUMBERS_ID | 0x8000000U))[3] == "....2.....");
    CHECK(picture(even->surface())[4] == "...4.6....");
    const auto odd = backend();
    CHECK(drawn(*odd, sprite_at(5, 4, NUMBERS_ID | 0x10000000U))[3] == "...1.3....");
    const auto toggled = backend();
    toggled->set_frame_toggle(1);
    CHECK(drawn(*toggled, sprite_at(5, 4, NUMBERS_ID | 0x8000000U))[3] == "...1.3....");
}

TEST_CASE("a tiled sprite repeats across the clip rectangle", "[sprites]") {
    const auto target = backend();
    CHECK(drawn(*target, sprite_at(5, 4, NUMBERS_ID | 0x10000U))[3] == "1231231231");
    CHECK(picture(target->surface())[4] == "4564564564");
    const auto left_of_clip = backend();
    left_of_clip->set_clip_rect(Fixed::from_int(5), Fixed{}, Fixed::from_int(10), Fixed::from_int(8));
    CHECK(drawn(*left_of_clip, sprite_at(5, 4, NUMBERS_ID | 0x10000U))[3] == ".....31231");
}

TEST_CASE("sprites with nothing to draw draw nothing, missing ones fail", "[sprites]") {
    const auto target = backend();
    const std::vector<std::string> clear(8, "..........");
    CHECK(drawn(*target, sprite_at(5, 4, 0)) == clear);
    CHECK(drawn(*target, sprite_at(5, 4, 1)) == clear);
    CHECK(drawn(*target, sprite_at(5, 4, EMPTY_ID)) == clear);
    CHECK(drawn(*target, sprite_at(5, 4, FLAT_ID)) == clear);
    CHECK(target->draw(sprite_at(5, 4, NEGATIVE_DEVICE_ID, 0x8000)) ==
          std::unexpected(RasterError::SPRITE_FRAME_MISSING));
    CHECK(target->draw(sprite_at(5, 4, FRAMELESS_ID)) == std::unexpected(RasterError::SPRITE_FRAME_MISSING));
    CHECK(target->draw(sprite_at(5, 4, 0x400)) == std::unexpected(RasterError::SPRITE_ID_OUT_OF_RANGE));
}

TEST_CASE("a device sprite is keyed on index 0 and picks its frame by phase", "[sprites]") {
    const auto target = backend();
    CHECK(drawn(*target, sprite_at(5, 4, DEVICE_ID))[3] == "...3......");
    CHECK(drawn(*target, sprite_at(5, 4, DEVICE_ID, 0x8000))[4] == "....9.....");
    // Three frames counted, two there: the third is missing.
    CHECK(target->draw(sprite_at(5, 4, DEVICE_ID, 0xFFFF)) == std::unexpected(RasterError::SPRITE_FRAME_MISSING));
    // Clipped on every side, or wholly outside.
    const auto clipped = backend();
    clipped->set_clip_rect(Fixed::from_int(4), Fixed::from_int(3), Fixed::from_int(5), Fixed::from_int(4));
    CHECK(drawn(*clipped, sprite_at(5, 4, DEVICE_ID)) == std::vector<std::string>(8, ".........."));
    CHECK(drawn(*clipped, sprite_at(0, 0, DEVICE_ID)) == std::vector<std::string>(8, ".........."));
    CHECK(drawn(*clipped, sprite_at(6, 4, DEVICE_ID))[3] == "....3.....");
    CHECK(drawn(*clipped, sprite_at(6, 9, DEVICE_ID))[3] == "....3.....");
    CHECK(drawn(*clipped, sprite_at(6, -9, DEVICE_ID))[3] == "....3.....");
}

TEST_CASE("a device sprite's phase wraps, clamps and runs back and forth by its playback", "[sprites]") {
    auto set = std::make_unique<SpriteSet>();

    for (const std::uint16_t playback : {std::uint16_t{0}, std::uint16_t{1}, std::uint16_t{2}}) {
        wh::assets::DeviceSprite sprite{
            .header = 0, .playback = playback, .width = 1, .height = 1, .frame_count = 2, .frames = {}};
        sprite.frames.push_back({.left = 0, .top = 0, .right = 1, .bottom = 1, .pixels = {1}});
        sprite.frames.push_back({.left = 0, .top = 0, .right = 1, .bottom = 1, .pixels = {2}});
        REQUIRE(set->add_device(100U + playback, sprite));
    }

    const ImageSet no_images;
    const auto shown = [&](std::uint32_t id, std::int32_t phase) {
        Backend target(1, 1, *set, no_images);
        REQUIRE(target.draw(sprite_at(0, 0, id, phase)).has_value());
        return static_cast<int>(target.surface().at(0, 0));
    };
    CHECK(shown(100, 0x18000) == 2);  // clamped to the last
    CHECK(shown(100, -5) == 1);
    CHECK(shown(101, 0x18000) == 2);  // wrapped to 0x8000
    CHECK(shown(102, 0x4000) == 1);   // 3 * 0x4000 >> 16 = 0
    CHECK(shown(102, 0xC000) == 2);   // 3 * 0xC000 >> 16 = 2, back to 2 * 2 - 2 - 1 = 1
    CHECK(shown(102, 0x8000) == 2);
}

TEST_CASE("a tiled device sprite repeats, and one with no width never ends", "[sprites]") {
    const auto target = backend();
    CHECK(drawn(*target, sprite_at(5, 4, DEVICE_ID | 0x10000U))[3] == ".3.3.3.3.3");
    CHECK(target->draw(sprite_at(5, 4, BLANK_DEVICE_ID | 0x10000U)) == std::unexpected(RasterError::TILE_RUNAWAY));
    // Already at the clip's left edge: no snapping, but the tiling never ends.
    CHECK(target->draw(sprite_at(0, 4, BLANK_DEVICE_ID | 0x10000U)) == std::unexpected(RasterError::TILE_RUNAWAY));
    const auto narrow = backend();
    narrow->set_clip_rect(Fixed{}, Fixed{}, Fixed{}, Fixed::from_int(8));
    CHECK(narrow->draw(sprite_at(0, 4, BLANK_DEVICE_ID | 0x10000U)).has_value());
    CHECK(drawn(*narrow, sprite_at(0, 4, BLANK_DEVICE_ID)) == std::vector<std::string>(8, ".........."));
    // A frame with no width inside the clip rectangle draws no column.
    const auto wide = backend();
    CHECK(drawn(*wide, sprite_at(5, 4, BLANK_DEVICE_ID)) == std::vector<std::string>(8, ".........."));
}

TEST_CASE("a picture is centred on its source rectangle and keyed unless copied", "[sprites]") {
    const auto target = backend();
    target->set_view_centre(Fixed::from_int(1), Fixed{});
    const driver::DrawImage keyed{.x = Fixed::from_int(3),
                                  .y = Fixed::from_int(3),
                                  .image = ImageId{5},
                                  .source_left = 0,
                                  .source_top = 0,
                                  .source_right = 4,
                                  .source_bottom = 2,
                                  .blit_flags = 0};
    CHECK(drawn(*target, keyed)[2] == "..1.23....");
    CHECK(picture(target->surface())[3] == "..45.6....");
    driver::DrawImage copied = keyed;
    copied.blit_flags = 0x100000;
    copied.source_left = 1;
    copied.y = Fixed::from_int(6);
    CHECK(drawn(*target, copied)[5] == "....23....");
    CHECK(picture(target->surface())[6] == "...5.6....");
}

TEST_CASE("a picture blends, dithers, and fails past its rows or when unknown", "[sprites]") {
    wh::renderer::BlendTable gamma{};
    wh::renderer::BlendTable linear{};

    for (std::size_t source = 0; source < 256; ++source) {
        gamma[source] = static_cast<std::uint8_t>(source + 100);
        linear[source] = static_cast<std::uint8_t>(source + 200);
    }

    driver::DrawImage image{.x = Fixed::from_int(4),
                            .y = Fixed::from_int(4),
                            .image = ImageId{5},
                            .source_left = 0,
                            .source_top = 0,
                            .source_right = 4,
                            .source_bottom = 2,
                            .blit_flags = 0x200000};
    const auto target = backend();
    target->set_blend_tables(gamma, linear, 0);
    REQUIRE(target->draw(image).has_value());
    CHECK(target->surface().at(2, 3) == 101);
    image.blit_flags = 0x4000000;
    image.y = Fixed::from_int(7);
    REQUIRE(target->draw(image).has_value());
    CHECK(target->surface().at(2, 6) == 201);
    const auto dithered = backend();
    image.blit_flags = 0x10000000;
    image.y = Fixed::from_int(4);
    CHECK(drawn(*dithered, image)[3] == ".....3....");
    image.blit_flags = 0x8000000;
    CHECK(drawn(*dithered, image)[3] == "..1.23....");

    // An inverted source rectangle has nothing to draw, blitted or dithered.
    for (const std::uint32_t flags : {0U, 0x8000000U}) {
        const auto untouched = backend();
        driver::DrawImage inverted = image;
        inverted.blit_flags = flags;
        inverted.source_right = -1;
        CHECK(drawn(*untouched, inverted) == std::vector<std::string>(8, ".........."));
        inverted.source_right = 4;
        inverted.source_bottom = -1;
        CHECK(drawn(*untouched, inverted) == std::vector<std::string>(8, ".........."));
    }

    // Dithering reads inside the picture's own size only.
    const auto inside = backend();
    driver::DrawImage shifted = image;
    shifted.blit_flags = 0x8000000;
    shifted.source_left = -1;
    shifted.source_top = -1;
    shifted.source_right = 5;
    shifted.source_bottom = 3;
    CHECK(drawn(*inside, shifted)[3] == "..1.2.....");
    image.source_right = 6;
    image.blit_flags = 0;
    CHECK(target->draw(image) == std::unexpected(RasterError::BLIT_SOURCE_OUTSIDE));
    image.image = ImageId{6};
    CHECK(target->draw(image) == std::unexpected(RasterError::UNKNOWN_IMAGE));
}

TEST_CASE("a sprite set refuses numbers outside 1..0x3FF and numbers taken", "[sprites]") {
    SpriteSet set;
    const wh::assets::DeviceSprite device{};
    CHECK(set.add_device(0, device) == std::unexpected(wh::renderer::SpriteSetError::ID_OUT_OF_RANGE));
    CHECK(set.add_device(0x400, device) == std::unexpected(wh::renderer::SpriteSetError::ID_OUT_OF_RANGE));
    REQUIRE(set.add_device(5, device));
    CHECK(set.add_device(5, device) == std::unexpected(wh::renderer::SpriteSetError::ALREADY_REGISTERED));
    CHECK(set.add_static(5, decoded(sprite_record(1, 1, {{0, 0, 1, 1, {1}}}))) ==
          std::unexpected(wh::renderer::SpriteSetError::ALREADY_REGISTERED));
    REQUIRE(set.add_static(6, decoded(sprite_record(1, 1, {{0, 0, 1, 1, {1}}}))));
    CHECK(set.add_device(6, device) == std::unexpected(wh::renderer::SpriteSetError::ALREADY_REGISTERED));
    CHECK(set.kind(0x500) == wh::renderer::SpriteKind::NONE);
    CHECK(set.kind(7) == wh::renderer::SpriteKind::NONE);
    CHECK(set.kind(5) == wh::renderer::SpriteKind::DEVICE);
    CHECK(set.kind(6) == wh::renderer::SpriteKind::STATIC);
    // A frame whose pixels lie past the record does not decode.
    CHECK_FALSE(StaticSprite::decode(read_test_sprite(sprite_record(1, 1, {{0, 0, 1, 1, {1}}}, 0, 0x1000)),
                                     wh::assets::FrameRounding::TRUNCATE));
}
