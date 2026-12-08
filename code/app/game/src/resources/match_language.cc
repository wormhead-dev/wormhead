// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/match_language.hh>

#include <wh/assets/text/language.hh>
#include <wh/assets/text/language_ids.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/ids/weapon.hh>
#include <wh/renderer/match_view/hud/board_text.hh>
#include <wh/sim/messages/status_line.hh>

#include <spdlog/spdlog.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace wh::game {

namespace {

using S = assets::LanguageString;

// Each weapon kind's short name, in the kinds' order.
constexpr std::array<S, ids::WEAPON_COUNT> WEAPON_KEYS{
    S::ERROR_L,
    S::GAME_BAZOOKA,
    S::GAME_HOMING_MISSILE,
    S::GAME_MORTAR,
    S::GAME_HOMING_PIGEON,
    S::GAME_SHEEP_LAUNCHER,
    S::GAME_GRENADE,
    S::GAME_CLUSTER_BOMB,
    S::GAME_BANANA_BOMB,
    S::GAME_AXE,
    S::GAME_EARTH_QUAKE,
    S::GAME_SHOTGUN,
    S::GAME_HANDGUN,
    S::GAME_UZI,
    S::GAME_MINIGUN,
    S::GAME_LONGBOW,
    S::GAME_FIRE_PUNCH,
    S::GAME_DRAGON_BALL,
    S::GAME_KAMIKAZE,
    S::GAME_SUICIDE_BOMBER,
    S::GAME_PROD,
    S::GAME_DYNAMITE,
    S::GAME_MINE,
    S::GAME_SHEEP,
    S::GAME_SUPER_SHEEP,
    S::GAME_AQUA_SHEEP,
    S::GAME_MOLE_BOMB,
    S::GAME_AIR_STRIKE,
    S::GAME_NAPALM_STRIKE,
    S::GAME_POSTAL_STRIKE,
    S::GAME_MINE_STRIKE,
    S::GAME_MOLE_SQUADRON,
    S::GAME_BLOW_TORCH,
    S::GAME_PNEUMATIC_DRILL,
    S::GAME_GIRDER,
    S::GAME_BASEBALL_BAT,
    S::GAME_BRIDGEKIT,
    S::GAME_NINJA_ROPE,
    S::GAME_BUNGEE,
    S::GAME_PARACHUTE,
    S::GAME_TELEPORT,
    S::GAME_SCALES,
    S::GAME_SUPER_BANANA,
    S::GAME_HOLY_GRENADE,
    S::GAME_FLAME_THROWER,
    S::GAME_SALLY_ARMY,
    S::GAME_MB_BOMB,
    S::GAME_PETROL_BOMB,
    S::GAME_SKUNK,
    S::GAME_MING_VASE,
    S::GAME_SHEEP_STRIKE,
    S::GAME_CARPET_BOMB,
    S::GAME_MAD_COW,
    S::GAME_OLD_WOMAN,
    S::GAME_DONKEY,
    S::GAME_NUCLEAR_BOMB,
    S::GAME_ARMAGEDDON,
    S::GAME_SKIP_GO,
    S::GAME_SURRENDER,
    S::GAME_SELECT_WORM,
    S::GAME_FREEZE,
    S::GAME_MAGIC_BULLET,
    S::GAME_JET_PACK,
    S::GAME_LOWGRAVITY,
    S::GAME_FASTWALK,
    S::GAME_LASERSIGHT,
    S::GAME_INVISIBILITY,
    S::GAME_DAMAGEX2,
    S::GAME_CRATESPY,
    S::GAME_DOUBLE_TIME,
    S::GAME_CRATE_SHOWER,
};

std::array<std::string, 1> language_folders() { return {std::string(assets::LANGUAGE_DATA_FOLDER)}; }

// A file that doesn't read is warned of, with what the match shows instead.
std::optional<assets::LanguageTable> table(std::string_view path, std::span<const std::uint8_t> bytes,
                                           std::string_view instead) {
    auto file = assets::read_language_file(bytes);
    if (!file) {
        spdlog::warn("{} doesn't read, so the match shows {}: {}", path, instead,
                     assets::language_error_text(file.error()));
        return std::nullopt;
    }

    return assets::LanguageTable(std::move(*file));
}

std::optional<assets::LanguageTable> english(const filesystem::GameFolder& folder) {
    const std::string path = assets::base_language_path(language_folders());
    const auto bytes = folder.read(path);
    if (!bytes) {
        return std::nullopt;
    }

    return table(path, *bytes, "its words' keys");
}

std::optional<assets::LanguageTable> chosen(const filesystem::GameFolder& folder, std::string_view language) {
    const auto path = assets::language_file_candidates(language, language_folders()).otherwise;
    if (!path) {
        return std::nullopt;
    }

    const auto bytes = folder.read(*path);
    if (!bytes) {
        spdlog::warn("{} is missing, so the match shows English words", *path);
        return std::nullopt;
    }

    return table(*path, *bytes, "English words");
}

// A short name's long one: GAME_X's is GAME_LONG_X, and a key without one
// keeps its own.
S long_key(S key) {
    constexpr std::string_view GAME = "GAME_";
    const std::string_view name = assets::language_key(key);
    if (!name.starts_with(GAME)) {
        return key;
    }

    return assets::find_language_string("GAME_LONG_" + std::string(name.substr(GAME.size()))).value_or(key);
}

}  // namespace

MatchLanguage::MatchLanguage(const filesystem::GameFolder& folder, std::string_view language,
                             std::int32_t logic_version)
    : english_(english(folder))
    , chosen_(chosen(folder, language))
    , logic_version_(logic_version) {
    const auto word = [this](S key) {
        return assets::apply_conditionals(assets::localized_string(key, current_table(), english_table()),
                                          logic_version_, false);
    };

    ready_label_ = word(S::GAME_SEC);
    util_label_ = word(S::GAME_UTIL);
    short_names_.reserve(WEAPON_KEYS.size());
    long_names_.reserve(WEAPON_KEYS.size());
    for (const S key : WEAPON_KEYS) {
        short_names_.push_back(word(key));
        long_names_.push_back(word(long_key(key)));
    }

    short_views_.assign(short_names_.begin(), short_names_.end());
    long_views_.assign(long_names_.begin(), long_names_.end());
}

std::string MatchLanguage::text(const sim::LineText& keys) {
    return renderer::match_view::board_text(keys, {.current = current_table(),
                                                   .english = english_table(),
                                                   .logic_version = logic_version_,
                                                   .weapon_names = long_views_});
}

renderer::match_view::PauseMenuWords MatchLanguage::pause_menu_words(std::int32_t rounds_to_win) const {
    return renderer::match_view::pause_menu_words({.current = current_table(),
                                                   .english = english_table(),
                                                   .logic_version = logic_version_,
                                                   .weapon_names = long_views_},
                                                  rounds_to_win);
}

}  // namespace wh::game
