// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's chat history: a posted line at the picture's foot,
// the picture scrolled up a line for each line it takes, and the words a chat
// line is shown in.
#include <wh/renderer/match_view/hud/chat_history.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::renderer::IndexedSurface;
using wh::renderer::match_view::ChatFonts;
using wh::renderer::match_view::ChatPeople;
using wh::renderer::match_view::ChatWords;
using wh::renderer::match_view::TextDriver;

namespace {

constexpr std::int32_t BAD_FONT = 99;
constexpr std::int32_t WIDE_SPACE_FONT = 7;
constexpr std::int32_t ADVANCE = 3;
constexpr std::int32_t BACKGROUND = 9;

// Each character its byte on row y, three apart, while it fits the picture;
// a space is 2 wide (5 in the wide-space font).
class TestText final : public TextDriver {
public:
    std::optional<Drawn> draw_string(std::int32_t font, IndexedSurface& surface, std::int32_t x, std::int32_t y,
                                     std::string_view text) override {
        fonts.push_back(font);

        if ((font & 0xFFFF) == BAD_FONT) {
            return std::nullopt;
        }

        std::int32_t at = 0;
        while (static_cast<std::size_t>(at) < text.size() && x + (ADVANCE * (at + 1)) <= surface.width()) {
            surface.put_pixel(x + (ADVANCE * at), y, static_cast<std::uint8_t>(text[static_cast<std::size_t>(at)]));
            ++at;
        }

        return Drawn{.stopped_at = at, .width = ADVANCE * at, .height = 4};
    }

    std::optional<std::int32_t> char_advance(std::int32_t font, std::uint8_t /*character*/) override {
        return font == WIDE_SPACE_FONT ? 5 : 2;
    }

    std::vector<std::int32_t> fonts;
};

std::uint8_t at(const IndexedSurface& surface, std::int32_t x, std::int32_t y) {
    const auto row = static_cast<std::size_t>(y) * static_cast<std::size_t>(surface.width());
    return surface.pixels()[row + static_cast<std::size_t>(x)];
}

}  // namespace

TEST_CASE("the history picture is the chat column less 7 by 64 lines and 2", "[chat-history]") {
    CHECK(wh::renderer::match_view::chat_history_size(300, 12) ==
          wh::renderer::match_view::ChatHistorySize{.width = 293, .height = 770});
}

TEST_CASE("a posted line goes in at the foot, the picture a line up, the top a line up", "[chat-history]") {
    IndexedSurface history(20, 12);
    history.put_pixel(4, 5, 1);
    TestText text;
    CHECK(wh::renderer::match_view::post_history_line(history, text, 3, "", "abc", 4, BACKGROUND, 10) == 6);
    CHECK(text.fonts == std::vector{0x10003});
    // Row 5 went up to row 1; the foot's rows from 6 are the background.
    CHECK(at(history, 4, 1) == 1);
    CHECK(at(history, 4, 5) == 0);
    CHECK(at(history, 0, 6) == 'a');
    CHECK(at(history, 3, 6) == 'b');
    CHECK(at(history, 6, 6) == 'c');
    CHECK(at(history, 1, 6) == BACKGROUND);
    CHECK(at(history, 19, 11) == BACKGROUND);
}

TEST_CASE("what does not fit goes on the next lines, three spaces in; the top stops at 0", "[chat-history]") {
    IndexedSurface history(10, 12);
    TestText text;
    CHECK(wh::renderer::match_view::post_history_line(history, text, 3, "", "abcdef", 4, BACKGROUND, 10) == 0);
    // abc, then d, e and f from 6: each later line a line up.
    CHECK(at(history, 6, 6) == 'f');
    CHECK(at(history, 6, 2) == 'e');
    CHECK(text.fonts.size() == 4);
}

TEST_CASE("a line drawn short of its first character ends the post", "[chat-history]") {
    TestText text;
    SECTION("no font: the picture went up, the top did not") {
        IndexedSurface history(10, 12);
        history.put_pixel(0, 5, 1);
        CHECK(wh::renderer::match_view::post_history_line(history, text, BAD_FONT, "", "abc", 4, BACKGROUND, 10) == 10);
        CHECK(at(history, 0, 1) == 1);
        CHECK(at(history, 0, 11) == BACKGROUND);
    }

    SECTION("an indent past the picture") {
        IndexedSurface history(14, 12);
        CHECK(wh::renderer::match_view::post_history_line(history, text, WIDE_SPACE_FONT, "", "abcdefgh", 4, BACKGROUND,
                                                          10) == 6);
        CHECK(text.fonts.size() == 2);
    }
}

TEST_CASE("the time's prefix comes first; the line is cut at 559 bytes and at a NUL", "[chat-history]") {
    IndexedSurface history(600 * ADVANCE, 12);
    TestText text;
    static_cast<void>(wh::renderer::match_view::post_history_line(history, text, 3, "12:", "ab", 4, BACKGROUND, 10));
    CHECK(at(history, 0, 6) == '1');
    CHECK(at(history, 3 * ADVANCE, 6) == 'a');
    IndexedSurface longer(600 * ADVANCE, 12);
    static_cast<void>(
        wh::renderer::match_view::post_history_line(longer, text, 3, "", std::string(600, 'x'), 4, BACKGROUND, 10));
    CHECK(at(longer, 558 * ADVANCE, 6) == 'x');
    CHECK(at(longer, 559 * ADVANCE, 6) == BACKGROUND);
    IndexedSurface cut(30, 12);
    static_cast<void>(
        wh::renderer::match_view::post_history_line(cut, text, 3, "", std::string_view("a\0b", 3), 4, BACKGROUND, 10));
    CHECK(at(cut, 3, 6) == BACKGROUND);
    // Nothing to post: nothing changes.
    IndexedSurface quiet(10, 12);
    CHECK(wh::renderer::match_view::post_history_line(quiet, text, 3, "", "", 4, BACKGROUND, 10) == 10);
    CHECK(at(quiet, 0, 11) == 0);
}

TEST_CASE("the chat's fonts are the match setup's two sets, split at 720 rows", "[chat-history]") {
    CHECK(wh::renderer::match_view::chat_fonts(719) == ChatFonts{.everyone = 8,
                                                                 .whisper_sent = 7,
                                                                 .blue = 5,
                                                                 .whisper_heard = 2,
                                                                 .notice = 4,
                                                                 .action = 3,
                                                                 .red = 1,
                                                                 .cyan = 6});
    CHECK(wh::renderer::match_view::chat_fonts(720).everyone == 16);
    CHECK(wh::renderer::match_view::chat_fonts(720).cyan == 14);
}

TEST_CASE("a command 15's line: its three words and its text, to its NUL or the command's end", "[chat-history]") {
    // Sender 1, shown as 2, to everyone (-1), then "hi" and a NUL.
    const wh::sim::Command line{.id = wh::sim::MessageId::CHAT, .payload = {1, 2, -1, 0x6968, 0}, .size = 20};
    const auto heard = wh::renderer::match_view::heard_line(line).value();
    CHECK(heard.line == wh::sim::ChatLine{.sender = 1, .shown_as = 2, .target = -1});
    CHECK(heard.text == "hi");
    // Cut at the command's size; past the payload's words, read no further.
    CHECK(wh::renderer::match_view::heard_line(
              {.id = wh::sim::MessageId::CHAT, .payload = {1, 2, -1, 0x6968}, .size = 13})
              .value()
              .text == "h");
    CHECK(wh::renderer::match_view::heard_line(
              {.id = wh::sim::MessageId::CHAT, .payload = {1, 2, -1, 0x6968}, .size = 99})
              .value()
              .text == "hi");
    CHECK(wh::renderer::match_view::heard_line({.id = wh::sim::MessageId::CHAT, .payload = {1, 2, -1}, .size = -1})
              .value()
              .text.empty());
    CHECK_FALSE(wh::renderer::match_view::heard_line({.id = wh::sim::MessageId::FRAME}));
}

TEST_CASE("the chat's names are the settings' participants', each to its NUL", "[chat-history]") {
    const auto settings = std::make_unique<wh::sim::SettingsBlock>();
    settings->participant_count = 2;
    settings->participants.at(0).name = {'A', 'n', 'n'};
    // A name of all 17 bytes runs to the record's end.
    settings->participants.at(1).name.fill('z');
    CHECK(wh::renderer::match_view::chat_names(*settings) == std::vector<std::string>{"Ann", std::string(17, 'z')});
    // A count past the 13 records reads the 13.
    settings->participant_count = 20;
    CHECK(wh::renderer::match_view::chat_names(*settings).size() == 13);
}

namespace {

constexpr ChatFonts FONTS{
    .everyone = 1, .whisper_sent = 2, .blue = 3, .whisper_heard = 4, .notice = 5, .action = 6, .red = 7, .cyan = 8};
constexpr std::array<std::string_view, 3> NAMES{"Ann", "Bob", "Cy"};
constexpr std::array<bool, 3> ALL_HEARD{true, true, true};

ChatPeople people() {
    return {.names = NAMES, .local = 0, .listening = ALL_HEARD, .groups = 0b10, .other_group = "Hidden"};
}

std::optional<ChatWords> words(std::int32_t sender, std::int32_t shown_as, std::int32_t target,
                               const ChatPeople& who = people()) {
    return wh::renderer::match_view::chat_words({.sender = sender, .shown_as = shown_as, .target = target}, "hi", who,
                                                FONTS);
}

ChatWords shown(std::int32_t font, std::string text, bool whispered = false) {
    return {.font = font, .text = std::move(text), .whispered_to_us = whispered};
}

}  // namespace

TEST_CASE("a line for all, or this participant's to another, in brackets", "[chat-history]") {
    CHECK(words(0, 0, -1) == shown(1, "[Ann] hi"));
    CHECK(words(1, 1, -1) == shown(1, "[Bob] hi"));
    CHECK(words(0, 2, -1) == shown(1, "{Ann} [Cy] hi"));
    // A target past the participants or the groups: shown, from this one.
    CHECK(words(0, 0, 7) == shown(1, "[Ann] hi"));
    CHECK(words(0, 0, 30) == shown(1, "[Ann] hi"));
    CHECK_FALSE(words(1, 1, 7).has_value());
}

TEST_CASE("a participant this machine does not listen to is not shown", "[chat-history]") {
    constexpr std::array<bool, 3> DEAF{true, false, true};
    ChatPeople who = people();
    who.listening = DEAF;
    CHECK_FALSE(words(1, 1, -1, who).has_value());
    CHECK(words(2, 2, -1, who) == shown(1, "[Cy] hi"));
    // Past the listening flags: shown.
    constexpr std::array<bool, 1> SHORT_FLAGS{true};
    who.listening = SHORT_FLAGS;
    CHECK(words(2, 2, -1, who) == shown(1, "[Cy] hi"));
}

TEST_CASE("whispers: sent in stars, heard in angles, others' not shown", "[chat-history]") {
    CHECK(words(0, 0, 1) == shown(2, "*Bob* hi"));
    CHECK(words(1, 1, 0) == shown(4, "<Bob> hi", true));
    CHECK_FALSE(words(1, 1, 2).has_value());
}

TEST_CASE("a line shown as from no participant is a notice", "[chat-history]") {
    CHECK(words(0, -1, -1) == shown(5, "[hi]"));
    CHECK(words(0, 3, -1) == shown(5, "[hi]"));
    ChatPeople playing = people();
    playing.playing_back = true;
    CHECK(words(1, -1, -1, playing) == shown(5, "Bob [hi]"));
    CHECK(words(5, -1, -1, playing) == shown(5, "[hi]"));
}

TEST_CASE("an action names its participant", "[chat-history]") {
    CHECK(words(0, 0, -2) == shown(6, "Ann hi"));
    CHECK(words(0, 1, -2) == shown(6, "{Ann} Bob hi"));
}

TEST_CASE("a group's line in its colour, or a star line for a group this participant may not read", "[chat-history]") {
    CHECK(words(0, 0, 17) == shown(4, "<<Ann>> hi"));
    CHECK(words(0, 1, 17) == shown(4, "{Ann} <<Bob>> hi"));
    CHECK(words(0, 0, 16) == shown(7, "*Hidden*"));
    CHECK(words(0, 0, 18) == shown(6, "*Hidden*"));
    CHECK(words(0, 0, 19) == shown(5, "*Hidden*"));
    CHECK(words(0, 0, 20) == shown(3, "*Hidden*"));
    CHECK(words(0, 0, 21) == shown(8, "*Hidden*"));
    ChatPeople playing = people();
    playing.playing_back = true;
    CHECK(words(0, 0, 21, playing) == shown(8, "<<Ann>> hi"));
}

TEST_CASE("a played-back whisper names both participants", "[chat-history]") {
    ChatPeople playing = people();
    playing.playing_back = true;
    CHECK(words(1, 1, 2, playing) == shown(3, "Bob..Cy: hi"));
    // From no participant: WA.exe reads past the records; nothing here.
    CHECK(words(7, 7, 1, playing) == shown(3, "..Bob: hi"));
    // An action or a line for all plays back as it was shown.
    CHECK(words(1, 1, -2, playing) == shown(6, "Bob hi"));
}
