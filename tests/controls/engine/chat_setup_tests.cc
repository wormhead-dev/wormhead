// SPDX-License-Identifier: GPL-3.0-or-later
// The chat line as a match starts: its line counts from the player's options
// and the screen, the F-keys' targets, the peers and the groups.
#include <wh/controls/engine/chat_setup.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string_view>

using wh::controls::ChatLine;
using wh::controls::ChatOptions;
using wh::controls::ChatRoster;

namespace {

constexpr std::array<std::string_view, 3> THREE{"Ann", "Bob", "Cy"};

ChatLine set_up(const ChatOptions& options, const ChatRoster& roster = {}, std::int32_t height = 600) {
    ChatLine chat;
    wh::controls::set_up_chat(chat, options, roster, height);
    return chat;
}

}  // namespace

TEST_CASE("WA's default options: the screen's open lines, 7 in the history, the history shut", "[chat-setup]") {
    const ChatLine tall = set_up({});
    CHECK(tall.open_lines == 10);
    CHECK(tall.history_lines == 7);
    CHECK(tall.fewest_lines == 1);
    CHECK_FALSE(tall.history);
    CHECK(set_up({}, {}, 599).open_lines == 7);
    CHECK(set_up({.history = true}).history);
}

TEST_CASE("the options are held within [fewest, 32]; the open lines at least the history's", "[chat-setup]") {
    CHECK(set_up({.open_lines = 40, .history_lines = 40}).open_lines == 32);
    CHECK(set_up({.open_lines = 40, .history_lines = 40}).history_lines == 32);
    const ChatRoster roster{.names = THREE, .local = 0};
    // Three participants: at least 2 lines.
    const ChatLine few = set_up({.open_lines = 1, .history_lines = 1}, roster);
    CHECK(few.fewest_lines == 2);
    CHECK(few.open_lines == 2);
    CHECK(few.history_lines == 2);
    const ChatLine wider = set_up({.open_lines = 3, .history_lines = 5});
    CHECK(wider.open_lines == 5);
    CHECK(wider.history_lines == 5);
}

TEST_CASE("the F-keys go to the other participants in order, then the allied markers from F9", "[chat-setup]") {
    constexpr std::array<std::int32_t, 2> MARKERS{17, 20};
    const ChatLine local_match = set_up({}, {.names = THREE, .local = 1, .markers = MARKERS, .groups = 0b100100});
    CHECK(local_match.targets == std::array<std::int32_t, 12>{-1, -1, -1, -1, -1, -1, -1, -1, 17, 20, -1, -1});
    // Three participants and two markers, less one.
    CHECK(local_match.fewest_lines == 4);
    CHECK(local_match.groups == 0b100100);
    CHECK(local_match.peer_count == 3);
    CHECK(local_match.peers.at(1).name == "Bob");
    CHECK(local_match.peers.at(2).connected);
    const ChatLine online = set_up({}, {.names = THREE, .local = 1, .ordered = true});
    CHECK(online.targets == std::array<std::int32_t, 12>{0, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1});
}

TEST_CASE("markers past F12 run into the orders, which the fewest lines' scan reads on", "[chat-setup]") {
    constexpr std::array<std::int32_t, 6> MARKERS{16, 17, 18, 19, 20, 21};
    const ChatLine chat = set_up({}, {.markers = MARKERS});
    CHECK(chat.targets.at(11) == 19);
    CHECK(chat.fewest_lines == 5);
    // Thirteen participants ordered: the last's order has no slot.
    constexpr std::array<std::string_view, 13> THIRTEEN{"a", "b", "c", "d", "e", "f", "g",
                                                        "h", "i", "j", "k", "l", "m"};
    const ChatLine crowded = set_up({}, {.names = THIRTEEN, .local = -1, .ordered = true});
    CHECK(crowded.targets.at(11) == 11);
    CHECK(crowded.peer_count == 13);
    // Every order from F9 on is one: the scan runs to the arrays' end.
    CHECK(crowded.fewest_lines == 13 + 16 - 1);
}

TEST_CASE("the orders the sidebar reads, and the screen's open lines", "[chat-setup]") {
    constexpr std::array<std::int32_t, 1> MARKER{18};
    const auto orders = wh::controls::chat_orders({.names = THREE, .local = 0, .ordered = true, .markers = MARKER});
    CHECK(orders.at(0) == 1);
    CHECK(orders.at(8) == 18);
    CHECK(orders.at(9) == -1);
    // The orders: the local participant has none.
    CHECK(orders.at(12) == -1);
    CHECK(orders.at(13) == 0);
    CHECK(orders.at(14) == 1);
    // Seventeen markers: the last lies past both arrays.
    std::array<std::int32_t, 17> many{};
    many.fill(16);
    many.back() = 21;
    const auto full = wh::controls::chat_orders({.markers = many});
    CHECK(full.back() == 16);
    CHECK(wh::controls::screen_chat_lines(600) == 10);
    CHECK(wh::controls::screen_chat_lines(599) == 7);
}
