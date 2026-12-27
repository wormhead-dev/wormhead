// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/match_setup/scheme_weapons.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

struct UserScheme;

// The scheme bytes a match plays by.
inline constexpr std::size_t MATCH_SCHEME_SIZE = 402;

// The scheme the Match setup page chooses: one of WA's built-in schemes, its
// quick options maybe stepped since, one of the player's own scheme files,
// or a user-defined one once a rule or a weapon was edited.
class MatchScheme {
public:
    // What builtin() is once a rule or a weapon was edited, as WA's game and
    // weapon options leave it: the match reads the scheme's own bytes and no
    // built-in's.
    static constexpr std::int32_t CUSTOM = -1;

    // Intermediate, WA's default scheme (SCHM_DEFAULT), with no bytes until
    // read_builtin gives it the game's.
    MatchScheme() = default;
    // Intermediate, as the game's built-ins `builtins` have it.
    explicit MatchScheme(const assets::BuiltinSchemes& builtins);
    // A scheme as a game's lobby holds it: the built-in `builtin` it starts
    // from, or CUSTOM, its quick options stepped since when `stepped`, its
    // bytes, and any WORMHEAD rules carried beside it.
    MatchScheme(std::int32_t builtin, bool stepped, std::span<const std::uint8_t, MATCH_SCHEME_SIZE> bytes,
                const assets::WormheadRules& wormhead_rules = {});

    // The scheme in the player's file `file` (its name in the game's
    // User\Schemes, less ".wsc"), as WA's scheme box picks one: CUSTOM, and
    // named by the file, with any WORMHEAD rules read from its ".wscx" file.
    [[nodiscard]] static MatchScheme from_file(std::string file, std::span<const std::uint8_t, MATCH_SCHEME_SIZE> bytes,
                                               const assets::WormheadRules& wormhead_rules = {});

    // The built-in scheme's number, 1 to 17, as WA counts them, or CUSTOM.
    [[nodiscard]] std::int32_t builtin() const { return builtin_; }

    // Whether any quick option was stepped since the scheme was picked.
    [[nodiscard]] bool quick_options_stepped() const { return quick_options_stepped_; }

    // The player's file the scheme is, until a step or an edit changes it.
    [[nodiscard]] const std::optional<std::string>& file() const { return file_; }

    // The player's file the scheme box names it by. A quick option stepped
    // after a save of a scheme stepped before keeps it, as WA's box keeps
    // the saved name, though the scheme is no longer the file's.
    [[nodiscard]] const std::optional<std::string>& named_file() const { return named_file_; }

    // Its English name as WA's scheme box shows it: with " *" once a quick
    // option was stepped, named_file()'s name, and "[ User defined ]" for any
    // other CUSTOM one.
    [[nodiscard]] std::string name() const;

    [[nodiscard]] std::span<const std::uint8_t, MATCH_SCHEME_SIZE> bytes() const { return bytes_; }

    // The WORMHEAD rules carried beside the scheme's WA bytes.
    [[nodiscard]] const assets::WormheadRules& wormhead_rules() const { return wormhead_rules_; }

    // Whether any WORMHEAD rule differs from WA's defaults.
    [[nodiscard]] bool has_wormhead_rules() const;

    [[nodiscard]] std::uint8_t quick_option(match_setup::QuickOption option) const;

    // The next of the schemes the page offers up or down, going round: the
    // built-ins, as the game's `builtins` have them, then `files`; its bytes
    // as WA loads it, so the quick options and edits made before go. A file
    // that can't be read is passed over. From a CUSTOM scheme that is no
    // file of `files` up is the first and down the last. The names of the
    // files passed over.
    [[nodiscard]] std::vector<std::string> step(const assets::BuiltinSchemes& builtins, match_setup::StepWay way,
                                                std::span<const UserScheme> files);
    // A built-in whose quick options weren't stepped and that carries no
    // WORMHEAD rules takes its bytes from the game's `builtins`, as a game
    // newly chosen has it; any other scheme stays as it is.
    void read_builtin(const assets::BuiltinSchemes& builtins);
    // A step of a quick option, changed or not, marks the scheme changed as
    // WA's do: the built-in stays, so the match still reads its tables. A
    // file's scheme is no longer the file's, and is "[ User defined ]" if
    // nothing was stepped since it was picked.
    void step_quick_option(match_setup::QuickOption option, match_setup::StepWay way, match_setup::StepEnds ends);
    // A step of one of the scheme's rules, as the game options window steps
    // it (match_setup::step_scheme_rule). It, and each edit of the weapons
    // below, makes the scheme CUSTOM, changed or not, as WA's windows' OK
    // does.
    void step_rule(match_setup::SchemeRule rule, match_setup::StepWay way, match_setup::StepEnds ends);
    // A step of a weapon's value, and the weapon options window's two
    // switches (match_setup/scheme_weapons.hh).
    void step_weapon(assets::SchemeWeapon weapon, match_setup::WeaponValue value, match_setup::StepWay way,
                     match_setup::StepEnds ends);
    void step_super_weapon(assets::SchemeSuperWeapon weapon, match_setup::WeaponValue value, match_setup::StepWay way,
                           match_setup::StepEnds ends);
    void switch_team_weapons();
    void switch_super_weapons();
    // Replaces the scheme's WORMHEAD rules; when they change, makes the
    // scheme CUSTOM and no longer its file's, like editing a rule.
    void set_wormhead_rules(const assets::WormheadRules& rules);

    // The scheme was saved as the player's file `file`, as WA's Save leaves
    // it: CUSTOM, and named by the file, its quick options marked stepped
    // or not as before.
    void saved_as(std::string file);
    // The scheme's file was taken away: it stays, as a CUSTOM one, marked
    // as a quick option's step marks it, as WA's Delete does.
    void file_deleted();

    bool operator==(const MatchScheme&) const = default;

private:
    void load(const assets::BuiltinSchemes& builtins, std::int32_t builtin);
    // An edit makes it CUSTOM, and no longer its file's.
    void make_custom();
    // Marked stepped: named anew the first time.
    void mark_stepped();

    // Intermediate (SCHM_DEFAULT): the one WA uses for a number it doesn't
    // have, and the one the page starts on.
    static constexpr std::int32_t FIRST_BUILTIN = 2;

    std::int32_t builtin_ = FIRST_BUILTIN;
    bool quick_options_stepped_ = false;
    std::optional<std::string> file_;
    std::optional<std::string> named_file_;
    std::array<std::uint8_t, MATCH_SCHEME_SIZE> bytes_{};
    assets::WormheadRules wormhead_rules_{};
};

// A scheme file in the game's User\Schemes, by its name less ".wsc", and the
// scheme in it, or why it can't be read.
struct UserScheme {
    std::string file;
    std::expected<MatchScheme, std::string> scheme;
};

// The built-in schemes the page offers, in the order WA exports them: all
// but Full Wormage, which WA offers once a team has unlocked every option,
// and the ones WA keeps for itself.
[[nodiscard]] std::span<const std::int32_t> offered_builtin_schemes();

}  // namespace wh::game
