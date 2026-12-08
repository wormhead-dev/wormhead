// SPDX-License-Identifier: GPL-3.0-or-later
#include <engine/chat.hh>

#include <wh/assets/text/language.hh>
#include <wh/controls/engine/chat_message.hh>
#include <wh/controls/engine/local_action.hh>
#include <wh/ids/ascii.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

namespace wh::controls {

namespace {

constexpr char SPACE = ' ';
constexpr char COMMAND_MARK = '/';
constexpr char32_t LINE_FEED = U'\n';
constexpr char32_t CARRIAGE_RETURN = U'\r';
// The character the text ring gives for Return (WM_CHAR 13).
constexpr char32_t RETURN_KEY = U'\r';
// Code points above the BMP have no internal character.
constexpr char32_t LAST_BMP = 0xFFFF;
constexpr std::uint8_t UNMAPPED = 0x7F;
constexpr std::string_view WHISPER_PREFIX = "/msg ";
// The F-keys' targets (actions CHAT_TARGET_1..12) and the groups' names.
constexpr std::array<std::string_view, ChatLine::GROUP_COUNT> GROUP_NAMES{"red",    "blue",    "green",
                                                                          "yellow", "magenta", "cyan"};
// The line's measure keeps two pixels clear.
constexpr std::int32_t LINE_MARGIN = 2;

[[nodiscard]] Action offset(Action first, std::size_t index) {
    return static_cast<Action>(std::to_underlying(first) + index);
}

[[nodiscard]] std::uint8_t internal_char(char32_t code_point) {
    if (code_point > LAST_BMP) {
        return UNMAPPED;
    }

    return assets::to_internal_char(static_cast<std::uint16_t>(code_point));
}

// The group a name is, or none.
[[nodiscard]] std::optional<std::int32_t> group_named(std::string_view name) {
    for (std::size_t index = 0; index < GROUP_NAMES.size(); ++index) {
        if (ids::equal_ignoring_case(GROUP_NAMES[index], name)) {
            return static_cast<std::int32_t>(index);
        }
    }

    return std::nullopt;
}

// The participant of an exact name, or none.
[[nodiscard]] std::optional<std::int32_t> peer_named(const ChatLine& chat, std::string_view name) {
    const std::size_t count = std::min(chat.peer_count, chat.peers.size());
    for (std::size_t index = 0; index < count; ++index) {
        if (chat.peers[index].name == name) {
            return static_cast<std::int32_t>(index);
        }
    }

    return std::nullopt;
}

// The words of a command line: spaces skipped before and after.
class Words {
public:
    explicit Words(std::string_view line) : line_(line) {}

    // The next word, empty at the line's end.
    [[nodiscard]] std::string_view next() {
        skip_spaces();
        const std::size_t start = position_;

        while (position_ < line_.size() && line_[position_] != SPACE) {
            ++position_;
        }

        const std::string_view word = line_.substr(start, position_ - start);
        skip_spaces();
        return word;
    }

    // What follows the words read.
    [[nodiscard]] std::string_view rest() const { return line_.substr(position_); }

private:
    void skip_spaces() {
        while (position_ < line_.size() && line_[position_] == SPACE) {
            ++position_;
        }
    }

    std::string_view line_;
    std::size_t position_ = 1;  // after the '/'
};

void push_message(ProduceContext& context, std::int32_t shown, std::int32_t to, std::string_view text) {
    ChatMessage message{.from = context.match.settings.local_player, .shown = shown, .to = to};
    const std::size_t length = std::min(text.size(), ChatMessage::TEXT_SIZE - 1);
    std::ranges::copy(text.substr(0, length), message.text.begin());
    context.push(message);
}

void report(ProduceContext& context, ChatStatusKind kind, std::string_view argument = {}) {
    context.actions.emplace_back(ChatStatus{.kind = kind, .argument = std::string(argument)});
}

// /inc, /unignore, /ex and /ignore: whom this machine listens to; every
// other participant without a name (for /ex too, as WA.exe does).
bool set_listening(ProduceContext& context, ChatLine& chat, Words& words, bool listen) {
    std::string_view name = words.next();
    const auto own = static_cast<std::size_t>(context.match.settings.local_player);
    if (name.empty()) {
        for (std::size_t index = 0; index < chat.listening.size(); ++index) {
            if (listen || index != own) {
                chat.listening[index] = true;
            }
        }

        return true;
    }
    while (!name.empty()) {
        const std::optional<std::int32_t> peer = peer_named(chat, name);
        if (!peer) {
            report(context, ChatStatusKind::UNKNOWN_PLAYER, name);
            return false;
        }

        if (listen || static_cast<std::size_t>(*peer) != own) {
            chat.listening[static_cast<std::size_t>(*peer)] = listen;
        }

        name = words.next();
    }

    return true;
}

bool send_command(ProduceContext& context, ChatLine& chat, std::string_view line) {
    Words words(line);
    const std::string_view command = words.next();
    if (command.empty()) {
        return false;
    }

    const std::int32_t own = context.match.settings.local_player;

    if (ids::equal_ignoring_case(command, "msg") || ids::equal_ignoring_case(command, "w")) {
        const std::string_view name = words.next();
        if (name.empty()) {
            report(context, ChatStatusKind::NO_PLAYER);
            return false;
        }

        const std::optional<std::int32_t> peer = peer_named(chat, name);
        if (!peer) {
            report(context, ChatStatusKind::UNKNOWN_PLAYER, name);
            return false;
        }

        if (words.rest().empty()) {
            report(context, ChatStatusKind::NO_MESSAGE);
            return false;
        }

        push_message(context, own, *peer, words.rest());
        ++chat.whispered;
        return true;
    }

    if (const std::optional<std::int32_t> group = group_named(command)) {
        if (((1U << static_cast<std::uint32_t>(*group)) & chat.groups) == 0) {
            report(context, ChatStatusKind::WRONG_GROUP);
            return false;
        }

        if (words.rest().empty()) {
            report(context, ChatStatusKind::NO_MESSAGE);
            return false;
        }

        push_message(context, own, ChatLine::FIRST_GROUP + *group, words.rest());
        ++chat.sent_to_groups;
        return true;
    }

    if (ids::equal_ignoring_case(command, "me") || ids::equal_ignoring_case(command, "anon")) {
        if (words.rest().empty()) {
            report(context, ChatStatusKind::NO_MESSAGE);
            return false;
        }

        if (ids::equal_ignoring_case(command, "me")) {
            push_message(context, own, std::to_underlying(ChatAudience::ACTION), words.rest());
            ++chat.sent;
        } else {
            push_message(context, std::to_underlying(ChatAudience::EVERYONE),
                         std::to_underlying(ChatAudience::EVERYONE), words.rest());
        }

        return true;
    }

    if (ids::equal_ignoring_case(command, "inc") || ids::equal_ignoring_case(command, "unignore")) {
        return set_listening(context, chat, words, true);
    }

    if (ids::equal_ignoring_case(command, "ex") || ids::equal_ignoring_case(command, "ignore")) {
        return set_listening(context, chat, words, false);
    }

    if (ids::equal_ignoring_case(command, "away") || ids::equal_ignoring_case(command, "afk")) {
        context.away = true;
        return true;
    }

    if (ids::equal_ignoring_case(command, "time")) {
        report(context, ChatStatusKind::LOCAL_TIME);
        return true;
    }

    constexpr std::array MAP_COMMANDS{"map", "mapshot", "smapshot", "snapmap", "savemap", "getmap"};

    if (std::ranges::any_of(MAP_COMMANDS,
                            [&](std::string_view name) { return ids::equal_ignoring_case(command, name); })) {
        context.actions.emplace_back(SaveMapSnapshot{});
        return true;
    }

    if (ids::equal_ignoring_case(command, "h2so4") || ids::equal_ignoring_case(command, "h2o")) {
        chat.acid_water = ids::equal_ignoring_case(command, "h2so4");
        return true;
    }

    if (ids::equal_ignoring_case(command, "boing")) {
        chat.boing_sound = !chat.boing_sound;
        report(context, ChatStatusKind::BOING_SOUND, chat.boing_sound ? "ON" : "OFF");
        return true;
    }

    if (ids::equal_ignoring_case(command, "arrows")) {
        chat.crate_finder = !chat.crate_finder;
        push_message(context, own, std::to_underlying(ChatAudience::ACTION),
                     chat.crate_finder ? "has turned on the crate finder feature of wkRubberWorm "
                                         "(http://worms2d.info/RubberWorm)."
                                       : "has turned off the crate finder.");
        ++chat.sent;
        return true;
    }

    report(context, ChatStatusKind::UNKNOWN_COMMAND);
    return false;
}

// An F-key with a target: Ctrl toggles listening to a participant, else the
// line's text takes the target's prefix ("/msg <name> " or "/<group> "), in
// place of one it has, or loses it when it is the same.
void target_key(ChatLine& chat, std::int32_t target, const ChatHost* host) {
    std::string_view text = chat.text;
    auto cursor = static_cast<std::ptrdiff_t>(chat.cursor);
    std::string_view rest = text;
    if (text.starts_with(WHISPER_PREFIX) && text.find(SPACE, WHISPER_PREFIX.size()) != std::string_view::npos) {
        const std::size_t after = text.find(SPACE, WHISPER_PREFIX.size()) + 1;
        rest = text.substr(after);
        cursor = std::max<std::ptrdiff_t>(cursor - static_cast<std::ptrdiff_t>(after), 0);
    } else if (text.starts_with(COMMAND_MARK) && text.find(SPACE, 1) != std::string_view::npos) {
        const std::size_t word_end = text.find(SPACE, 1);
        if (group_named(text.substr(1, word_end - 1))) {
            rest = text.substr(word_end + 1);
            cursor = std::max<std::ptrdiff_t>(cursor - static_cast<std::ptrdiff_t>(word_end + 1), 0);
        }
    }

    std::string prefix =
        target < ChatLine::FIRST_GROUP
            ? std::string(WHISPER_PREFIX) + chat.peers[static_cast<std::size_t>(target)].name + " "
            : "/" + std::string(GROUP_NAMES[static_cast<std::size_t>(target - ChatLine::FIRST_GROUP)]) + " ";
    if (text.starts_with(prefix)) {
        prefix.clear();
    }

    const std::string line = prefix + std::string(rest);
    set_text(chat, line);
    const std::ptrdiff_t moved = static_cast<std::ptrdiff_t>(prefix.size()) + cursor;

    // WA.exe also asks that it not be negative, which the cursor's clamp above
    // has seen to.
    if (std::cmp_not_equal(chat.cursor, moved) && std::cmp_less_equal(moved, chat.text.size())) {
        chat.cursor = static_cast<std::size_t>(moved);
        scroll_to_cursor(chat, host);
    }
}

// The line shut, its places given up.
void close_chat(ProduceContext& context, EngineInput& engine, bool away) {
    ChatLine& chat = engine.chat;
    context.panel_chose = false;
    // WA.exe drains the typed characters here too; the frame has read them all.
    chat.open = false;
    context.focus.keyboard.release(chat.keyboard);
    context.focus.pointer.release(chat.pointer);

    if (away) {
        context.away = false;
    }

    chat.start_request = false;
    context.actions.emplace_back(CloseChat{});
}

}  // namespace

bool insert_character(ChatLine& chat, std::uint8_t character, const ChatHost* host) {
    if (chat.text.size() == ChatLine::CAPACITY) {
        return false;
    }

    chat.text.insert(chat.cursor, 1, static_cast<char>(character));
    ++chat.cursor;
    scroll_to_cursor(chat, host);
    return true;
}

void scroll_to_cursor(ChatLine& chat, const ChatHost* host) {
    if (host == nullptr) {
        return;
    }

    const std::int32_t room = host->line_width() - LINE_MARGIN;

    while (chat.first_shown < chat.cursor &&
           host->width(std::string_view(chat.text).substr(chat.first_shown, chat.cursor - chat.first_shown)) > room) {
        ++chat.first_shown;
    }
}

bool backspace(ChatLine& chat) {
    if (chat.cursor == 0) {
        return false;
    }

    --chat.cursor;
    chat.text.erase(chat.cursor, 1);
    chat.first_shown = std::min(chat.first_shown, chat.cursor);
    return true;
}

bool delete_forward(ChatLine& chat) {
    if (chat.cursor == chat.text.size()) {
        return false;
    }

    chat.text.erase(chat.cursor, 1);
    return true;
}

bool word_left(ChatLine& chat) {
    if (chat.cursor == 0) {
        return false;
    }

    do {
        --chat.cursor;
    } while (chat.cursor > 0 && chat.text[chat.cursor - 1] != SPACE);
    chat.first_shown = std::min(chat.first_shown, chat.cursor);
    return true;
}

bool word_right(ChatLine& chat, const ChatHost* host) {
    if (chat.cursor == chat.text.size()) {
        return false;
    }

    do {
        ++chat.cursor;
    } while (chat.cursor < chat.text.size() && chat.text[chat.cursor - 1] != SPACE);
    scroll_to_cursor(chat, host);
    return true;
}

bool delete_word(ChatLine& chat) {
    if (chat.cursor == chat.text.size()) {
        return false;
    }

    bool was_space = false;
    while (!was_space && chat.cursor < chat.text.size()) {
        was_space = chat.text[chat.cursor] == SPACE;
        chat.text.erase(chat.cursor, 1);
    }

    return true;
}

bool backspace_word(ChatLine& chat) {
    if (chat.cursor == 0) {
        return false;
    }

    bool was_space = false;
    while (!was_space && chat.cursor > 0) {
        --chat.cursor;
        was_space = chat.text[chat.cursor] == SPACE;
        chat.text.erase(chat.cursor, 1);
    }

    chat.first_shown = std::min(chat.first_shown, chat.cursor);
    return true;
}

void set_text(ChatLine& chat, std::string_view text) {
    chat.text.clear();
    chat.cursor = 0;
    chat.first_shown = 0;
    const std::size_t end = std::min({text.find('\0'), text.size(), ChatLine::CAPACITY});
    chat.text.assign(text.substr(0, end));
}

bool send_line(ProduceContext& context, ChatLine& chat, std::string_view line) {
    if (line.empty()) {
        return false;
    }

    if (line.front() != COMMAND_MARK) {
        push_message(context, context.match.settings.local_player, std::to_underlying(ChatAudience::EVERYONE), line);
        ++chat.sent;
        return true;
    }

    return send_command(context, chat, line);
}

void chat_frame(ProduceContext& context, const EngineFrame& frame, EngineInput& engine) {
    ChatLine& chat = engine.chat;
    const ChatHost* host = engine.host;
    // The away flag as the frame found it (WA.exe reads it once).
    const bool away = context.away;
    // The sound to play: a key taken, or a character lost.
    std::optional<ChatCue> sound;

    while (const std::optional<char32_t> typed = context.devices.next_character()) {
        if (*typed == RETURN_KEY) {
            if (!away && send_line(context, chat, chat.text)) {
                set_text(chat, {});
            }

            continue;
        }

        if (host != nullptr && host->has_glyph(internal_char(*typed)) &&
            insert_character(chat, internal_char(*typed), host)) {
            sound = ChatCue::TYPED;
        }
    }

    chat_keys(context, frame, chat);

    if (context.held(Action::CLOSE_CHAT) || context.held(Action::NEXT_WORM) || context.panel_chose ||
        (chat.text.empty() && (context.held(Action::AIM_UP) || context.held(Action::AIM_DOWN) ||
                               context.held(Action::WALK_LEFT) || context.held(Action::WALK_RIGHT)))) {
        close_chat(context, engine, away);
        return;
    }

    for (std::size_t key = 0; key < ChatLine::TARGET_KEYS; ++key) {
        if (!context.pressed(offset(Action::CHAT_TARGET_1, key))) {
            continue;
        }

        const std::int32_t target = chat.targets[key];
        // The markers are a colour plus 16 (16..21); a target past the groups
        // names nothing.
        if (target < 0 || target >= ChatLine::FIRST_GROUP + ChatLine::GROUP_COUNT) {
            continue;
        }

        if (target < ChatLine::FIRST_GROUP) {
            const auto peer = static_cast<std::size_t>(target);
            if (peer >= std::min(chat.peer_count, chat.peers.size()) || !chat.peers[peer].connected) {
                continue;
            }

            if (context.held(Action::CHAT_TARGET_MODIFIER)) {
                chat.listening[peer] = !chat.listening[peer];
                sound = ChatCue::TYPED;
                continue;
            }
        }

        target_key(chat, target, host);
        sound = ChatCue::TYPED;
    }

    if (context.pressed(Action::TEXT_LEFT)) {
        if (chat.cursor != 0) {
            --chat.cursor;
            chat.first_shown = std::min(chat.first_shown, chat.cursor);
        }

        sound = ChatCue::TYPED;
    }

    if (context.pressed(Action::TEXT_RIGHT)) {
        if (chat.cursor != chat.text.size()) {
            ++chat.cursor;
            scroll_to_cursor(chat, host);
        }

        sound = ChatCue::TYPED;
    }

    if (context.pressed(Action::TEXT_BACKSPACE)) {
        static_cast<void>(backspace(chat));
        sound = ChatCue::DELETED;
    }

    if (context.pressed(Action::TEXT_DELETE)) {
        static_cast<void>(delete_forward(chat));
        sound = ChatCue::DELETED;
    }

    if (context.pressed(Action::TEXT_HOME)) {
        chat.first_shown = 0;
        chat.cursor = 0;
        sound = ChatCue::TYPED;
    }

    if (context.pressed(Action::TEXT_END)) {
        if (chat.cursor != chat.text.size()) {
            chat.cursor = chat.text.size();
            scroll_to_cursor(chat, host);
        }

        sound = ChatCue::TYPED;
    }

    if (context.pressed(Action::TEXT_WORD_LEFT)) {
        static_cast<void>(word_left(chat));
        sound = ChatCue::TYPED;
    }

    if (context.pressed(Action::TEXT_WORD_RIGHT)) {
        static_cast<void>(word_right(chat, host));
        sound = ChatCue::TYPED;
    }

    if (context.pressed(Action::TEXT_BACKSPACE_WORD)) {
        static_cast<void>(backspace_word(chat));
        sound = ChatCue::DELETED;
    }

    if (context.pressed(Action::TEXT_DELETE_WORD)) {
        static_cast<void>(delete_word(chat));
        sound = ChatCue::DELETED;
    }

    if (context.pressed(Action::TEXT_PASTE) && host != nullptr) {
        for (const char32_t code_point : host->clipboard()) {
            if (code_point == LINE_FEED || code_point == CARRIAGE_RETURN) {
                break;
            }

            const std::uint8_t character = internal_char(code_point);
            if (host->has_glyph(character) && insert_character(chat, character, host)) {
                sound = ChatCue::TYPED;
            }
        }
    }

    if (!sound && !context.held(Action::OPEN_CHAT)) {
        return;
    }

    if (away) {
        context.away = false;
    }

    chat.start_request = false;

    if (sound) {
        context.actions.emplace_back(ChatSound{.cue = *sound});
    }
}

}  // namespace wh::controls
