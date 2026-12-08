// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/art/hud_art.hh>

#include <art/archive_picture.hh>

#include <algorithm>
#include <format>

namespace wh::renderer {

namespace {

using ids::Weapon;

// The weapon icons by weapon, in the game's order.
constexpr std::array<WeaponIcon, 68> ICONS{{
    {Weapon::MAD_COW, "cow"},
    {Weapon::HOMING_PIGEON, "pigeon"},
    {Weapon::SUPER_BANANA, "sbanana"},
    {Weapon::AIR_STRIKE, "airstrke"},
    {Weapon::MINE_STRIKE, "minestrk"},
    {Weapon::BANANA_BOMB, "banana"},
    {Weapon::DRAGON_BALL, "dragball"},
    {Weapon::MINE, "mine"},
    {Weapon::MINIGUN, "minigun"},
    {Weapon::SHEEP_STRIKE, "shpstrke"},
    {Weapon::MB_BOMB, "mbbomb"},
    {Weapon::NUCLEAR_BOMB, "nuke"},
    {Weapon::SALLY_ARMY, "tamborin"},
    {Weapon::GIRDER, "girder"},
    {Weapon::MING_VASE, "mingvase"},
    {Weapon::CARPET_BOMB, "carpet"},
    {Weapon::MAGIC_BULLET, "bullet"},
    {Weapon::HOLY_GRENADE, "hgrenade"},
    {Weapon::DONKEY, "donkey"},
    {Weapon::OLD_WOMAN, "oldwoman"},
    {Weapon::POSTAL_STRIKE, "postal"},
    {Weapon::NAPALM_STRIKE, "firestrk"},
    {Weapon::MORTAR, "mortar"},
    {Weapon::SUPER_SHEEP, "sprsheep"},
    {Weapon::AQUA_SHEEP, "aqua"},
    {Weapon::FLAME_THROWER, "thrower"},
    {Weapon::AXE, "axe"},
    {Weapon::SHEEP_LAUNCHER, "launch"},
    {Weapon::EARTH_QUAKE, "quake"},
    {Weapon::FREEZE, "freeze"},
    {Weapon::SELECT_WORM, "select"},
    {Weapon::BRIDGEKIT, "girders"},
    {Weapon::SCALES, "scales"},
    {Weapon::SKUNK, "skunk"},
    {Weapon::MOLE_BOMB, "mole"},
    {Weapon::SUICIDE_BOMBER, "suicide"},
    {Weapon::JET_PACK, "jetpack"},
    {Weapon::MOLE_SQUADRON, "molestrk"},
    {Weapon::ARMAGEDDON, "armagedn"},
    {Weapon::LONGBOW, "longbow"},
    {Weapon::DYNAMITE, "dynamite"},
    {Weapon::BUNGEE, "bungee"},
    {Weapon::PROD, "prod"},
    {Weapon::PARACHUTE, "parachut"},
    {Weapon::HANDGUN, "handgun"},
    {Weapon::SKIP_GO, "skipgo"},
    {Weapon::SURRENDER, "surender"},
    {Weapon::BASEBALL_BAT, "baseball"},
    {Weapon::BAZOOKA, "bazooka"},
    {Weapon::CLUSTER_BOMB, "cluster"},
    {Weapon::PNEUMATIC_DRILL, "drill"},
    {Weapon::FIRE_PUNCH, "firepnch"},
    {Weapon::GRENADE, "grenade"},
    {Weapon::HOMING_MISSILE, "hmissile"},
    {Weapon::KAMIKAZE, "kamikaze"},
    {Weapon::PETROL_BOMB, "petrolbm"},
    {Weapon::NINJA_ROPE, "rope"},
    {Weapon::SHOTGUN, "shotgun"},
    {Weapon::TELEPORT, "teleport"},
    {Weapon::UZI, "uzi"},
    {Weapon::BLOW_TORCH, "blwtorch"},
    {Weapon::SHEEP, "sheep"},
    {Weapon::CRATESPY, "cratespy"},
    {Weapon::FASTWALK, "speed"},
    {Weapon::LASERSIGHT, "laser"},
    {Weapon::DAMAGEX2, "damagex2"},
    {Weapon::INVISIBILITY, "invisibl"},
    {Weapon::LOWGRAVITY, "gravity"},
}};

// From logic 44 on, grds4.img is cut to its top left 70 by 20.
constexpr std::int32_t GIRDER_CUT_FROM = 44;
constexpr std::size_t GIRDER_CUT = 4;
constexpr std::uint16_t GIRDER_CUT_WIDTH = 70;
constexpr std::uint16_t GIRDER_CUT_HEIGHT = 20;
constexpr std::uint16_t WIND_BAR_WIDTH = 181;
constexpr std::uint16_t WIND_BAR_HEIGHT = 17;
constexpr std::uint8_t BITS = 8;

// A cleared 8-bit picture.
assets::Image blank(std::uint16_t width, std::uint16_t height) {
    assets::Image made;
    made.bits_per_pixel = BITS;
    made.width = width;
    made.height = height;
    made.stride = (static_cast<std::size_t>(width) + 3) & ~std::size_t{3};
    made.pixels.assign((made.stride * height) + assets::IMAGE_SLACK, 0);
    return made;
}

void set_pixel(assets::Image& picture, std::int32_t x, std::int32_t y, std::uint8_t index) {
    picture.pixels[(static_cast<std::size_t>(y) * picture.stride) + static_cast<std::size_t>(x)] = index;
}

// The team file's colour of `index` in its 256-colour palette.
assets::Rgb team_colour(std::span<const std::uint8_t, TEAM_PALETTE_SIZE> palette, std::uint8_t index) {
    const std::size_t at = static_cast<std::size_t>(index) * 3;
    return {palette[at], palette[at + 1], palette[at + 2]};
}

std::uint8_t nearest(const assets::PaletteRegistry& bank, assets::Rgb colour) {
    const auto found = bank.find_nearest(colour);
    return found ? found->index : std::uint8_t{0};
}

}  // namespace

std::span<const WeaponIcon> weapon_icons() { return ICONS; }

PanelArt load_panel_art(const assets::DirArchive& gfx, assets::PaletteRegistry& sprites, std::int32_t logic_version) {
    PanelArt art;

    for (const WeaponIcon& icon : ICONS) {
        WeaponIconPictures& pictures = art.weapons.at(ids::weapon_index(icon.kind));
        pictures.low = load_picture(gfx, std::format("lo\\{}.img", icon.name), sprites);
        pictures.high = load_picture(gfx, std::format("hi\\{}.img", icon.name), sprites);
    }

    art.wind_left = load_picture(gfx, "windl.img", sprites);
    art.wind_right = load_picture(gfx, "windr.img", sprites);
    art.stop_sign = load_picture(gfx, "stopsign.img", sprites);

    for (std::size_t girder = 0; girder < GIRDER_COUNT; ++girder) {
        art.short_girders.at(girder) = load_picture(gfx, std::format("grds{}.img", girder), sprites);
        art.long_girders.at(girder) = load_picture(gfx, std::format("grdl{}.img", girder), sprites);
    }

    if (logic_version >= GIRDER_CUT_FROM) {
        // A picture blit into a cleared 70 by 20.
        assets::Image cut = blank(GIRDER_CUT_WIDTH, GIRDER_CUT_HEIGHT);

        if (const auto& whole = art.short_girders.at(GIRDER_CUT)) {
            const std::int32_t width = std::min<std::int32_t>(GIRDER_CUT_WIDTH, whole->width);
            const std::int32_t height = std::min<std::int32_t>(GIRDER_CUT_HEIGHT, whole->height);
            for (std::int32_t y = 0; y < height; ++y) {
                for (std::int32_t x = 0; x < width; ++x) {
                    set_pixel(cut, x, y, whole->pixel(x, y));
                }
            }
        }

        art.short_girders.at(GIRDER_CUT) = std::move(cut);
    }

    art.wind_bar = blank(WIND_BAR_WIDTH, WIND_BAR_HEIGHT);
    return art;
}

assets::Image team_flag(const TeamPictures& team, const assets::PaletteRegistry& sprites, std::uint8_t border) {
    assets::Image flag = blank(FLAG_WIDTH, FLAG_HEIGHT);

    for (std::int32_t y = 0; y < FLAG_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < FLAG_WIDTH; ++x) {
            set_pixel(flag, x, y, border);
        }
    }

    for (std::int32_t y = 1; y < FLAG_HEIGHT - 1; ++y) {
        for (std::int32_t x = 1; x < FLAG_WIDTH - 1; ++x) {
            const std::uint8_t index =
                team.flag[(static_cast<std::size_t>(y) * FLAG_WIDTH) + static_cast<std::size_t>(x)];
            set_pixel(flag, x, y, nearest(sprites, team_colour(team.flag_palette, index)));
        }
    }

    return flag;
}

std::optional<TeamGrave> team_grave(const TeamPictures& team, const assets::PaletteRegistry& sprites,
                                    const assets::PaletteRegistry& water, std::int32_t water_colour) {
    if (team.standard_grave) {
        return std::nullopt;
    }

    // The game blends towards an unset colour when the water's bank holds
    // no colour there, which fill.img loaded just before never leaves.
    assets::Rgb fill{};

    if (water_colour >= water.first_index() && water_colour <= water.last_index() &&
        water.in_use(static_cast<std::uint8_t>(water_colour))) {
        fill = water.colour(static_cast<std::uint8_t>(water_colour));
    }

    TeamGrave grave{.standing = blank(GRAVE_WIDTH, GRAVE_HEIGHT), .drowned = blank(GRAVE_WIDTH, GRAVE_HEIGHT)};

    for (std::int32_t y = 0; y < GRAVE_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < GRAVE_WIDTH; ++x) {
            const std::uint8_t index =
                team.grave[(static_cast<std::size_t>(y) * GRAVE_WIDTH) + static_cast<std::size_t>(x)];
            if (index == 0) {
                continue;
            }

            const assets::Rgb colour = team_colour(team.grave_palette, index);
            set_pixel(grave.standing, x, y, nearest(sprites, colour));
            const assets::Rgb halfway{static_cast<std::uint8_t>((fill.red + colour.red) / 2),
                                      static_cast<std::uint8_t>((fill.green + colour.green) / 2),
                                      static_cast<std::uint8_t>((fill.blue + colour.blue) / 2)};
            set_pixel(grave.drowned, x, y, nearest(water, halfway));
        }
    }

    return grave;
}

}  // namespace wh::renderer
