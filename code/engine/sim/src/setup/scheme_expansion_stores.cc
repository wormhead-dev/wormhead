// SPDX-License-Identifier: GPL-3.0-or-later
// The straight runs of the scheme's expansion, in WA.exe's order;
// scheme_expansion_stores.hh says what each store does. Each store's first
// number is the weapon parameter it writes.
#include <setup/scheme_expansion_stores.hh>

#include <wh/sim/state/settings_block.hh>

#include <array>
#include <cstddef>
#include <stdexcept>
#include <tuple>

namespace wh::sim::setup::expansion {

namespace {

// The weapon parameters' count. A store that would end past them is not a
// constant, so a run that holds one fails to build.
constexpr std::size_t PARAMETER_COUNT = std::tuple_size_v<decltype(SettingsBlock::weapon_parameters)>;

consteval Store checked(Store store) {
    if (std::size_t{store.parameter} + std::size_t{store.width} > PARAMETER_COUNT) {
        throw std::out_of_range("a store past the weapon parameters");
    }

    return store;
}

consteval Store constant(std::uint16_t parameter, std::int32_t value) {
    return checked(
        {.parameter = parameter, .width = 1, .source = Source::CONSTANT, .scheme = 0, .tier = Tier::A, .value = value});
}

consteval Store word_constant(std::uint16_t parameter, std::int32_t value) {
    return checked(
        {.parameter = parameter, .width = 2, .source = Source::CONSTANT, .scheme = 0, .tier = Tier::A, .value = value});
}

consteval Store dword_constant(std::uint16_t parameter, std::int32_t value) {
    return checked(
        {.parameter = parameter, .width = 4, .source = Source::CONSTANT, .scheme = 0, .tier = Tier::A, .value = value});
}

consteval Store copy(std::uint16_t parameter, std::uint16_t scheme) {
    return checked(
        {.parameter = parameter, .width = 1, .source = Source::COPY, .scheme = scheme, .tier = Tier::A, .value = 0});
}

consteval Store times_20(std::uint16_t parameter, std::uint16_t scheme) {
    return checked({.parameter = parameter,
                    .width = 1,
                    .source = Source::TIMES_20,
                    .scheme = scheme,
                    .tier = Tier::A,
                    .value = 0});
}

consteval Store scaled(std::uint16_t parameter, Tier tier, std::uint16_t scheme, std::int32_t percent) {
    return checked({.parameter = parameter,
                    .width = 1,
                    .source = Source::SCALED,
                    .scheme = scheme,
                    .tier = tier,
                    .value = percent});
}

consteval Store word_scaled(std::uint16_t parameter, Tier tier, std::uint16_t scheme, std::int32_t percent) {
    return checked({.parameter = parameter,
                    .width = 2,
                    .source = Source::SCALED,
                    .scheme = scheme,
                    .tier = tier,
                    .value = percent});
}

// clang-format off
constexpr std::array OPENING{
    constant(0x001, 1),
    constant(0x002, 1),
    times_20(0x000, 0x27),
    copy(0x003, 0x01),
    scaled(0x004, Tier::A, 0x25, 50),
    scaled(0x005, Tier::A, 0x25, 100),
    constant(0x006, 0),
    constant(0x007, 100),
    times_20(0x008, 0x2B),
    constant(0x009, 1),
    constant(0x00A, 0),
    copy(0x00B, 0x01),
    scaled(0x00C, Tier::A, 0x29, 50),
    scaled(0x00D, Tier::A, 0x29, 100),
    scaled(0x00E, Tier::A, 0x29, 5),
    word_constant(0x010, 500),
    word_constant(0x012, 3500),
    times_20(0x014, 0x2F),
    constant(0x015, 1),
    constant(0x016, 1),
    copy(0x017, 0x01),
    scaled(0x018, Tier::A, 0x2D, 15),
    constant(0x019, 0),
    constant(0x01A, 0),
    constant(0x01B, 0),
    scaled(0x01C, Tier::B, 0x2D, 5),
    word_scaled(0x01E, Tier::A, 0x2D, 20),
    scaled(0x020, Tier::A, 0x2D, 40),
    scaled(0x021, Tier::A, 0x2D, 15),
    times_20(0x022, 0xA7),
    constant(0x023, 1),
    constant(0x024, 0),
    copy(0x025, 0x01),
    scaled(0x026, Tier::A, 0xA5, 75),
    scaled(0x027, Tier::A, 0xA5, 100),
    scaled(0x028, Tier::A, 0xA5, 25),
    word_constant(0x02A, 505),
    word_constant(0x02C, 4540),
    times_20(0x02E, 0x33),
    constant(0x02F, 3),
    constant(0x030, 1),
    copy(0x031, 0x01),
    scaled(0x032, Tier::A, 0x31, 50),
    scaled(0x033, Tier::A, 0x31, 100),
    scaled(0x034, Tier::A, 0x31, 10),
    constant(0x036, 0),
    constant(0x035, 0),
};

constexpr std::array UPGRADED_GRENADE_1{
    constant(0x032, 80),
    constant(0x033, 150),
    constant(0x034, 30),
};

constexpr std::array BEFORE_LOGIC_SPLIT{
    times_20(0x038, 0x37),
    constant(0x039, 3),
    constant(0x03A, 1),
    copy(0x03B, 0x01),
};

constexpr std::array AFTER_LOGIC_SPLIT{
    constant(0x040, 0),
    scaled(0x042, Tier::B, 0x35, 5),
    word_scaled(0x044, Tier::A, 0x35, 30),
    scaled(0x046, Tier::A, 0x35, 45),
};

constexpr std::array AFTER_SECOND_SPLIT{
    constant(0x03F, 0),
};

constexpr std::array UPGRADED_GRENADE_2{
    constant(0x03C, 50),
    constant(0x03D, 150),
    constant(0x03E, 30),
    constant(0x040, 0),
    constant(0x042, 8),
    word_constant(0x044, 50),
    constant(0x046, 30),
    constant(0x047, 50),
};

constexpr std::array BEFORE_UPGRADED_BANANA{
    constant(0x049, 1),
    constant(0x04A, 0),
    times_20(0x048, 0x43),
    copy(0x04B, 0x01),
    scaled(0x04C, Tier::A, 0x41, 75),
    scaled(0x04D, Tier::A, 0x41, 100),
    scaled(0x04E, Tier::A, 0x41, 50),
    constant(0x050, 0),
    scaled(0x052, Tier::B, 0x41, 5),
    word_scaled(0x054, Tier::A, 0x41, 45),
    scaled(0x056, Tier::A, 0x41, 25),
    scaled(0x057, Tier::A, 0x41, 75),
    constant(0x04F, 0),
};

constexpr std::array UPGRADED_BANANA{
    constant(0x04C, 100),
    constant(0x04D, 200),
    constant(0x04E, 50),
    constant(0x052, 8),
    word_constant(0x054, 70),
    constant(0x056, 10),
    constant(0x057, 100),
};

constexpr std::array BEFORE_UPGRADED_SHOTGUN{
    dword_constant(0x058, 0),
    dword_constant(0x05C, 0),
    dword_constant(0x060, 0),
    dword_constant(0x064, 0),
    word_constant(0x068, 0),
    times_20(0x06A, 0x4B),
    constant(0x06B, 1),
    constant(0x06C, 1),
    copy(0x06D, 0x01),
    scaled(0x06E, Tier::A, 0x49, 25),
    scaled(0x06F, Tier::A, 0x49, 100),
    scaled(0x070, Tier::A, 0x49, 5),
    constant(0x071, 1),
    constant(0x072, 0),
};

constexpr std::array UPGRADED_SHOTGUN{
    constant(0x06E, 40),
    constant(0x06F, 150),
    constant(0x070, 15),
    constant(0x071, 2),
    constant(0x072, 0),
};

constexpr std::array BEFORE_DROP_WORD{
    constant(0x074, 1),
    constant(0x075, 1),
    times_20(0x073, 0x47),
    copy(0x076, 0x01),
    scaled(0x077, Tier::A, 0x45, 5),
    scaled(0x078, Tier::A, 0x45, 50),
    scaled(0x079, Tier::A, 0x45, 5),
    constant(0x07A, 6),
    scaled(0x07B, Tier::A, 0x45, 10),
    times_20(0x07C, 0x4F),
    constant(0x07D, 1),
    constant(0x07E, 1),
    copy(0x07F, 0x01),
    scaled(0x080, Tier::A, 0x4D, 5),
    scaled(0x081, Tier::A, 0x4D, 100),
    scaled(0x082, Tier::A, 0x4D, 5),
    constant(0x083, 10),
    scaled(0x084, Tier::A, 0x4D, 15),
    times_20(0x085, 0x53),
    constant(0x086, 1),
    constant(0x087, 0),
    copy(0x088, 0x01),
    scaled(0x089, Tier::A, 0x51, 5),
    scaled(0x08A, Tier::A, 0x51, 100),
    scaled(0x08B, Tier::A, 0x51, 20),
    constant(0x08C, 20),
    scaled(0x08D, Tier::A, 0x51, 25),
    times_20(0x08E, 0x67),
    constant(0x08F, 1),
    constant(0x090, 1),
    copy(0x091, 0x01),
    scaled(0x092, Tier::A, 0x65, 75),
    scaled(0x093, Tier::A, 0x65, 30),
    scaled(0x094, Tier::A, 0x65, 30),
    constant(0x095, 100),
    times_20(0x096, 0x6B),
    constant(0x097, 1),
    constant(0x098, 0),
    copy(0x099, 0x01),
    scaled(0x09A, Tier::A, 0x69, 75),
    scaled(0x09B, Tier::A, 0x69, 60),
    scaled(0x09C, Tier::A, 0x69, 30),
    word_constant(0x09E, 700),
    times_20(0x0A0, 0x6F),
    constant(0x0A1, 1),
    constant(0x0A2, 0),
    copy(0x0A3, 0x01),
    scaled(0x0A4, Tier::A, 0x6D, 100),
    scaled(0x0A5, Tier::A, 0x6D, 30),
    scaled(0x0A6, Tier::A, 0x6D, 30),
    word_constant(0x0A8, 500),
    constant(0x0AA, 30),
    times_20(0x0AC, 0x73),
    constant(0x0AD, 1),
    constant(0x0AE, 0),
    copy(0x0AF, 0x01),
    scaled(0x0B0, Tier::A, 0x71, 30),
    scaled(0x0B1, Tier::A, 0x71, 45),
    constant(0x0B2, 0),
    times_20(0x0B3, 0x97),
    constant(0x0B4, 1),
    constant(0x0B5, 0),
    constant(0x0B6, 5),
    scaled(0x0B7, Tier::A, 0x95, 75),
    scaled(0x0B8, Tier::A, 0x95, 100),
    scaled(0x0B9, Tier::A, 0x95, 50),
    constant(0x0BA, 5),
    times_20(0x0BB, 0x63),
    constant(0x0BC, 1),
    constant(0x0BD, 0),
    constant(0x0BE, 5),
    scaled(0x0BF, Tier::A, 0x61, 50),
    scaled(0x0C0, Tier::A, 0x61, 100),
    scaled(0x0C1, Tier::A, 0x61, 50),
    constant(0x0C2, 4),
    times_20(0x0C3, 0x9B),
    constant(0x0C4, 1),
    constant(0x0C5, 0),
    copy(0x0C6, 0x01),
    scaled(0x0C7, Tier::A, 0x99, 75),
    scaled(0x0C8, Tier::A, 0x99, 100),
    scaled(0x0C9, Tier::A, 0x99, 50),
    constant(0x0CA, 20),
    times_20(0x0CB, 0xBB),
    constant(0x0CC, 1),
    constant(0x0CD, 1),
    copy(0x0CE, 0x01),
    scaled(0x0CF, Tier::A, 0xB9, 75),
    scaled(0x0D0, Tier::A, 0xB9, 100),
    scaled(0x0D1, Tier::A, 0xB9, 50),
    constant(0x0D2, 20),
    times_20(0x0D3, 0x5B),
    constant(0x0D4, 1),
    constant(0x0D5, 0),
    copy(0x0D6, 0x01),
    scaled(0x0D7, Tier::A, 0x59, 30),
    scaled(0x0D8, Tier::A, 0x59, 115),
    scaled(0x0D9, Tier::A, 0x59, 50),
    scaled(0x0DA, Tier::B, 0x59, 5),
    dword_constant(0x0DC, 0),
    dword_constant(0x0E0, 0),
    dword_constant(0x0E4, 0),
    times_20(0x0E8, 0x5F),
    constant(0x0E9, 1),
    constant(0x0EA, 0),
    copy(0x0EB, 0x01),
    scaled(0x0EC, Tier::A, 0x5D, 15),
    scaled(0x0ED, Tier::A, 0x5D, 40),
    constant(0x0EE, 0),
    scaled(0x0EF, Tier::B, 0x5D, 5),
    scaled(0x0F0, Tier::A, 0x5D, 60),
    constant(0x0F1, 125),
    constant(0x0F2, 150),
    times_20(0x0F4, 0x7B),
    constant(0x0F5, 3),
    constant(0x0F6, 1),
    copy(0x0F7, 0x01),
    scaled(0x0F8, Tier::A, 0x79, 30),
    scaled(0x0F9, Tier::A, 0x79, 15),
    scaled(0x0FA, Tier::A, 0x79, 15),
    word_constant(0x0FC, 5000),
    times_20(0x0FE, 0x7F),
    constant(0x0FF, 1),
    constant(0x100, 1),
    constant(0x101, 255),
    scaled(0x102, Tier::A, 0x7D, 30),
    scaled(0x103, Tier::A, 0x7D, 60),
    scaled(0x104, Tier::A, 0x7D, 15),
    word_constant(0x106, 5000),
    times_20(0x108, 0x83),
    constant(0x109, 3),
    constant(0x10A, 0),
    copy(0x10B, 0x01),
};

constexpr std::array BEFORE_STRENGTH_SWITCH{
    times_20(0x10C, 0x9F),
    constant(0x10D, 1),
    constant(0x10E, 0),
    copy(0x10F, 0x01),
    scaled(0x110, Tier::A, 0x9D, 125),
    scaled(0x111, Tier::A, 0x9D, 30),
    times_20(0x112, 0x87),
    constant(0x113, 3),
    constant(0x114, 1),
    constant(0x115, 0),
};

constexpr std::array BEFORE_STRENGTH_CLAMP{
    times_20(0x119, 0x8F),
    constant(0x11A, 1),
    constant(0x11B, 0),
    constant(0x11C, 0),
    times_20(0x11D, 0x8B),
    constant(0x11E, 1),
    constant(0x11F, 0),
    constant(0x120, 0),
    constant(0x121, 100),
    times_20(0x122, 0x93),
    constant(0x123, 1),
    constant(0x124, 0),
    constant(0x125, 255),
    times_20(0x126, 0xAF),
    constant(0x127, 1),
    constant(0x128, 0),
    copy(0x129, 0x01),
};

constexpr std::array BEFORE_UPGRADED_LONGBOW{
    scaled(0x12B, Tier::A, 0xAD, 125),
    scaled(0x12C, Tier::A, 0xAD, 75),
    constant(0x12E, 0),
    constant(0x12D, 3),
    times_20(0x12F, 0x3F),
    constant(0x130, 2),
    constant(0x131, 1),
    copy(0x132, 0x01),
    scaled(0x133, Tier::A, 0x3D, 15),
    scaled(0x134, Tier::A, 0x3D, 75),
    constant(0x135, 0),
    scaled(0x136, Tier::A, 0x3D, 40),
    scaled(0x137, Tier::A, 0x3D, 80),
    scaled(0x138, Tier::A, 0x3D, 100),
    times_20(0x139, 0xAB),
    constant(0x13A, 3),
    constant(0x13B, 0),
    copy(0x13C, 0x01),
    scaled(0x13D, Tier::A, 0xA9, 75),
    scaled(0x13E, Tier::A, 0xA9, 100),
    scaled(0x13F, Tier::A, 0xA9, 50),
    times_20(0x140, 0xB3),
    constant(0x141, 1),
    constant(0x142, 0),
    copy(0x143, 0x01),
    scaled(0x144, Tier::A, 0xB1, 75),
    scaled(0x145, Tier::A, 0xB1, 100),
    scaled(0x146, Tier::A, 0xB1, 50),
    constant(0x147, 5),
    times_20(0x16D, 0x3B),
    constant(0x16E, 1),
    constant(0x16F, 0),
    copy(0x170, 0x01),
    scaled(0x171, Tier::A, 0x39, 30),
    scaled(0x172, Tier::A, 0x39, 100),
    constant(0x173, 0),
    constant(0x174, 10),
    scaled(0x175, Tier::C, 0x39, 5),
    times_20(0x176, 0x57),
    constant(0x177, 1),
    constant(0x178, 1),
    copy(0x179, 0x01),
    scaled(0x17A, Tier::C, 0x55, 15),
};

constexpr std::array UPGRADED_LONGBOW{
    constant(0x17A, 50),
};

constexpr std::array BEFORE_FUSE_MINIMUM{
    times_20(0x17B, 0x77),
    constant(0x17C, 1),
    constant(0x17D, 1),
    copy(0x17E, 0x01),
    scaled(0x17F, Tier::D, 0x75, 50),
    times_20(0x180, 0xA3),
    constant(0x181, 1),
    constant(0x182, 1),
    constant(0x183, 0),
    scaled(0x184, Tier::A, 0xA1, 56),
    times_20(0x185, 0xB7),
    constant(0x186, 1),
    constant(0x187, 0),
    copy(0x188, 0x01),
    scaled(0x189, Tier::A, 0xB5, 75),
    scaled(0x18A, Tier::A, 0xB5, 100),
    constant(0x18B, 0),
    constant(0x18C, 20),
    times_20(0x18D, 0xBF),
    constant(0x18E, 1),
    constant(0x18F, 1),
    constant(0x190, 0),
    scaled(0x191, Tier::A, 0xBD, 30),
    word_scaled(0x192, Tier::A, 0xBD, 100),
    constant(0x194, 10),
    constant(0x195, 1),
    constant(0x196, 0),
    constant(0x197, 0),
    constant(0x148, 20),
    constant(0x149, 1),
    constant(0x14A, 0),
    constant(0x14B, 0),
    constant(0x14C, 10),
    constant(0x14D, 1),
    constant(0x14E, 0),
    constant(0x14F, 0),
    constant(0x150, 15),
    constant(0x151, 1),
    constant(0x152, 0),
    constant(0x153, 0),
    constant(0x154, 5),
    constant(0x155, 1),
    constant(0x156, 0),
    constant(0x157, 0),
    constant(0x158, 10),
    constant(0x159, 1),
    constant(0x15A, 0),
    constant(0x15B, 0),
    constant(0x15C, 15),
    constant(0x15D, 1),
    constant(0x15E, 0),
    constant(0x15F, 0),
    constant(0x160, 10),
    constant(0x161, 1),
    constant(0x162, 0),
    constant(0x163, 0),
};

constexpr std::array CLOSING{
    constant(0x165, 15),
    constant(0x166, 1),
    constant(0x167, 0),
    constant(0x168, 0),
    constant(0x169, 5),
    constant(0x16A, 1),
    constant(0x16B, 0),
    constant(0x16C, 0),
};
// clang-format on

}  // namespace

const Runs& runs() {
    static const Runs ALL{
        .opening = OPENING,
        .upgraded_grenade_1 = UPGRADED_GRENADE_1,
        .before_logic_split = BEFORE_LOGIC_SPLIT,
        .after_logic_split = AFTER_LOGIC_SPLIT,
        .after_second_split = AFTER_SECOND_SPLIT,
        .upgraded_grenade_2 = UPGRADED_GRENADE_2,
        .before_upgraded_banana = BEFORE_UPGRADED_BANANA,
        .upgraded_banana = UPGRADED_BANANA,
        .before_upgraded_shotgun = BEFORE_UPGRADED_SHOTGUN,
        .upgraded_shotgun = UPGRADED_SHOTGUN,
        .before_drop_word = BEFORE_DROP_WORD,
        .before_strength_switch = BEFORE_STRENGTH_SWITCH,
        .before_strength_clamp = BEFORE_STRENGTH_CLAMP,
        .before_upgraded_longbow = BEFORE_UPGRADED_LONGBOW,
        .upgraded_longbow = UPGRADED_LONGBOW,
        .before_fuse_minimum = BEFORE_FUSE_MINIMUM,
        .closing = CLOSING,
    };
    return ALL;
}

}  // namespace wh::sim::setup::expansion
