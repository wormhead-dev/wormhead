// SPDX-License-Identifier: GPL-3.0-or-later
// The WormNET IRC lines the browse list and hosted games send and read.
#include <wh/protocol/wormnet/irc.hh>

#include <wormnet/text.hh>

#include <algorithm>
#include <format>

namespace wh::protocol::wormnet::irc {

namespace {

using text::is_digit;

constexpr std::string_view FALLBACK_NICK = "Worm";
constexpr std::string_view NICK_SYMBOLS = "[]\\`^{}|-_";
constexpr std::size_t NUMERIC_SIZE = 3;
// A topic's icon number and the bytes WA.exe skips before its text.
constexpr std::size_t TOPIC_SKIP = 3;
// The digits a count or an icon is read from: nine never overflow.
constexpr std::size_t MAX_NUMBER_DIGITS = 9;
constexpr int DECIMAL_BASE = 10;
constexpr int LAST_ATTEMPT = 9;
constexpr std::uint8_t FIRST_PRINTABLE = 0x20;

bool nick_letter(char letter) {
    const bool alphabetic = (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z');
    return alphabetic || is_digit(letter) || NICK_SYMBOLS.find(letter) != std::string_view::npos;
}

// The leading digits of `text` (up to nine) as a number, 0 when there are
// none.
std::int32_t leading_number(std::string_view text) {
    std::int32_t value = 0;

    for (std::size_t index = 0; index < text.size() && index < MAX_NUMBER_DIGITS && is_digit(text[index]); ++index) {
        value = value * DECIMAL_BASE + (text[index] - '0');
    }

    return value;
}

// Cuts the next space-separated word off `rest`.
std::string_view next_word(std::string_view& rest) {
    const std::size_t space = rest.find(' ');
    const std::string_view word = rest.substr(0, space);
    rest = space == std::string_view::npos ? std::string_view{} : rest.substr(space + 1);
    return word;
}

}  // namespace

bool join_refused(Numeric numeric) {
    switch (numeric) {
    case Numeric::NO_SUCH_CHANNEL:
    case Numeric::TOO_MANY_CHANNELS:
    case Numeric::CHANNEL_FULL:
    case Numeric::INVITE_ONLY_CHANNEL:
    case Numeric::BANNED_FROM_CHANNEL:
    case Numeric::BAD_CHANNEL_KEY:
        return true;
    default:
        return false;
    }
}

void LineReader::push(std::span<const std::uint8_t> bytes) { pending_.append(text::as_text(bytes)); }

std::optional<std::string> LineReader::next() {
    while (true) {
        const std::size_t end = pending_.find('\n', scanned_);
        if (end == std::string::npos) {
            // A line already too long is dropped as it arrives.
            if (pending_.size() > MAX_LINE_SIZE + 1) {
                overlong_ = true;
                pending_.clear();
            }

            scanned_ = pending_.size();
            return std::nullopt;
        }

        std::string line = pending_.substr(0, end);
        pending_.erase(0, end + 1);
        scanned_ = 0;

        if (line.ends_with('\r')) {
            line.pop_back();
        }

        const bool dropped = overlong_ || line.size() > MAX_LINE_SIZE;
        overlong_ = false;

        if (!dropped) {
            return line;
        }
    }
}

std::optional<Numeric> Message::numeric() const {
    if (command.size() != NUMERIC_SIZE || !std::ranges::all_of(command, is_digit)) {
        return std::nullopt;
    }

    return static_cast<Numeric>(leading_number(command));
}

std::string_view Message::parameter(std::size_t index) const {
    return index < parameters.size() ? std::string_view(parameters[index]) : std::string_view{};
}

std::optional<Message> parse_message(std::string_view line) {
    Message message;
    std::string_view rest = line;

    if (rest.starts_with(':')) {
        rest.remove_prefix(1);
        const std::string_view prefix = next_word(rest);
        message.source = std::string(prefix.substr(0, prefix.find_first_of("!@")));
    }

    rest = text::skip_spaces(rest);
    message.command = std::string(next_word(rest));

    if (message.command.empty()) {
        return std::nullopt;
    }

    rest = text::skip_spaces(rest);

    while (!rest.empty()) {
        if (rest.starts_with(':')) {
            message.parameters.emplace_back(rest.substr(1));
            break;
        }

        message.parameters.emplace_back(next_word(rest));
        rest = text::skip_spaces(rest);
    }

    return message;
}

std::string realname(const Identity& identity) {
    return std::format(":{} {} {} 3.8.1{}", identity.flag, std::min(identity.rank, MAX_RANK), identity.country,
                       http::edition_suffix(identity.edition));
}

std::string nick_from(std::string_view name) {
    std::string nick;

    for (const char letter : name) {
        const bool leading = nick.empty() && (is_digit(letter) || letter == '-');
        if (nick_letter(letter) && !leading && nick.size() < MAX_NICK_SIZE) {
            nick.push_back(letter);
        }
    }

    return nick.empty() ? std::string(FALLBACK_NICK) : nick;
}

std::string nick_attempt(std::string_view nick, int attempt) {
    std::string next(nick.substr(0, MAX_NICK_SIZE - 1));
    next.push_back(static_cast<char>('0' + std::clamp(attempt, 1, LAST_ATTEMPT)));
    return next;
}

std::string registration(std::string_view password, std::string_view nick, const Identity& identity) {
    return std::format("PASS {} \r\nNICK {} \r\nUSER Username hostname servername {} \r\n", password, nick,
                       realname(identity));
}

std::string nick_line(std::string_view nick) { return std::format("NICK {} \r\n", nick); }

std::string pong_line(const Message& ping) { return std::format("PONG {} \r\n", ping.parameter(0)); }

std::string list_line() { return "list\r\n"; }

std::string join_line(std::string_view channel) {
    return channel.starts_with('#') ? std::format("JOIN {}\r\n", channel) : std::format("JOIN #{}\r\n", channel);
}

std::string quit_line() { return "QUIT\r\n"; }

std::string hosting_quit_line(std::string_view game_name) {
    std::string safe;
    safe.reserve(game_name.size());

    for (const char byte : game_name) {
        if (static_cast<std::uint8_t>(byte) >= FIRST_PRINTABLE) {
            safe.push_back(byte);
        }
    }

    return std::format("QUIT :Hosting a game: {}\r\n", safe);
}

std::optional<ListedChannel> listed_channel(const Message& message) {
    if (message.numeric() != Numeric::LIST || message.parameter(1).empty()) {
        return std::nullopt;
    }

    ListedChannel channel;
    channel.name = std::string(message.parameter(1));
    channel.users = leading_number(message.parameter(2));

    const std::string_view topic = message.parameter(3);
    if (!topic.empty() && is_digit(topic.front())) {
        channel.icon = leading_number(topic);
        channel.topic = topic.size() > TOPIC_SKIP ? std::string(topic.substr(TOPIC_SKIP)) : std::string();
    } else {
        channel.topic = std::string(topic);
    }

    return channel;
}

}  // namespace wh::protocol::wormnet::irc
