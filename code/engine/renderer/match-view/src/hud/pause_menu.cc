// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/pause_menu.hh>

#include <wh/assets/text/language_ids.hh>
#include <wh/ids/sprite_ids.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/clipped.hh>

#include <algorithm>
#include <cstddef>
#include <format>
#include <string_view>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t TITLE_TOP = 2;          // the title's row, and the first row without one
constexpr std::int32_t BELOW_TITLE = 3;        // the title's two lines, under its text
constexpr std::int32_t CHOICES_GAP = 2;        // the rows between the lines and the first choice
constexpr std::int32_t CONFIRM_GAP = 3;
constexpr std::int32_t LINE_GAP = 1;           // between two rows of text
constexpr std::int32_t BELOW_LAST = 3;         // the bottom border, under the last row of text
constexpr std::int32_t TEAM_FONT_BASE = 9;     // a team's text: font 9 plus its colour
constexpr std::int32_t NAME_LEFT_SHIFT = 16;   // the names sit 16 pixels left of the middle
constexpr std::int32_t WINS_RIGHT_INSET = 20;  // the wins' middle, from the right edge
constexpr std::int32_t WINS_WEIGHT = 10000;    // a win outranks any health
constexpr std::int32_t VOLUME_LEFT = 6;
constexpr std::int32_t ANSWER_OFFSET = 32;     // "Yes" and "No" either side of the middle
constexpr std::int32_t SLIDE_MARGIN = 8;       // the pictures' gap from the screen's edge
constexpr std::int32_t PICTURE_RISE = 0x400000;  // 64 pixels up
constexpr std::int32_t MENU_TOP = -PICTURE_RISE;   // the menu's middle, above the view's
constexpr std::int32_t POINTER_HOTSPOT = 10;   // the pointer sprite's offset over its place
constexpr std::int32_t MENU_POINTER_TOP = 54;  // 64 - 10
constexpr std::uint32_t POINTER_SPRITE = std::to_underlying(ids::Sprite::CURSORR);
constexpr std::int32_t POINTER_PHASE = 40960;
constexpr std::uint32_t COPY_BLIT = 0x100000;  // the pictures' index 0 drawn too
constexpr std::int32_t PERCENT = 100;

std::int32_t shifted(std::int32_t value) { return Fixed::from_int(value).raw(); }

// The display driver's text outputs as the menu's building keeps them: each
// measure and each drawing that finds its font writes them, and the rows below
// go down by the last height written.
class Pen {
public:
    Pen(FontTextDriver& fonts, renderer::IndexedSurface& picture) : fonts_(fonts), picture_(picture) {}

    void measure(std::int32_t font, std::string_view text) {
        if (const auto size = measure_text(fonts_, font, text)) {
            width_ = size->width;
            height_ = size->height;
        }
    }

    void write(std::int32_t font, std::int32_t x, std::int32_t y, std::string_view text) {
        if (const auto drawn = fonts_.draw_string(font, picture_, x, y, text)) {
            width_ = drawn->width;
            height_ = drawn->height;
        }
    }

    [[nodiscard]] std::int32_t width() const { return width_; }

    [[nodiscard]] std::int32_t height() const { return height_; }

private:
    FontTextDriver& fonts_;
    renderer::IndexedSurface& picture_;
    std::int32_t width_ = 0;
    std::int32_t height_ = 0;
};

// Two lines across the picture from `row`; the row below them.
std::int32_t double_line(renderer::IndexedSurface& picture, std::int32_t row, std::int32_t colour) {
    renderer::fill_row_clipped(picture, 0, picture.width(), row, colour);
    renderer::fill_row_clipped(picture, 0, picture.width(), row + 1, colour);
    return row + 2;
}

// The border two pixels thick around rows 0 to `last` + 1, with its four
// corner pixels cleared.
void border(renderer::IndexedSurface& picture, std::int32_t last, std::int32_t colour) {
    const std::int32_t width = picture.width();
    renderer::fill_row_clipped(picture, 1, width - 1, 0, colour);
    renderer::fill_row_clipped(picture, 0, width, 1, colour);
    renderer::fill_row_clipped(picture, 0, width, last, colour);
    renderer::fill_row_clipped(picture, 1, width - 1, last + 1, colour);
    renderer::fill_column_clipped(picture, 0, 1, last, colour);
    renderer::fill_column_clipped(picture, 1, 0, last + 1, colour);
    renderer::fill_column_clipped(picture, width - 2, 0, last + 1, colour);
    renderer::fill_column_clipped(picture, width - 1, 1, last, colour);
    picture.put_pixel(0, 0, 0);
    picture.put_pixel(0, last + 1, 0);
    picture.put_pixel(width - 1, 0, 0);
    picture.put_pixel(width - 1, last + 1, 0);
}

// The teams by their worms' health and ten thousand a win, most first, swapping
// each with any later one that has more.
std::vector<PauseMenuTeam> ranked(std::span<const PauseMenuTeam> teams) {
    std::vector<PauseMenuTeam> order(teams.begin(), teams.end());
    const auto score = [](const PauseMenuTeam& team) {
        return wrapping_add(team.health, wrapping_mul(WINS_WEIGHT, team.wins));
    };

    for (std::size_t first = 0; first + 1 < order.size(); ++first) {
        for (std::size_t next = first + 1; next < order.size(); ++next) {
            if (score(order[first]) < score(order[next])) {
                std::swap(order[first], order[next]);
            }
        }
    }

    return order;
}

void move_slide(std::int32_t target, std::int32_t& value, std::int32_t least, std::int32_t decay, bool snap) {
    if (snap) {
        value = target;
    }

    static_cast<void>(slew_toward(target, value, least, decay));
}

renderer::driver::DrawSprite pointer_at(std::int32_t x, std::int32_t y) {
    return {.x = Fixed::from_raw(x), .y = Fixed::from_raw(y), .sprite = POINTER_SPRITE, .phase = POINTER_PHASE};
}

}  // namespace

std::vector<PauseMenuTeam> pause_menu_teams(const sim::MatchState& match, const sim::SettingsBlock& settings) {
    std::vector<PauseMenuTeam> teams;

    if (settings.team_count == 0) {
        return teams;
    }

    const std::size_t count = std::min<std::size_t>(match.data.teams.team_count, settings.roster.size());
    for (std::size_t team = 0; team < count; ++team) {
        const sim::RosterRecord& roster = settings.roster[team];
        if (roster.passive != 0) {
            continue;
        }

        const sim::TeamRecord& record = match.data.teams.teams[team];
        std::int32_t health = 0;
        if (record.eliminated == 0) {
            const auto worms = static_cast<std::size_t>(
                std::clamp<std::int32_t>(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size())));
            for (std::size_t worm = 0; worm < worms; ++worm) {
                health = wrapping_add(health, record.worms[worm].health);
            }
        }

        std::string name;
        for (const std::uint8_t byte : roster.name) {
            if (byte == 0) {
                break;
            }

            name.push_back(static_cast<char>(byte));
        }

        teams.push_back({.name = std::move(name), .colour = roster.speech_bank, .wins = roster.wins, .health = health});
    }

    return teams;
}

PauseMenuWords pause_menu_words(const BoardLanguage& language, std::int32_t rounds_to_win) {
    using assets::LanguageString;
    const auto word = [&](LanguageString key, std::int32_t number) {
        return board_text({.kind = sim::LineTextKind::STRING, .id = std::to_underlying(key), .number = number},
                          language);
    };
    return {.rounds_to_win = word(LanguageString::GAME_ROUNDS_TO_WIN, rounds_to_win),
            .minimise = word(LanguageString::GAME_MINIMISE_GAME, 0),
            .volume = word(LanguageString::GAME_VOLUME, 0),
            .sudden_death = word(LanguageString::GAME_SUDDEN_DEATH, 0),
            .draw = word(LanguageString::GAME_DRAW_ROUND, 0),
            .quit = word(LanguageString::GAME_QUIT_GAME, 0),
            .confirm = word(LanguageString::GAME_CONFIRM, 0),
            .yes = word(LanguageString::GAME_YES, 0),
            .no = word(LanguageString::GAME_NO, 0)};
}

std::int32_t menu_volume(std::int32_t percent_heard) { return shifted(percent_heard) / PERCENT; }

void PauseMenu::set_volume(std::int32_t volume) {
    volume_ = std::clamp(volume, 0, Fixed::ONE_RAW);
    heard_volume_ = volume_;
}

PauseMenu::PauseMenu(const PauseMenuColours& colours, std::int32_t volume)
    : colours_(colours)
    , menu_picture_(PAUSE_MENU_WIDTH, PAUSE_MENU_HEIGHT)
    , confirmation_picture_(CONFIRMATION_WIDTH, CONFIRMATION_HEIGHT)
    , menu_view_(PAUSE_MENU_WIDTH, PAUSE_MENU_HEIGHT, colours.backdrop, colours.pointed)
    , confirmation_view_(CONFIRMATION_WIDTH, CONFIRMATION_HEIGHT, colours.backdrop, colours.pointed)
    , volume_(volume) {}

void PauseMenu::open(const PauseMenuScene& scene, const PauseMenuWords& words, FontTextDriver& fonts) {
    renderer::IndexedSurface& picture = menu_picture_;
    const std::int32_t width = picture.width();
    renderer::fill_rect_clipped(picture, 0, 0, width, picture.height(), colours_.backdrop);
    Pen pen(fonts, picture);
    pen.measure(MENU_TEXT_FONT, "");
    std::int32_t row = TITLE_TOP;

    if (scene.wins_shown) {
        pen.measure(MENU_TEXT_FONT, words.rounds_to_win);
        pen.write(MENU_TEXT_FONT, (width - pen.width()) / 2, TITLE_TOP, words.rounds_to_win);
        row = double_line(picture, pen.height() + BELOW_TITLE, colours_.lines);

        for (const PauseMenuTeam& team : ranked(scene.teams)) {
            const std::int32_t font = team.colour + TEAM_FONT_BASE;
            pen.measure(MENU_TEXT_FONT, team.name);
            pen.write(font, ((width - pen.width()) / 2) - NAME_LEFT_SHIFT, row, team.name);
            const std::string wins = std::format("{}", team.wins);
            pen.measure(MENU_TEXT_FONT, wins);
            pen.write(font, width - (pen.width() / 2) - WINS_RIGHT_INSET, row, wins);
            row = wrapping_add(row, pen.height() + LINE_GAP);
        }

        row = double_line(picture, row, colours_.lines);
    }

    menu_view_.restart(width, picture.height(), false);
    row += CHOICES_GAP;
    const std::int32_t middle = width / 2;
    const auto add = [&](MenuChoice choice, std::string_view text) {
        static_cast<void>(menu_view_.add(fonts, middle, std::to_underlying(choice), text, row, true));
        row = wrapping_add(row, pen.height() + LINE_GAP);
    };
    add(MenuChoice::MINIMISE, words.minimise);

    if (scene.sudden_death) {
        add(MenuChoice::SUDDEN_DEATH, words.sudden_death);
    }

    if (scene.draw) {
        add(MenuChoice::DRAW, words.draw);
    }

    add(MenuChoice::QUIT, words.quit);
    static_cast<void>(menu_view_.add(fonts, VOLUME_LEFT, std::to_underlying(MenuChoice::VOLUME), words.volume, row,
                                     false, colours_.lines));
    const std::int32_t last = wrapping_add(row, pen.height() + BELOW_LAST);
    border(picture, last, colours_.lines);
    menu_width_ = width;
    menu_height_ = last + 2;
    menu_view_.bound(menu_width_, menu_height_);
}

void PauseMenu::ask(const PauseMenuWords& words, FontTextDriver& fonts) {
    renderer::IndexedSurface& picture = confirmation_picture_;
    const std::int32_t width = picture.width();
    renderer::fill_rect_clipped(picture, 0, 0, width, picture.height(), colours_.backdrop);
    Pen pen(fonts, picture);
    pen.measure(MENU_TEXT_FONT, words.confirm);
    pen.write(MENU_TEXT_FONT, (width - pen.width()) / 2, TITLE_TOP, words.confirm);
    const std::int32_t lines = pen.height() + BELOW_TITLE;
    static_cast<void>(double_line(picture, lines, colours_.confirm_lines));
    confirmation_view_.restart(width, picture.height(), true);
    // The row under the lines is the choices' too (one past the second line,
    // then 3 down).
    const std::int32_t row = lines + 1 + CONFIRM_GAP;
    const std::int32_t middle = width / 2;
    static_cast<void>(confirmation_view_.add(fonts, middle - ANSWER_OFFSET, std::to_underlying(ConfirmChoice::YES),
                                             words.yes, row, true));
    static_cast<void>(confirmation_view_.add(fonts, middle + ANSWER_OFFSET, std::to_underlying(ConfirmChoice::NO),
                                             words.no, row, true));
    confirmation_view_.point_at_first();
    const std::int32_t last = wrapping_add(row, pen.height() + BELOW_LAST);
    border(picture, last, colours_.confirm_lines);
    confirmation_width_ = width;
    confirmation_height_ = last + 2;
    confirmation_view_.bound(confirmation_width_, confirmation_height_);
}

MenuPress PauseMenu::press_menu(std::int32_t dx, std::int32_t dy, bool primary, const PauseMenuWords& words,
                                FontTextDriver& fonts) {
    menu_view_.move_pointer(dx, dy);

    if (!primary) {
        menu_view_.let_go();
        return {};
    }

    const Selection selected = menu_view_.select(volume_);
    if (selected.kind == Selection::Kind::SLIDER) {
        // The volume set when it moved.
        if (volume_ == heard_volume_) {
            return {};
        }

        heard_volume_ = volume_;
        return {.kind = MenuPress::Kind::VOLUME, .sound = MENU_TAKEN_SOUND};
    }

    if (selected.kind == Selection::Kind::NOTHING) {
        return {.kind = MenuPress::Kind::REFUSED, .consume = true, .sound = MENU_REFUSED_SOUND};
    }

    const auto choice = static_cast<MenuChoice>(selected.choice);
    if (choice == MenuChoice::MINIMISE) {
        return {.kind = MenuPress::Kind::MINIMISE, .choice = choice, .consume = true};
    }

    ask(words, fonts);
    return {.kind = MenuPress::Kind::ASKED, .choice = choice, .consume = true, .sound = MENU_TAKEN_SOUND};
}

MenuPress PauseMenu::press_confirmation(std::int32_t dx, std::int32_t dy, bool primary) {
    confirmation_view_.move_pointer(dx, dy);

    if (!primary) {
        return {.consume = true};
    }

    std::int32_t unused = 0;
    const Selection answer = confirmation_view_.select(unused);
    if (answer.kind == Selection::Kind::NOTHING) {
        return {.kind = MenuPress::Kind::REFUSED, .consume = true, .sound = MENU_REFUSED_SOUND};
    }

    if (answer.choice == std::to_underlying(ConfirmChoice::NO)) {
        return {.kind = MenuPress::Kind::BACK, .consume = true, .sound = MENU_TAKEN_SOUND};
    }

    // The menu's pointer still rests on the choice asked about. A slider
    // there leaves the confirmation's own answer (0, "Yes") as the choice.
    const Selection asked = menu_view_.select(volume_);
    const auto choice = static_cast<MenuChoice>(asked.choice);
    const bool decided =
        asked.kind != Selection::Kind::NOTHING &&
        (choice == MenuChoice::SUDDEN_DEATH || choice == MenuChoice::DRAW || choice == MenuChoice::QUIT);
    if (!decided) {
        return {.consume = true, .sound = MENU_TAKEN_SOUND};
    }

    return {.kind = MenuPress::Kind::CHOSEN, .choice = choice, .consume = true, .sound = MENU_TAKEN_SOUND};
}

void PauseMenu::slide(MenuOpen open, std::int32_t speed, const EngineSlew& slew, bool snap) {
    move_slide(open != MenuOpen::NONE ? Fixed::ONE_RAW : 0, menu_slide_, speed, slew.decay, snap);
    move_slide(open == MenuOpen::CONFIRMATION ? Fixed::ONE_RAW : 0, confirmation_slide_, slew.least, slew.decay, snap);
}

std::vector<renderer::driver::Call> PauseMenu::draw(MenuOpen open, std::int32_t view_width, TextDriver& text,
                                                    renderer::ImageId menu_image,
                                                    renderer::ImageId confirmation_image) {
    std::vector<renderer::driver::Call> calls;
    const std::int32_t x =
        wrapping_sub(shifted((menu_width_ / 2) - (view_width / 2) + SLIDE_MARGIN),
                     wrapping_mul(wrapping_sub(Fixed::ONE_RAW, menu_slide_), menu_width_ + SLIDE_MARGIN));

    if (confirmation_slide_ != 0) {
        const std::int32_t y =
            wrapping_sub(wrapping_add(shifted(menu_height_ - confirmation_height_) / 2,
                                      wrapping_mul(confirmation_slide_, confirmation_height_ + SLIDE_MARGIN)),
                         PICTURE_RISE);
        confirmation_view_.draw(confirmation_picture_, text, volume_);
        calls.emplace_back(renderer::driver::DrawImage{.x = Fixed::from_raw(x),
                                                       .y = Fixed::from_raw(y),
                                                       .image = confirmation_image,
                                                       .source_left = 0,
                                                       .source_top = 0,
                                                       .source_right = confirmation_width_,
                                                       .source_bottom = confirmation_height_,
                                                       .blit_flags = COPY_BLIT});

        if (open == MenuOpen::CONFIRMATION) {
            calls.emplace_back(pointer_at(
                wrapping_add(x, shifted(confirmation_view_.pointer_x() - (confirmation_width_ / 2) + POINTER_HOTSPOT)),
                wrapping_add(y,
                             shifted(confirmation_view_.pointer_y() - (confirmation_height_ / 2) + POINTER_HOTSPOT))));
        }
    }

    if (menu_slide_ != 0) {
        menu_view_.draw(menu_picture_, text, volume_);
        calls.emplace_back(renderer::driver::DrawImage{.x = Fixed::from_raw(x),
                                                       .y = Fixed::from_raw(MENU_TOP),
                                                       .image = menu_image,
                                                       .source_left = 0,
                                                       .source_top = 0,
                                                       .source_right = menu_width_,
                                                       .source_bottom = menu_height_,
                                                       .blit_flags = COPY_BLIT});

        if (open == MenuOpen::MENU) {
            calls.emplace_back(
                pointer_at(wrapping_add(x, shifted(menu_view_.pointer_x() - (menu_width_ / 2) + POINTER_HOTSPOT)),
                           shifted(menu_view_.pointer_y() - (menu_height_ / 2) - MENU_POINTER_TOP)));
        }
    }

    return calls;
}

}  // namespace wh::renderer::match_view
