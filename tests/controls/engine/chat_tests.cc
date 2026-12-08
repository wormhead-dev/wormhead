// SPDX-License-Identifier: GPL-3.0-or-later
// The chat line: typing, editing, the F-keys' targets, sending command 15 and
// the chat's own commands.
#include <engine/chat.hh>

#include <wh/controls/engine/chat_message.hh>
#include <wh/controls/engine/local_action.hh>

#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::controls;
using wh::controls::testing::InputMatch;

namespace {

// Eight pixels a character, every printable byte drawn.
class FakeHost final : public ChatHost {
public:
    [[nodiscard]] bool has_glyph(std::uint8_t character) const override {
        return character >= ' ' && character != UNMAPPED;
    }

    [[nodiscard]] std::int32_t width(std::string_view text) const override {
        return static_cast<std::int32_t>(text.size()) * GLYPH_WIDTH;
    }

    [[nodiscard]] std::int32_t line_width() const override { return line; }

    [[nodiscard]] std::u32string clipboard() const override { return copied; }

    static constexpr std::uint8_t UNMAPPED = 0x7F;
    static constexpr std::int32_t GLYPH_WIDTH = 8;
    std::int32_t line = 1000;
    std::u32string copied;
};

// A match recorded here, its chat line (the console's) open.
struct ChatMatch {
    ChatMatch() {
        match.input.set_chat_host(&host);
        static_cast<void>(frame());
        match.key(Key::PAGE_DOWN, true);
        static_cast<void>(frame());
        match.key(Key::PAGE_DOWN, false);
        static_cast<void>(match.input.take_local_actions());
    }

    std::vector<LocalAction> frame(EngineFrame engine = {.records = true}) {
        match.input.frame(match.state, match.devices, engine);
        return match.input.take_local_actions();
    }

    void type(std::u32string_view text) {
        for (const char32_t code_point : text) {
            static_cast<void>(match.devices.apply(TextEvent{.code_point = code_point}));
        }
    }

    void press(Key key) {
        match.key(key, false);
        match.key(key, true);
    }

    // A key pressed for one frame, released after it.
    std::vector<LocalAction> tap(Key key) {
        press(key);
        std::vector<LocalAction> actions = frame();
        match.key(key, false);
        return actions;
    }

    ChatLine& chat() { return match.input.chat(); }

    FakeHost host;
    InputMatch match;
};

[[nodiscard]] ChatMessage message_of(const wh::sim::Command& command) {
    std::array<std::int32_t, sizeof(ChatMessage) / sizeof(std::int32_t)> words{};
    std::ranges::copy(command.payload, words.begin());
    return std::bit_cast<ChatMessage>(words);
}

[[nodiscard]] std::string text_of(const ChatMessage& message) { return std::string(message.text.data()); }

const std::vector<LocalAction> TYPED{ChatSound{.cue = ChatCue::TYPED}};
const std::vector<LocalAction> DELETED{ChatSound{.cue = ChatCue::DELETED}};

}  // namespace

TEST_CASE("characters typed go into the line as WA.exe's internal charset") {
    ChatMatch chat;
    chat.type(U"hi \u00E9\U0001F600");
    CHECK(chat.frame() == TYPED);
    // e acute is 0xE9 in the internal charset; past the BMP is unmapped.
    CHECK(chat.chat().text == "hi \xE9");
    CHECK(chat.chat().cursor == 4);
}

TEST_CASE("Return sends the line as command 15 and empties it") {
    ChatMatch chat;
    chat.match.state.settings.local_player = 2;
    chat.type(U"hello\r");
    CHECK(chat.frame() == TYPED);
    const std::vector<wh::sim::Command> sent = chat.match.input.take_chat();
    REQUIRE(sent.size() == 1);
    CHECK(sent[0].id == wh::sim::MessageId::CHAT);
    CHECK(sent[0].size == 296);
    const ChatMessage message = message_of(sent[0]);
    CHECK(message.from == 2);
    CHECK(message.shown == 2);
    CHECK(message.to == std::to_underlying(ChatAudience::EVERYONE));
    CHECK(text_of(message) == "hello");
    CHECK(chat.chat().text.empty());
    CHECK(chat.chat().sent == 1);
    // Nothing typed, nothing sent.
    chat.type(U"\r");
    static_cast<void>(chat.frame());
    CHECK(chat.match.input.take_chat().empty());
}

TEST_CASE("a character without a glyph, a full line, and no front end take nothing") {
    ChatMatch chat;
    SECTION("no glyph") {
        chat.type(U"\x7F");
        CHECK(chat.frame().empty());
    }

    SECTION("full") {
        chat.chat().text.assign(ChatLine::CAPACITY, 'a');
        chat.chat().cursor = ChatLine::CAPACITY;
        chat.type(U"b");
        CHECK(chat.frame().empty());
        CHECK(chat.chat().text.size() == ChatLine::CAPACITY);
    }

    SECTION("no front end") {
        chat.match.input.set_chat_host(nullptr);
        chat.type(U"a");
        CHECK(chat.frame().empty());
        CHECK(chat.chat().text.empty());
    }
}

TEST_CASE("the line scrolls to keep the cursor in view") {
    ChatMatch chat;
    chat.host.line = 8 * 4 + 2;
    chat.type(U"abcdefg");
    static_cast<void>(chat.frame());
    CHECK(chat.chat().first_shown == 3);
    static_cast<void>(chat.tap(Key::HOME));
    CHECK(chat.chat().first_shown == 0);
    static_cast<void>(chat.tap(Key::END));
    CHECK(chat.chat().cursor == 7);
    CHECK(chat.chat().first_shown == 3);
    chat.chat().cursor = 3;
    static_cast<void>(chat.tap(Key::LEFT));
    CHECK(chat.chat().first_shown == 2);
    chat.chat().cursor = 6;
    static_cast<void>(chat.tap(Key::RIGHT));
    CHECK(chat.chat().cursor == 7);
}

TEST_CASE("a line whose width changes scrolls again from its start") {
    ChatMatch chat;
    chat.type(U"abcdefg");
    static_cast<void>(chat.frame());
    CHECK(chat.chat().first_shown == 0);
    // Narrower: four characters and two pixels, as the scroll keeps them.
    chat.host.line = 8 * 4 + 2;
    chat.match.input.chat_line_resized();
    CHECK(chat.chat().first_shown == 3);
    // Wider again: all of it.
    chat.host.line = 1000;
    chat.match.input.chat_line_resized();
    CHECK(chat.chat().first_shown == 0);
}

TEST_CASE("the editing keys move the cursor and cut characters and words") {
    ChatMatch chat;
    chat.type(U"one two three");
    static_cast<void>(chat.frame());
    ChatLine& line = chat.chat();
    CHECK(chat.tap(Key::LEFT) == TYPED);
    CHECK(line.cursor == 12);
    CHECK(chat.tap(Key::BACKSPACE) == DELETED);
    CHECK(line.text == "one two thre");
    CHECK(chat.tap(Key::DELETE_FORWARD) == DELETED);
    CHECK(line.text == "one two thr");
    chat.match.key(Key::LEFT_CTRL, true);
    CHECK(chat.tap(Key::LEFT) == TYPED);
    CHECK(line.cursor == 8);
    CHECK(chat.tap(Key::LEFT) == TYPED);
    CHECK(line.cursor == 4);
    CHECK(chat.tap(Key::RIGHT) == TYPED);
    CHECK(line.cursor == 8);
    CHECK(chat.tap(Key::DELETE_FORWARD) == DELETED);
    CHECK(line.text == "one two ");
    // A word's backspace stops after the space it takes.
    CHECK(chat.tap(Key::BACKSPACE) == DELETED);
    CHECK(line.text == "one two");
    CHECK(line.cursor == 7);
    CHECK(chat.tap(Key::BACKSPACE) == DELETED);
    CHECK(line.text == "one");
    CHECK(chat.tap(Key::BACKSPACE) == DELETED);
    CHECK(line.text.empty());
    chat.match.key(Key::LEFT_CTRL, false);
    // At the ends the keys change nothing, but still sound.
    CHECK(chat.tap(Key::BACKSPACE) == DELETED);
    CHECK(chat.tap(Key::DELETE_FORWARD) == DELETED);
    chat.match.key(Key::LEFT_CTRL, true);
    CHECK(chat.tap(Key::BACKSPACE) == DELETED);
    CHECK(chat.tap(Key::DELETE_FORWARD) == DELETED);
    chat.match.key(Key::LEFT_CTRL, false);
    chat.type(U"x");
    static_cast<void>(chat.frame());
    chat.match.key(Key::LEFT_CTRL, true);
    CHECK(chat.tap(Key::RIGHT) == TYPED);
    chat.chat().cursor = 0;
    CHECK(chat.tap(Key::LEFT) == TYPED);
    chat.match.key(Key::LEFT_CTRL, false);
    CHECK(chat.tap(Key::LEFT) == TYPED);
    CHECK(chat.tap(Key::HOME) == TYPED);
    chat.chat().cursor = 1;
    CHECK(chat.tap(Key::RIGHT) == TYPED);
    CHECK(chat.tap(Key::END) == TYPED);
}

TEST_CASE("the editing helpers at the line's edges") {
    ChatLine line;
    line.text = "a b";
    line.cursor = 3;
    CHECK(word_left(line));
    CHECK(line.cursor == 2);
    CHECK(word_left(line));
    CHECK(line.cursor == 0);
    CHECK(delete_word(line));
    CHECK(line.text == "b");
    line.cursor = 1;
    CHECK(backspace_word(line));
    CHECK(line.text.empty());
    set_text(line, std::string_view("ab\0cd", 5));
    CHECK(line.text == "ab");
}

TEST_CASE("the clipboard's text goes in up to its first line break") {
    ChatMatch chat;
    chat.host.copied = U"pa\x7Fste\nmore";
    chat.match.key(Key::LEFT_SHIFT, true);
    CHECK(chat.tap(Key::INSERT) == TYPED);
    CHECK(chat.chat().text == "paste");
    chat.host.copied = U"\x7F";
    CHECK(chat.tap(Key::INSERT).empty());
    chat.host.copied = U"x\rmore";
    static_cast<void>(chat.tap(Key::INSERT));
    CHECK(chat.chat().text == "pastex");
}

TEST_CASE("the line shuts on PageUp, Tab, the panel's choice, or a movement key with nothing typed") {
    ChatMatch chat;
    REQUIRE(chat.chat().open);
    SECTION("PageUp") { chat.match.key(Key::PAGE_UP, true); }
    SECTION("Tab") { chat.match.key(Key::TAB, true); }
    SECTION("an arrow") {
        const Key arrow = GENERATE(Key::UP, Key::DOWN, Key::LEFT, Key::RIGHT);
        chat.match.key(arrow, true);
    }

    const std::vector<LocalAction> actions = chat.frame();
    CHECK(std::ranges::find(actions, LocalAction{CloseChat{}}) != actions.end());
    CHECK_FALSE(chat.chat().open);
    CHECK_FALSE(chat.chat().keyboard.held());
    CHECK_FALSE(chat.chat().pointer.held());
}

TEST_CASE("a movement key with text typed keeps the line") {
    ChatMatch chat;
    chat.type(U"a");
    static_cast<void>(chat.frame());
    chat.match.key(Key::UP, true);
    static_cast<void>(chat.frame());
    CHECK(chat.chat().open);
}

TEST_CASE("the away flag: /away sets it, typing clears it, and Return sends nothing while it is set") {
    ChatMatch chat;
    chat.type(U"/away\r");
    static_cast<void>(chat.frame());
    CHECK(chat.match.input.away());
    chat.type(U"hi\r");
    static_cast<void>(chat.frame());
    CHECK(chat.match.input.take_chat().empty());
    CHECK_FALSE(chat.match.input.away());
    // Shutting the line clears it too.
    chat.chat().text.clear();
    chat.chat().cursor = 0;
    chat.type(U"/afk\r");
    static_cast<void>(chat.frame());
    REQUIRE(chat.match.input.away());
    chat.chat().text.clear();
    chat.match.key(Key::PAGE_UP, true);
    static_cast<void>(chat.frame());
    CHECK_FALSE(chat.match.input.away());
}

TEST_CASE("PageDown held in the open line keeps nothing new but spends the start's request") {
    ChatMatch chat;
    chat.chat().start_request = true;
    chat.match.key(Key::PAGE_DOWN, true);
    CHECK(chat.frame().empty());
    CHECK_FALSE(chat.chat().start_request);
}

TEST_CASE("the F-keys write to their targets, and with Ctrl stop listening to them") {
    ChatMatch chat;
    ChatLine& line = chat.chat();
    line.peers[0] = {.name = "me"};
    line.peers[1] = {.name = "Bob"};
    line.peers[2] = {.name = "Gone", .connected = false};
    line.peer_count = 3;
    line.targets = {
        1, ChatLine::FIRST_GROUP + 2, 2, -1, 9, ChatLine::FIRST_GROUP + ChatLine::GROUP_COUNT, -1, -1, -1, -1, -1, -1};
    chat.type(U"hello");
    static_cast<void>(chat.frame());
    CHECK(chat.tap(Key::F1) == TYPED);
    CHECK(line.text == "/msg Bob hello");
    CHECK(line.cursor == 14);
    // Another target in place of the first.
    CHECK(chat.tap(Key::F2) == TYPED);
    CHECK(line.text == "/green hello");
    // The same again takes it away.
    CHECK(chat.tap(Key::F2) == TYPED);
    CHECK(line.text == "hello");
    // Disconnected, none, past the peers, past the groups: nothing.
    CHECK(chat.tap(Key::F3).empty());
    CHECK(chat.tap(Key::F4).empty());
    CHECK(chat.tap(Key::F5).empty());
    CHECK(chat.tap(Key::F6).empty());
    chat.match.key(Key::LEFT_CTRL, true);
    CHECK(chat.tap(Key::F1) == TYPED);
    CHECK_FALSE(line.listening[1]);
    CHECK(line.text == "hello");
    // Ctrl does nothing to a group's key.
    CHECK(chat.tap(Key::F2) == TYPED);
    CHECK(line.text == "/green hello");
}

TEST_CASE("an F-key's prefix replaces a /msg or a group's, keeping the cursor after it") {
    ChatMatch chat;
    ChatLine& line = chat.chat();
    line.peers[0] = {.name = "Al"};
    line.peer_count = 1;
    line.targets[0] = 0;
    line.targets[1] = ChatLine::FIRST_GROUP;
    SECTION("a /msg with no name's end") {
        set_text(line, "/msg Al");
        line.cursor = 2;
        static_cast<void>(chat.tap(Key::F2));
        CHECK(line.text == "/red /msg Al");
        CHECK(line.cursor == 7);
    }

    SECTION("a word that is no group") {
        set_text(line, "/xyz hi");
        static_cast<void>(chat.tap(Key::F1));
        CHECK(line.text == "/msg Al /xyz hi");
        CHECK(line.cursor == 8);
    }

    SECTION("a group's, the cursor inside it") {
        set_text(line, "/red hi");
        line.cursor = 2;
        static_cast<void>(chat.tap(Key::F1));
        CHECK(line.text == "/msg Al hi");
        CHECK(line.cursor == 8);
    }

    SECTION("a /msg's, the cursor inside it") {
        set_text(line, "/msg Al hi");
        line.cursor = 3;
        static_cast<void>(chat.tap(Key::F2));
        CHECK(line.text == "/red hi");
        CHECK(line.cursor == 5);
    }

    SECTION("nothing to the cursor's left") {
        set_text(line, "/red ");
        line.cursor = 0;
        static_cast<void>(chat.tap(Key::F2));
        CHECK(line.text.empty());
        CHECK(line.cursor == 0);
    }
}

TEST_CASE("the chat's commands send command 15 to a player, a group, as an action or anonymously") {
    ChatMatch chat;
    ChatLine& line = chat.chat();
    chat.match.state.settings.local_player = 1;
    line.peers[0] = {.name = "Al"};
    line.peers[1] = {.name = "Me"};
    line.peer_count = 2;
    line.groups = 1U << 3U;
    const auto send = [&](std::u32string_view text) {
        chat.type(text);
        chat.type(U"\r");
        std::vector<LocalAction> actions = chat.frame();
        std::erase(actions, LocalAction{ChatSound{.cue = ChatCue::TYPED}});
        return actions;
    };
    const auto last = [&] {
        const std::vector<wh::sim::Command> sent = chat.match.input.take_chat();
        REQUIRE(sent.size() == 1);
        return message_of(sent[0]);
    };
    CHECK(send(U"/MSG Al  hi there").empty());
    ChatMessage message = last();
    CHECK(message.to == 0);
    CHECK(text_of(message) == "hi there");
    CHECK(line.whispered == 1);
    CHECK(send(U"/w Al x").empty());
    CHECK(last().to == 0);
    CHECK(send(U"/yellow go").empty());
    message = last();
    CHECK(message.to == ChatLine::FIRST_GROUP + 3);
    CHECK(line.sent_to_groups == 1);
    CHECK(send(U"/me waves").empty());
    message = last();
    CHECK(message.to == std::to_underlying(ChatAudience::ACTION));
    CHECK(message.shown == 1);
    CHECK(send(U"/anon boo").empty());
    message = last();
    CHECK(message.shown == -1);
    CHECK(message.to == -1);
    CHECK(line.sent == 1);
}

TEST_CASE("the chat's commands report what is missing, and keep the line") {
    ChatMatch chat;
    ChatLine& line = chat.chat();
    line.peers[0] = {.name = "Al"};
    line.peer_count = 1;
    const auto status = [&](std::u32string_view text) {
        chat.chat().text.clear();
        chat.chat().cursor = 0;
        chat.type(text);
        chat.type(U"\r");
        std::vector<LocalAction> actions = chat.frame();
        std::erase(actions, LocalAction{ChatSound{.cue = ChatCue::TYPED}});
        CHECK(chat.match.input.take_chat().empty());
        CHECK_FALSE(chat.chat().text.empty());
        return actions;
    };
    CHECK(status(U"/msg") == std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::NO_PLAYER}});
    CHECK(status(U"/msg Bo hi") ==
          std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::UNKNOWN_PLAYER, .argument = "Bo"}});
    CHECK(status(U"/msg Al") == std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::NO_MESSAGE}});
    CHECK(status(U"/red hi") == std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::WRONG_GROUP}});
    line.groups = 1;
    CHECK(status(U"/red") == std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::NO_MESSAGE}});
    CHECK(status(U"/me") == std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::NO_MESSAGE}});
    CHECK(status(U"/anon ") == std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::NO_MESSAGE}});
    CHECK(status(U"/what") == std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::UNKNOWN_COMMAND}});
    CHECK(status(U"/").empty());
    CHECK(status(U"/ex Al Bo") ==
          std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::UNKNOWN_PLAYER, .argument = "Bo"}});
    CHECK(status(U"/inc Bo") ==
          std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::UNKNOWN_PLAYER, .argument = "Bo"}});
}

TEST_CASE("listening: /ex and /ignore stop it, /inc and /unignore start it, and without names all") {
    ChatMatch chat;
    ChatLine& line = chat.chat();
    chat.match.state.settings.local_player = 0;
    line.peers[0] = {.name = "Me"};
    line.peers[1] = {.name = "Al"};
    line.peers[2] = {.name = "Bo"};
    line.peer_count = 3;
    const auto run = [&](std::u32string_view text) {
        chat.type(text);
        chat.type(U"\r");
        static_cast<void>(chat.frame());
        CHECK(chat.chat().text.empty());
    };
    run(U"/ignore Al Me");
    CHECK_FALSE(line.listening[1]);
    CHECK(line.listening[0]);
    run(U"/ex Bo");
    CHECK_FALSE(line.listening[2]);
    run(U"/unignore Al");
    CHECK(line.listening[1]);
    run(U"/inc");
    CHECK(std::ranges::all_of(line.listening, [](bool listening) { return listening; }));
    // Without names /ex, as WA.exe's, listens to all but this machine's own.
    line.listening.fill(false);
    run(U"/ex");
    CHECK_FALSE(line.listening[0]);
    CHECK(line.listening[1]);
}

TEST_CASE("the chat's own commands: the time, the map, the acid, the boing and the crate finder") {
    ChatMatch chat;
    const auto run = [&](std::u32string_view text) {
        chat.type(text);
        chat.type(U"\r");
        std::vector<LocalAction> actions = chat.frame();
        std::erase(actions, LocalAction{ChatSound{.cue = ChatCue::TYPED}});
        return actions;
    };
    CHECK(run(U"/time") == std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::LOCAL_TIME}});

    for (const std::u32string_view name : {U"/map", U"/mapshot", U"/smapshot", U"/snapmap", U"/savemap", U"/getmap"}) {
        CHECK(run(name) == std::vector<LocalAction>{SaveMapSnapshot{}});
    }

    CHECK(run(U"/h2so4").empty());
    CHECK(chat.chat().acid_water);
    CHECK(run(U"/H2O").empty());
    CHECK_FALSE(chat.chat().acid_water);
    CHECK(run(U"/boing") ==
          std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::BOING_SOUND, .argument = "ON"}});
    CHECK(run(U"/boing") ==
          std::vector<LocalAction>{ChatStatus{.kind = ChatStatusKind::BOING_SOUND, .argument = "OFF"}});
    CHECK(run(U"/arrows").empty());
    CHECK(chat.chat().crate_finder);
    std::vector<wh::sim::Command> sent = chat.match.input.take_chat();
    REQUIRE(sent.size() == 1);
    CHECK(text_of(message_of(sent[0])).starts_with("has turned on the crate finder"));
    CHECK(run(U"/arrows").empty());
    sent = chat.match.input.take_chat();
    REQUIRE(sent.size() == 1);
    CHECK(text_of(message_of(sent[0])) == "has turned off the crate finder.");
}

TEST_CASE("a network match's line is typed each frame, but waits in the round end's second phase") {
    InputMatch match;
    FakeHost host;
    match.input.set_chat_host(&host);
    // A network match opens its line on its first frame.
    match.input.frame(match.state, match.devices, {.online = true});
    REQUIRE(match.input.chat().open);
    static_cast<void>(match.devices.apply(TextEvent{.code_point = U'a'}));
    match.input.frame(match.state, match.devices, {.online = true, .phase = CHAT_WAITING_PHASE});
    CHECK(match.input.chat().text.empty());
    match.input.frame(match.state, match.devices, {.online = true});
    CHECK(match.input.chat().text == "a");
}

TEST_CASE("a long line is cut to the message's room") {
    InputMatch match;
    ChatLine line;
    std::vector<wh::sim::Command> commands;
    bool away = false;
    std::vector<std::string_view> unported;
    std::vector<PanelCue> cues;
    bool chose = false;
    std::vector<LocalAction> actions;
    std::vector<wh::sim::PlacementProbe> probes;
    WeaponPanel panel;
    Cursor cursor;
    FocusStacks focus;
    Pointer pointer;
    ActionReader reader(EdgeModel::WA, wa_bindings());
    ProduceContext context{.match = match.state,
                           .devices = match.devices,
                           .reader = reader,
                           .pointer = pointer,
                           .focus = focus,
                           .cursor = cursor,
                           .player = 0,
                           .playback = false,
                           .away = away,
                           .commands = commands,
                           .unported = unported,
                           .panel = panel,
                           .cues = cues,
                           .panel_chose = chose,
                           .actions = actions,
                           .probes = probes};
    const std::string long_line(ChatMessage::TEXT_SIZE + 10, 'z');
    CHECK(send_line(context, line, long_line));
    REQUIRE(commands.size() == 1);
    CHECK(text_of(message_of(commands[0])).size() == ChatMessage::TEXT_SIZE - 1);
    CHECK_FALSE(send_line(context, line, ""));
}

TEST_CASE("the chat line's edges: no front end, a tiny line, the ends of words, a full paste") {
    ChatMatch chat;
    ChatLine& line = chat.chat();
    SECTION("no front end: the cursor moves, nothing pastes") {
        chat.match.input.set_chat_host(nullptr);
        line.text = "ab";
        CHECK(chat.tap(Key::RIGHT) == TYPED);
        CHECK(line.cursor == 1);
        CHECK(chat.tap(Key::END) == TYPED);
        chat.match.key(Key::LEFT_SHIFT, true);
        CHECK(chat.tap(Key::INSERT).empty());
    }

    SECTION("a line too narrow for anything shows from the cursor") {
        chat.host.line = 0;
        chat.type(U"ab");
        static_cast<void>(chat.frame());
        CHECK(line.first_shown == 2);
    }

    SECTION("a word to the right runs to the line's end") {
        line.text = "ab";
        chat.match.key(Key::LEFT_CTRL, true);
        CHECK(chat.tap(Key::RIGHT) == TYPED);
        CHECK(line.cursor == 2);
    }

    SECTION("a paste into a full line takes nothing") {
        line.text.assign(ChatLine::CAPACITY, 'a');
        line.cursor = ChatLine::CAPACITY;
        chat.host.copied = U"b";
        chat.match.key(Key::LEFT_SHIFT, true);
        CHECK(chat.tap(Key::INSERT).empty());
    }

    SECTION("a prefix that would carry the cursor past the line's end leaves it at the start") {
        line.peers[0] = {.name = "Al"};
        line.peer_count = 1;
        line.targets[0] = 0;
        line.text.assign(ChatLine::CAPACITY - 2, 'a');
        line.cursor = line.text.size();
        static_cast<void>(chat.tap(Key::F1));
        CHECK(line.text.size() == ChatLine::CAPACITY);
        CHECK(line.cursor == 0);
    }

    SECTION("a group's name without a space after it is kept") {
        line.targets[0] = ChatLine::FIRST_GROUP;
        line.text = "/red";
        static_cast<void>(chat.tap(Key::F1));
        CHECK(line.text == "/red /red");
    }
}

TEST_CASE("the panel's choice shuts the chat line") {
    InputMatch match;
    FakeHost host;
    ChatLine line;
    line.open = true;
    std::vector<wh::sim::Command> commands;
    bool away = true;
    std::vector<std::string_view> unported;
    std::vector<PanelCue> cues;
    bool chose = true;
    std::vector<LocalAction> actions;
    std::vector<wh::sim::PlacementProbe> probes;
    WeaponPanel panel;
    Cursor cursor;
    FocusStacks focus;
    Pointer pointer;
    ActionReader reader(EdgeModel::WA, wa_bindings());
    ProduceContext context{.match = match.state,
                           .devices = match.devices,
                           .reader = reader,
                           .pointer = pointer,
                           .focus = focus,
                           .cursor = cursor,
                           .player = 0,
                           .playback = false,
                           .away = away,
                           .commands = commands,
                           .unported = unported,
                           .panel = panel,
                           .cues = cues,
                           .panel_chose = chose,
                           .actions = actions,
                           .probes = probes};
    bool held = false;
    bool tracking = false;
    std::optional<std::uint32_t> ended;
    EngineInput engine{
        .chat = line, .camera_held = held, .camera_tracking = tracking, .slowdown_ended = ended, .host = &host};
    chat_frame(context, {}, engine);
    CHECK_FALSE(line.open);
    CHECK_FALSE(chose);
    CHECK_FALSE(away);
    CHECK(actions == std::vector<LocalAction>{CloseChat{}});
}
