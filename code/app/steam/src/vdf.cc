// SPDX-License-Identifier: GPL-3.0-or-later
#include <vdf.hh>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::steam {

namespace {

// Deeper than anything Steam writes; it keeps a broken file off the stack's end.
constexpr std::size_t MAX_DEPTH = 64;

char ascii_lower(char letter) {
    if (letter >= 'A' && letter <= 'Z') {
        return static_cast<char>(letter - 'A' + 'a');
    }

    return letter;
}

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    // The nodes up to the end, or at `depth` up to the brace that closes them.
    std::expected<std::vector<VDFNode>, std::string> block(std::size_t depth) {
        std::vector<VDFNode> nodes;
        while (true) {
            skip_space();
            if (at_end()) {
                if (depth > 0) {
                    return fail("a block has no closing brace");
                }

                return nodes;
            }

            if (peek() == '}') {
                if (depth == 0) {
                    return fail("a closing brace closes no block");
                }

                ++at_;
                return nodes;
            }

            auto key = quoted();
            if (!key) {
                return std::unexpected(std::move(key).error());
            }

            VDFNode value{.key = std::move(*key), .text = {}, .nodes = {}};
            skip_space();
            if (!at_end() && peek() == '{') {
                if (depth + 1 == MAX_DEPTH) {
                    return fail("the blocks nest too deep");
                }

                ++at_;
                auto inner = block(depth + 1);
                if (!inner) {
                    return inner;
                }

                value.nodes = std::move(*inner);
            } else {
                auto text = quoted();
                if (!text) {
                    return std::unexpected(std::move(text).error());
                }

                value.text = std::move(*text);
            }

            nodes.push_back(std::move(value));
        }
    }

private:
    [[nodiscard]] bool at_end() const { return at_ == text_.size(); }

    [[nodiscard]] char peek() const { return text_[at_]; }

    void skip_space() {
        while (!at_end()) {
            if (text_.substr(at_).starts_with("//")) {
                const std::size_t line_end = text_.find('\n', at_);
                at_ = line_end == std::string_view::npos ? text_.size() : line_end;
                continue;
            }

            const char letter = peek();
            if (letter != ' ' && letter != '\t' && letter != '\r' && letter != '\n') {
                return;
            }

            ++at_;
        }
    }

    std::expected<std::string, std::string> quoted() {
        if (at_end() || peek() != '"') {
            return fail("a key or a value isn't in quotes");
        }

        ++at_;
        std::string text;
        while (!at_end()) {
            const char letter = text_[at_++];
            if (letter == '"') {
                return text;
            }

            if (letter != '\\') {
                text.push_back(letter);
                continue;
            }

            if (at_end()) {
                break;
            }

            const char escaped = text_[at_++];
            if (escaped == '\\' || escaped == '"') {
                text.push_back(escaped);
            } else if (escaped == 'n') {
                text.push_back('\n');
            } else if (escaped == 't') {
                text.push_back('\t');
            } else {
                return fail("a backslash starts no escape");
            }
        }

        return fail("a quote isn't closed");
    }

    [[nodiscard]] std::unexpected<std::string> fail(std::string_view what) const {
        const auto lines = std::ranges::count(text_.substr(0, at_), '\n');
        return std::unexpected(std::format("line {}: {}", lines + 1, what));
    }

    std::string_view text_;
    std::size_t at_ = 0;
};

}  // namespace

std::expected<std::vector<VDFNode>, std::string> parse_vdf(std::string_view text) { return Reader(text).block(0); }

const VDFNode* find_node(std::span<const VDFNode> nodes, std::string_view key) {
    const auto found = std::ranges::find_if(nodes, [key](const VDFNode& value) {
        return std::ranges::equal(value.key, key,
                                  [](char left, char right) { return ascii_lower(left) == ascii_lower(right); });
    });
    return found == nodes.end() ? nullptr : &*found;
}

}  // namespace wh::steam
