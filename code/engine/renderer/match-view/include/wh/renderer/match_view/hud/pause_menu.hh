// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's Escape menu: what the engine draws and reads while
// its menu is open (which wh::match_engine::Engine keeps). Escape opens a
// picture at the screen's left: the rounds a team needs and each team's wins,
// then "Minimise Game", "Force Sudden Death" and "Draw This Round" where the
// match offers them, "Quit The Game" and a volume slider. The pointer picks a
// choice; every choice but minimising asks to be confirmed in a second picture
// that drops in below the first. Both slide in and out and are drawn over the
// frame with the pointer.
//
// The menu decides nothing about the match: the front end asks the engine
// to confirm, to force sudden death, to draw or to quit as a press answers.
#pragma once

#include <wh/ids/sound_ids.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/hud/board_text.hh>
#include <wh/renderer/match_view/hud/menu_view.hh>
#include <wh/renderer/match_view/hud/phone.hh>
#include <wh/renderer/match_view/text/font_driver.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/resolve/driver_call.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::renderer::match_view {

// The two pictures, the menu's and the confirmation's.
inline constexpr std::int32_t PAUSE_MENU_WIDTH = 340;
inline constexpr std::int32_t PAUSE_MENU_HEIGHT = 256;
inline constexpr std::int32_t CONFIRMATION_WIDTH = 192;
inline constexpr std::int32_t CONFIRMATION_HEIGHT = 48;

// The menu's choices.
enum class MenuChoice : std::int32_t {
    SUDDEN_DEATH = 0,
    DRAW = 1,
    QUIT = 2,
    MINIMISE = 3,
    VOLUME = 4,  // the slider
};

// The confirmation's.
enum class ConfirmChoice : std::int32_t {
    YES = 0,
    NO = 1,
};

// Which picture takes the pointer.
enum class MenuOpen : std::uint8_t {
    NONE,          // 0
    MENU,          // 1
    CONFIRMATION,  // 2
};

// The sounds a press plays (on the screen at the menu's volume, priority 8): a
// choice taken (0x20077), or none under the pointer (0x20078). Both carry
// WA.exe's full-volume flag (bit 17): the master volume the slider sets is not
// applied to them again.
inline constexpr ids::EffectSample MENU_TAKEN_SOUND = ids::EffectSample::CURSOR_SELECT;
inline constexpr ids::EffectSample MENU_REFUSED_SOUND = ids::EffectSample::WARNING_BEEP;
inline constexpr std::int32_t MENU_SOUND_PRIORITY = 8;

// The UI palette indices the menu draws in.
struct PauseMenuColours {
    std::int32_t backdrop = 0;
    std::int32_t lines = 0;         // the menu's lines and the slider's bar
    std::int32_t confirm_lines = 0;
    std::int32_t pointed = 0;       // the frame of the choice under the pointer
};

// A team on the menu: its roster record's name, the colour its text takes
// (the record's colour, plus 9 for the font), the rounds its alliance won and
// its living worms' health (none once it is out).
struct PauseMenuTeam {
    std::string name{};
    std::int32_t colour = 0;
    std::int32_t wins = 0;
    std::int32_t health = 0;
};

// The menu's words in the match's language.
struct PauseMenuWords {
    std::string rounds_to_win{};  // GAME_ROUNDS_TO_WIN (1723) with the scheme's rounds to win
    std::string minimise{};       // GAME_MINIMISE_GAME (1724)
    std::string volume{};         // GAME_VOLUME (1725)
    std::string sudden_death{};   // GAME_SUDDEN_DEATH (1726)
    std::string draw{};           // GAME_DRAW_ROUND (1727)
    std::string quit{};           // GAME_QUIT_GAME (1728)
    std::string confirm{};        // GAME_CONFIRM (1729)
    std::string yes{};            // GAME_YES (1730)
    std::string no{};             // GAME_NO (1731)
};

// The words in `language`, the title with the rounds a team needs (%u).
[[nodiscard]] PauseMenuWords pause_menu_words(const BoardLanguage& language, std::int32_t rounds_to_win);

struct PauseMenuScene {
    // The title and the teams' wins, unless the settings leave them out
    bool wins_shown = true;
    // The teams that are not passive (the roster's passive flag), in roster
    // order.
    std::span<const PauseMenuTeam> teams{};
    // What the engine offers besides quitting (wh::match_engine::MenuChoices).
    bool sudden_death = false;
    bool draw = false;
};

// What a press in the menu did.
struct MenuPress {
    enum class Kind : std::uint8_t {
        NONE,
        VOLUME,    // the slider moved the volume
        REFUSED,   // nothing under the pointer
        ASKED,     // a choice to confirm: the confirmation is open
        MINIMISE,  // the window is to be minimised
        BACK,      // "No": back to the menu
        CHOSEN,    // "Yes" to `choice`
    };
    Kind kind = Kind::NONE;
    MenuChoice choice = MenuChoice::SUDDEN_DEATH;
    // The pointer's two buttons are to be consumed.
    bool consume = false;
    std::optional<ids::EffectSample> sound{};

    friend bool operator==(const MenuPress&, const MenuPress&) = default;
};

// The non-passive teams of the roster, with their living worms' health from the
// match's team records: none while the settings hold no teams.
[[nodiscard]] std::vector<PauseMenuTeam> pause_menu_teams(const sim::MatchState& match,
                                                          const sim::SettingsBlock& settings);

// The volume the menu starts at, 16.16, from the settings' percentage
[[nodiscard]] std::int32_t menu_volume(std::int32_t percent);

class PauseMenu {
public:
    PauseMenu(const PauseMenuColours& colours, std::int32_t volume);

    // The menu's picture drawn and its choices laid out, the pointer kept where
    // it was.
    void open(const PauseMenuScene& scene, const PauseMenuWords& words, FontTextDriver& fonts);
    // The menu's pointer part, once a displayed frame while the menu takes the
    // pointer: the motion read since the last frame and whether the primary
    // button is down and unconsumed.
    MenuPress press_menu(std::int32_t dx, std::int32_t dy, bool primary, const PauseMenuWords& words,
                         FontTextDriver& fonts);
    // The buttons are consumed whatever happens.
    MenuPress press_confirmation(std::int32_t dx, std::int32_t dy, bool primary);

    // The slides: the menu toward 1.0 while either is open, by the frame's
    // speed factor (3.75 a second, the engine clock's frame speed) at least;
    // the confirmation while it is open, by the slides' least step. `snap` (the
    // frontend's snapping slides) jumps.
    void slide(MenuOpen open, std::int32_t speed, const EngineSlew& slew, bool snap);

    // The volume heard is the slider's again, each engine frame.
    void hear_volume() { heard_volume_ = volume_; }

    [[nodiscard]] std::int32_t volume() const { return volume_; }

    // The volume a front end's own menu sets, as the slider's press sets it:
    // the slider's and the one heard at once, held to 0..1.0.
    void set_volume(std::int32_t volume);

    [[nodiscard]] std::int32_t heard_volume() const { return heard_volume_; }

    // Each picture drawn again where the pointer changed it, then the
    // confirmation and the menu where they have slid to, with the pointer
    // (sprite 32) over the one open. The display's view is `view_width` wide.
    [[nodiscard]] std::vector<renderer::driver::Call> draw(MenuOpen open, std::int32_t view_width, TextDriver& text,
                                                           renderer::ImageId menu_image,
                                                           renderer::ImageId confirmation_image);

    [[nodiscard]] const renderer::IndexedSurface& menu_picture() const { return menu_picture_; }

    [[nodiscard]] const renderer::IndexedSurface& confirmation_picture() const { return confirmation_picture_; }

    [[nodiscard]] const MenuView& menu_view() const { return menu_view_; }

    [[nodiscard]] const MenuView& confirmation_view() const { return confirmation_view_; }

    [[nodiscard]] std::int32_t menu_slide() const { return menu_slide_; }

    [[nodiscard]] std::int32_t confirmation_slide() const { return confirmation_slide_; }

private:
    void ask(const PauseMenuWords& words, FontTextDriver& fonts);

    PauseMenuColours colours_;
    renderer::IndexedSurface menu_picture_;
    renderer::IndexedSurface confirmation_picture_;
    MenuView menu_view_;
    MenuView confirmation_view_;
    std::int32_t volume_ = 0;
    std::int32_t heard_volume_ = 0;
    std::int32_t menu_slide_ = 0;
    std::int32_t confirmation_slide_ = 0;
    // The pictures' parts shown.
    std::int32_t menu_width_ = 0;
    std::int32_t menu_height_ = 0;
    std::int32_t confirmation_width_ = 0;
    std::int32_t confirmation_height_ = 0;
};

}  // namespace wh::renderer::match_view
