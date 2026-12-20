// SPDX-License-Identifier: GPL-3.0-or-later
#include <update/release_json.hh>

#include <cstddef>
#include <string>
#include <string_view>

namespace wh::app {

namespace {

constexpr int MOST_DEPTH = 64;

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    void skip_space() {
        while (at_ < text_.size() &&
               (text_[at_] == ' ' || text_[at_] == '\t' || text_[at_] == '\r' || text_[at_] == '\n')) {
            ++at_;
        }
    }

    [[nodiscard]] bool finished() const { return at_ == text_.size(); }

    [[nodiscard]] bool parse_object(std::string_view wanted, std::optional<std::string>* found, int depth) {
        if (depth > MOST_DEPTH || !take('{')) {
            return false;
        }
        skip_space();
        if (take('}')) {
            return true;
        }
        bool seen_wanted = false;
        while (true) {
            skip_space();
            std::string key;
            if (!parse_string(key)) {
                return false;
            }
            skip_space();
            if (!take(':')) {
                return false;
            }
            skip_space();
            const bool wanted_here = depth == 0 && !wanted.empty() && key == wanted;
            if (wanted_here) {
                if (seen_wanted) {
                    return false;
                }
                seen_wanted = true;
            }
            std::optional<std::string> value;
            if (!parse_value(wanted_here ? &value : nullptr, depth)) {
                return false;
            }
            if (wanted_here && value) {
                *found = std::move(value);
            }
            skip_space();
            if (take('}')) {
                return true;
            }
            if (!take(',')) {
                return false;
            }
        }
    }

private:
    bool take(char c) {
        if (at_ < text_.size() && text_[at_] == c) {
            ++at_;
            return true;
        }
        return false;
    }

    [[nodiscard]] bool parse_value(std::optional<std::string>* string_out, int depth) {
        if (depth > MOST_DEPTH || at_ >= text_.size()) {
            return false;
        }
        const char c = text_[at_];
        if (c == '"') {
            std::string string;
            if (!parse_string(string)) {
                return false;
            }
            if (string_out != nullptr) {
                *string_out = std::move(string);
            }
            return true;
        }
        if (c == '{') {
            return parse_object({}, nullptr, depth + 1);
        }
        if (c == '[') {
            return parse_array(depth + 1);
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parse_number();
        }
        if (text_.substr(at_, 4) == "true") {
            at_ += 4;
            return true;
        }
        if (text_.substr(at_, 5) == "false") {
            at_ += 5;
            return true;
        }
        if (text_.substr(at_, 4) == "null") {
            at_ += 4;
            return true;
        }
        return false;
    }

    [[nodiscard]] bool parse_array(int depth) {
        if (depth > MOST_DEPTH || !take('[')) {
            return false;
        }
        skip_space();
        if (take(']')) {
            return true;
        }
        while (true) {
            skip_space();
            if (!parse_value(nullptr, depth)) {
                return false;
            }
            skip_space();
            if (take(']')) {
                return true;
            }
            if (!take(',')) {
                return false;
            }
        }
    }

    [[nodiscard]] bool parse_number() {
        static_cast<void>(take('-'));
        if (at_ >= text_.size()) {
            return false;
        }
        if (text_[at_] == '0') {
            ++at_;
        } else if (text_[at_] >= '1' && text_[at_] <= '9') {
            while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') {
                ++at_;
            }
        } else {
            return false;
        }
        if (at_ < text_.size() && text_[at_] == '.') {
            ++at_;
            if (at_ >= text_.size() || text_[at_] < '0' || text_[at_] > '9') {
                return false;
            }
            while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') {
                ++at_;
            }
        }
        if (at_ < text_.size() && (text_[at_] == 'e' || text_[at_] == 'E')) {
            ++at_;
            if (at_ < text_.size() && (text_[at_] == '+' || text_[at_] == '-')) {
                ++at_;
            }
            if (at_ >= text_.size() || text_[at_] < '0' || text_[at_] > '9') {
                return false;
            }
            while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') {
                ++at_;
            }
        }
        return true;
    }

    [[nodiscard]] bool read_hex4(unsigned int& code) {
        if (at_ + 4 > text_.size()) {
            return false;
        }
        code = 0;
        for (int i = 0; i < 4; ++i) {
            const char digit = text_[at_++];
            code <<= 4;
            if (digit >= '0' && digit <= '9') {
                code |= static_cast<unsigned int>(digit - '0');
            } else if (digit >= 'a' && digit <= 'f') {
                code |= static_cast<unsigned int>(digit - 'a' + 10);
            } else if (digit >= 'A' && digit <= 'F') {
                code |= static_cast<unsigned int>(digit - 'A' + 10);
            } else {
                return false;
            }
        }
        return true;
    }

    static void append_code(std::string& out, unsigned int code) {
        if (code <= 0x7FU) {
            out.push_back(static_cast<char>(code));
        } else if (code <= 0x7FFU) {
            out.push_back(static_cast<char>(0xC0U | (code >> 6)));
            out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
        } else if (code <= 0xFFFFU) {
            out.push_back(static_cast<char>(0xE0U | (code >> 12)));
            out.push_back(static_cast<char>(0x80U | ((code >> 6) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
        } else {
            out.push_back(static_cast<char>(0xF0U | (code >> 18)));
            out.push_back(static_cast<char>(0x80U | ((code >> 12) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | ((code >> 6) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
        }
    }

    [[nodiscard]] bool raw_utf8(std::string& out) {
        const std::size_t start = at_;
        const auto lead = static_cast<unsigned char>(text_[at_]);
        int extra = 0;
        unsigned int code = 0;
        unsigned int least = 0;
        if ((lead & 0xE0U) == 0xC0U) {
            extra = 1;
            code = lead & 0x1FU;
            least = 0x80U;
        } else if ((lead & 0xF0U) == 0xE0U) {
            extra = 2;
            code = lead & 0x0FU;
            least = 0x800U;
        } else if ((lead & 0xF8U) == 0xF0U) {
            extra = 3;
            code = lead & 0x07U;
            least = 0x10000U;
        } else {
            return false;
        }
        if (at_ + 1 + static_cast<std::size_t>(extra) > text_.size()) {
            return false;
        }
        ++at_;
        for (int i = 0; i < extra; ++i) {
            const auto next = static_cast<unsigned char>(text_[at_++]);
            if ((next & 0xC0U) != 0x80U) {
                return false;
            }
            code = (code << 6U) | (next & 0x3FU);
        }
        if (code < least || code > 0x10FFFFU || (code >= 0xD800U && code <= 0xDFFFU)) {
            return false;
        }
        out.append(text_.substr(start, at_ - start));
        return true;
    }

    [[nodiscard]] bool parse_string(std::string& out) {
        if (!take('"')) {
            return false;
        }
        while (at_ < text_.size()) {
            const char c = text_[at_];
            if (c == '"') {
                ++at_;
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20) {
                return false;
            }
            if (static_cast<unsigned char>(c) >= 0x80) {
                if (!raw_utf8(out)) {
                    return false;
                }
                continue;
            }
            ++at_;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (at_ >= text_.size()) {
                return false;
            }
            const char escape = text_[at_++];
            switch (escape) {
            case '"':
            case '\\':
            case '/':
                out.push_back(escape);
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u': {
                unsigned int code = 0;
                if (!read_hex4(code)) {
                    return false;
                }
                if (code >= 0xDC00U && code <= 0xDFFFU) {
                    return false;
                }
                if (code >= 0xD800U && code <= 0xDBFFU) {
                    if (at_ + 2 > text_.size() || text_[at_] != '\\' || text_[at_ + 1] != 'u') {
                        return false;
                    }
                    at_ += 2;
                    unsigned int low = 0;
                    if (!read_hex4(low) || low < 0xDC00U || low > 0xDFFFU) {
                        return false;
                    }
                    code = 0x10000U + ((code - 0xD800U) << 10U) + (low - 0xDC00U);
                }
                append_code(out, code);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }

    std::string_view text_;
    std::size_t at_ = 0;
};

}  // namespace

std::optional<std::string> json_top_level_string(std::string_view json, std::string_view key) {
    Parser parser(json);
    parser.skip_space();
    std::optional<std::string> found;
    if (!parser.parse_object(key, &found, 0)) {
        return std::nullopt;
    }
    parser.skip_space();
    if (!parser.finished()) {
        return std::nullopt;
    }
    return found;
}

}  // namespace wh::app
