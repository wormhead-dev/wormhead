// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/objects/object_view.hh>

#include <algorithm>
#include <array>

namespace wh::renderer::match_view {

namespace {

constexpr std::uint32_t FLAG_BITS = 0xFFFF0000;

// Each picture with an underwater one, and that one.
struct UnderwaterPicture {
    std::uint16_t picture;
    std::uint16_t underwater;
};

constexpr std::array<UnderwaterPicture, 61> UNDERWATER_PICTURES{{
    {14, 0x274},  {15, 0x275},  {16, 0x276},  {17, 0x277},  {18, 0x278},  {19, 0x279},  {45, 0x283},  {46, 0x28C},
    {47, 0x284},  {48, 0x285},  {49, 0x28B},  {50, 0x287},  {51, 0x29D},  {52, 0x288},  {53, 0x289},  {54, 0x28A},
    {55, 0x29E},  {56, 0x2A0},  {57, 0x29F},  {58, 0x2A1},  {59, 0x2A2},  {60, 0x286},  {61, 0x290},  {62, 0x28E},
    {63, 0x28F},  {64, 0x290},  {65, 0x28D},  {66, 0x282},  {71, 0x292},  {72, 0x2AA},  {73, 0x2AB},  {74, 0x2A5},
    {75, 0x2A6},  {76, 0x2A7},  {77, 0x2A8},  {78, 0x2A9},  {82, 0x2AC},  {92, 0x27A},  {93, 0x27A},  {96, 0x27C},
    {97, 0x27D},  {98, 0x27E},  {102, 0x27F}, {103, 0x27C}, {104, 0x27D}, {105, 0x27E}, {110, 0x281}, {111, 0x281},
    {112, 0x281}, {113, 0x281}, {152, 0x28D}, {153, 0x28D}, {156, 0x2A3}, {157, 0x2A4}, {158, 0x297}, {162, 0x294},
    {163, 0x295}, {164, 0x298}, {165, 0x298}, {173, 0x296}, {174, 0x296},
}};

// 175..178 move 490 on.
constexpr std::uint16_t FIRST_MOVED = 175;
constexpr std::uint16_t LAST_MOVED = 178;
constexpr std::uint32_t MOVED_BY = 490;

}  // namespace

std::uint32_t underwater_sprite(std::uint32_t sprite) {
    const std::uint32_t flags = sprite & FLAG_BITS;
    const auto picture = static_cast<std::uint16_t>(sprite);
    const auto found = std::ranges::find(UNDERWATER_PICTURES, picture, &UnderwaterPicture::picture);
    if (found != UNDERWATER_PICTURES.end()) {
        return flags | found->underwater;
    }

    if (picture >= FIRST_MOVED && picture <= LAST_MOVED) {
        return (sprite + MOVED_BY) | flags;
    }

    return sprite;
}

bool labels_shown(const ObjectLabels& labels) {
    constexpr std::int32_t TAGS = 3;
    return labels.tags_left_off < TAGS - (labels.compact_tags ? 1 : 0);
}

ObjectDrawError object_error(TextImageError error) {
    return error == TextImageError::FONT_SLOT_OUT_OF_TABLE ? ObjectDrawError::TEXT_FONT_OUT_OF_TABLE
                                                           : ObjectDrawError::TEXT_NO_FONT;
}

}  // namespace wh::renderer::match_view
