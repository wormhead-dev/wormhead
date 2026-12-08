// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/chat_panel.hh>

#include <wh/controls/engine/chat_setup.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/hud/chat_layout.hh>
#include <wh/renderer/match_view/hud/menu_view.hh>
#include <wh/renderer/match_view/teams/teams_seen.hh>
#include <wh/renderer/raster/clipped.hh>
#include <wh/sim/messages/status_line.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <utility>

namespace wh::game {

namespace {

namespace match_view = renderer::match_view;

using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// The cell, the sidebar and the chat column are the chat layout's
// (chat_layout.hh). The band picture: 33 cells and 6; the line box: the typed
// line's width by a cell.
constexpr std::int32_t BAND_CELLS = 33;
constexpr std::int32_t BAND_MARGIN = 6;
// The band: a cell a line and one more, and 6.
constexpr std::int32_t BAND_RISE = 6;
constexpr std::int32_t EVEN = ~1;
// The UI palette: the backdrop, the open line's colour, the frame's; the
// sidebar's squares read entries 1 to 9.
constexpr std::size_t UI_BACKDROP = 8;
constexpr std::size_t UI_OPEN = 7;
constexpr std::size_t UI_FRAME = 9;
constexpr std::size_t FIRST_SQUARE_COLOUR = 1;
constexpr std::size_t SQUARE_COLOURS = 9;
// The orders the sidebar reads from: F9's entry.
constexpr std::size_t FIRST_EXTRA_SLOT = 8;
// GAME 1721: what a group's line this machine may not read shows.
constexpr std::int32_t OTHER_GROUP_STRING = 1721;
// The cursor's blink: half seconds, started again after two seconds.
constexpr std::uint64_t HALF_SECOND_MS = 500;
constexpr std::uint64_t BLINK_RESTART_MS = 2000;

std::string language_string(std::int32_t id, match_view::BoardTexts& texts) {
    return texts.text({.kind = sim::LineTextKind::STRING, .id = id});
}

std::string language_string(match_view::ChatMessage message, match_view::BoardTexts& texts) {
    return language_string(std::to_underlying(message), texts);
}

// A screen too narrow for the sidebar's column has no room for the chat's:
// its pictures are empty.
renderer::IndexedSurface cleared(std::int32_t width, std::int32_t height, std::int32_t colour) {
    renderer::IndexedSurface surface(std::max(width, 0), height);
    renderer::fill_rect_clipped(surface, 0, 0, width, height, colour);
    return surface;
}

renderer::IndexedSurface cleared_history(std::int32_t column, std::int32_t cell, std::int32_t colour) {
    const match_view::ChatHistorySize size = match_view::chat_history_size(column, cell);
    return cleared(size.width, size.height, colour);
}

}  // namespace

ChatPanel::Text::Text(match_view::FontTextDriver& fonts, std::array<std::string, 3> messages)
    : fonts_(fonts)
    , messages_(std::move(messages)) {}

std::string_view ChatPanel::Text::message(match_view::ChatMessage message) {
    return messages_.at(
        static_cast<std::size_t>(std::to_underlying(message) - std::to_underlying(match_view::ChatMessage::AWAY)));
}

std::optional<match_view::ChatText::Size> ChatPanel::Text::measure(std::int32_t font, std::string_view text) {
    const auto size = match_view::measure_text(fonts_, font, text);
    if (!size) {
        return std::nullopt;
    }

    return match_view::ChatText::Size{.width = size->width, .height = size->height};
}

std::optional<match_view::ChatText::Size> ChatPanel::Text::draw(std::uint32_t font_and_flags,
                                                                renderer::IndexedSurface& box, std::int32_t x,
                                                                std::int32_t y, std::string_view text) {
    const auto drawn = fonts_.draw_string(static_cast<std::int32_t>(font_and_flags), box, x, y, text);
    if (!drawn) {
        return std::nullopt;
    }

    return match_view::ChatText::Size{.width = drawn->width, .height = drawn->height};
}

std::optional<match_view::SidebarText::Size> ChatPanel::Text::draw(std::int32_t font, renderer::IndexedSurface& sidebar,
                                                                   std::int32_t x, std::int32_t y,
                                                                   std::string_view text) {
    const auto drawn = fonts_.draw_string(font, sidebar, x, y, text);
    if (!drawn) {
        return std::nullopt;
    }

    return match_view::SidebarText::Size{.width = drawn->width, .height = drawn->height};
}

ChatPanel::ChatPanel(const ChatPanelLook& look, const controls::ChatLine& chat, const sim::SettingsBlock& settings,
                     match_view::FontTextDriver& fonts, match_view::BoardTexts& texts)
    : settings_(settings)
    , fonts_(fonts)
    , ui_(look.ui)
    , screen_height_(look.screen_height)
    , cell_(match_view::chat_cell(look.screen_height))
    , column_(look.screen_width - match_view::chat_sidebar(look.screen_height))
    , sidebar_width_(look.screen_width - column_)
    , chat_fonts_(match_view::chat_fonts(look.screen_height))
    , other_group_(language_string(OTHER_GROUP_STRING, texts))
    , names_(match_view::chat_names(settings))
    , name_views_(names_.begin(), names_.end())
    // The messages in their ids' order.
    , text_(fonts, {language_string(match_view::ChatMessage::AWAY, texts),
                    language_string(match_view::ChatMessage::HINT, texts),
                    language_string(match_view::ChatMessage::PINNED, texts)})
    , history_(cleared_history(column_, cell_, look.ui.at(UI_BACKDROP)))
    , band_picture_(cleared(look.screen_width, wrapping_add(wrapping_mul(cell_, BAND_CELLS), BAND_MARGIN),
                            look.ui.at(UI_BACKDROP)))
    , sidebar_(cleared(sidebar_width_, wrapping_add(wrapping_mul(wrapping_add(chat.fewest_lines, 1), cell_), 1),
                       look.ui.at(UI_BACKDROP)))
    , box_(cleared(match_view::chat_line_width(column_), cell_, look.ui.at(UI_BACKDROP)))
    , line_{.font = chat_fonts_.everyone,
            .cursor_colour = look.ui.at(UI_FRAME),
            .background = look.ui.at(UI_BACKDROP),
            .width = match_view::chat_line_width(column_),
            .height = cell_}
    , motion_(cell_)
    , open_(chat.open)
    , history_shown_(chat.history)
    , open_lines_(chat.open_lines)
    , history_lines_(chat.history_lines)
    , fewest_lines_(chat.fewest_lines)
    , typed_(chat.text)
    , cursor_(chat.cursor)
    , first_shown_(chat.first_shown)
    , hinting_(chat.start_request) {
    for (const std::string_view name : name_views_) {
        players_.push_back({.name = name});
    }

    const std::size_t team_count = std::min<std::size_t>(settings.team_count, settings.roster.size());
    for (std::size_t team = 0; team < team_count; ++team) {
        teams_.push_back({.player = settings.roster.at(team).player, .colour = settings.roster.at(team).speech_bank});
    }

    // The markers from F9 on, as the sidebar reads them to the first
    // negative.
    const match_view::TeamsSeen seen = match_view::teams_seen(settings);
    const auto orders =
        controls::chat_orders({.names = name_views_, .local = settings.local_player, .markers = seen.allied_markers});
    const auto from_f9 = std::span(orders).subspan(FIRST_EXTRA_SLOT);
    extra_slots_.assign(from_f9.begin(), from_f9.end());
    extra_slots_.push_back(-1);
}

void ChatPanel::follow(const controls::ChatLine& chat, bool away) {
    if (chat.open != open_) {
        motion_.opened_or_shut();
    }

    if (chat.history != history_shown_ || chat.open_lines != open_lines_ || chat.history_lines != history_lines_) {
        motion_.history_changed();
    }

    if (chat.text != typed_ || chat.cursor != cursor_ || chat.first_shown != first_shown_) {
        line_.dirty = true;
    }

    open_ = chat.open;
    history_shown_ = chat.history;
    open_lines_ = chat.open_lines;
    history_lines_ = chat.history_lines;
    typed_ = chat.text;
    cursor_ = chat.cursor;
    first_shown_ = chat.first_shown;
    away_ = away;
    hinting_ = chat.start_request;
}

void ChatPanel::refit(std::int32_t screen_width) {
    const std::int32_t backdrop = ui_.at(UI_BACKDROP);
    column_ = screen_width - sidebar_width_;
    renderer::IndexedSurface history = cleared_history(column_, cell_, backdrop);
    const std::int32_t kept = std::min(history.width(), history_.width());
    const std::int32_t rows = std::min(history.height(), history_.height());
    for (std::int32_t row = 0; row < rows && kept > 0; ++row) {
        const auto from =
            history_.pixels().subspan(static_cast<std::size_t>(row) * static_cast<std::size_t>(history_.stride()),
                                      static_cast<std::size_t>(kept));
        std::ranges::copy(from, history.row(0, row, kept).begin());
    }

    history_ = std::move(history);
    band_picture_ = cleared(screen_width, band_picture_.height(), backdrop);
    box_ = cleared(match_view::chat_line_width(column_), cell_, backdrop);
    line_.width = match_view::chat_line_width(column_);
    line_.dirty = true;
    motion_.history_changed();
}

void ChatPanel::timing(std::uint64_t now_ms, std::int32_t ticks, std::int32_t least, std::int32_t decay) {
    // The count of half seconds since the mark; two seconds gone, or the
    // line box redrawn, start it again.
    const std::uint64_t since = now_ms - blink_mark_ms_;
    if (now_ms < blink_mark_ms_ || since > BLINK_RESTART_MS || motion_.typed() == match_view::ChatCursor::BOX_REDRAWN) {
        blink_mark_ms_ = now_ms;
        motion_.blink(0, true);
    } else {
        blink_mark_ms_ = now_ms - (since % HALF_SECOND_MS);
        motion_.blink(static_cast<std::int32_t>(since / HALF_SECOND_MS), false);
    }

    motion_.ease_history(ticks, false);
    motion_.slide(open_, least, decay, false);
}

void ChatPanel::hear(std::span<const sim::Command> lines, const controls::ChatLine& chat) {
    const match_view::ChatPeople people{.names = name_views_,
                                        .local = settings_.local_player,
                                        .listening = chat.listening,
                                        .groups = chat.groups,
                                        .other_group = other_group_};

    for (const sim::Command& command : lines) {
        const auto heard = match_view::heard_line(command);
        if (!heard) {
            continue;
        }

        if (const auto words = match_view::chat_words(heard->line, heard->text, people, chat_fonts_)) {
            post(*words);
        }
    }
}

void ChatPanel::post(const match_view::ChatWords& words) {
    posted_.push_back(words);
    if (posted_.size() > static_cast<std::size_t>(controls::ChatLine::MOST_LINES)) {
        posted_.erase(posted_.begin());
    }

    motion_.posted(match_view::post_history_line(history_, fonts_, words.font, {}, words.text, cell_,
                                                 ui_.at(UI_BACKDROP), motion_.top()));
}

std::int32_t ChatPanel::band_rows() const {
    const std::int32_t up =
        history_shown_ ? wrapping_add(wrapping_mul(cell_, wrapping_add(history_lines_, 1)), BAND_RISE) : 0;
    const std::int32_t open_rows =
        wrapping_add(wrapping_sub(wrapping_mul(cell_, wrapping_add(open_lines_, 1)), up), BAND_RISE);
    return wrapping_add(up, wrapping_mul(motion_.slide_amount(), open_rows) >> math::Fixed::WHOLE_SHIFT) & EVEN;
}

void ChatPanel::draw_sidebar() {
    const std::span<const std::int32_t> palette(ui_);
    const match_view::SidebarScene scene{.session = false,
                                         .own_player = settings_.local_player,
                                         .players = players_,
                                         .teams = teams_,
                                         .extra_slots = extra_slots_,
                                         .plain_font = chat_fonts_.everyone,
                                         .alert_font = chat_fonts_.whisper_sent,
                                         .dropped_font = chat_fonts_.whisper_heard,
                                         .lagging_font = chat_fonts_.red,
                                         .blank_rows = fewest_lines_,
                                         .slots_down = controls::screen_chat_lines(screen_height_),
                                         .column_width = sidebar_width_,
                                         .line_height = cell_,
                                         .show_waiting = settings_.peers != 0,
                                         .backdrop_colour = ui_.at(UI_BACKDROP),
                                         .bar_colour = ui_.at(UI_OPEN),
                                         .colours = palette.subspan(FIRST_SQUARE_COLOUR, SQUARE_COLOURS)};
    // WA.exe draws on past a missing font or colour; the sidebar stops there.
    std::ignore = match_view::draw_players_sidebar(scene, sidebar_, text_);
}

std::expected<match_view::ChatPanelScreen, match_view::ChatPanelError> ChatPanel::draw(std::int32_t split,
                                                                                       std::int32_t frames_shown,
                                                                                       renderer::ImageId band_image) {
    if (motion_.redraw_sidebar(frames_shown)) {
        draw_sidebar();
    }

    const std::string_view typed = typed_;
    const std::size_t cursor = std::min(cursor_, typed.size());
    const std::size_t first = std::min(first_shown_, cursor);
    line_.before_cursor = typed.substr(first, cursor - first);
    line_.after_cursor = typed.substr(cursor);
    const match_view::ChatPanelScene scene{.typed = motion_.typed(),
                                           .typing = open_,
                                           .open = history_shown_,
                                           .focus_back = settings_.records_game != 0,
                                           .away = away_,
                                           .hinting = hinting_,
                                           .line_empty = typed_.empty(),
                                           .fonts = {chat_fonts_.everyone, chat_fonts_.whisper_sent},
                                           .rows = open_lines_,
                                           .line_height = cell_,
                                           .column_width = column_,
                                           .slide = motion_.slide_amount(),
                                           .split = split,
                                           .history_pending = motion_.history_pending(),
                                           .history_top = motion_.top(),
                                           .frame_colour = ui_.at(UI_FRAME),
                                           .open_colour = ui_.at(UI_OPEN),
                                           .backdrop_colour = ui_.at(UI_BACKDROP)};
    auto screen = match_view::draw_chat_panel(scene, line_, box_, band_picture_, band_image,
                                              {.sidebar = sidebar_.view(), .history = history_.view()}, text_);
    if (screen) {
        motion_.drawn(*screen);
    }

    return screen;
}

}  // namespace wh::game
