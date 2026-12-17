// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/hidden_script.hh>

#include <wh/protocol/sha256.hh>
#include <wh/sim/command.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wh::match_engine {

namespace {

constexpr std::size_t WORD_BYTES = 4;
constexpr std::size_t COUNT_BYTES = 2;

void put(std::vector<std::uint8_t>& bytes, std::uint32_t value, std::size_t count) {
    for (std::size_t index = 0; index < count; ++index) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * index)));
    }
}

// Reads the bytes in order, and notes once they run short.
class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    std::uint32_t take(std::size_t count) {
        if (bytes_.size() < count) {
            short_ = true;
            bytes_ = {};
            return 0;
        }

        std::uint32_t value = 0;

        for (std::size_t index = 0; index < count; ++index) {
            value |= static_cast<std::uint32_t>(bytes_[index]) << (8 * index);
        }

        bytes_ = bytes_.subspan(count);
        return value;
    }

    // The next `count` bytes, as the words they fill; none when fewer are
    // left.
    std::vector<std::int32_t> words(std::size_t count) {
        if (bytes_.size() < count) {
            short_ = true;
            bytes_ = {};
            return {};
        }

        std::vector<std::int32_t> words((count + WORD_BYTES - 1) / WORD_BYTES);

        for (std::size_t index = 0; index < count; ++index) {
            std::int32_t& word = words[index / WORD_BYTES];
            const std::uint32_t byte = static_cast<std::uint32_t>(bytes_[index]) << (8 * (index % WORD_BYTES));
            word = static_cast<std::int32_t>(static_cast<std::uint32_t>(word) | byte);
        }

        bytes_ = bytes_.subspan(count);
        return words;
    }

    // Every byte was read, and no more.
    [[nodiscard]] bool whole() const { return !short_ && bytes_.empty(); }

    [[nodiscard]] bool short_of_bytes() const { return short_; }

private:
    std::span<const std::uint8_t> bytes_;
    bool short_ = false;
};

}  // namespace

std::vector<std::uint8_t> script_bytes(const HiddenScript& script) {
    std::vector<std::uint8_t> bytes;
    put(bytes, static_cast<std::uint32_t>(script.size()), WORD_BYTES);

    for (const std::vector<sim::Command>& step : script) {
        put(bytes, static_cast<std::uint32_t>(step.size()), COUNT_BYTES);

        for (const sim::Command& command : step) {
            const auto size = static_cast<std::size_t>(std::max(command.size, 0));
            put(bytes, static_cast<std::uint32_t>(command.id), WORD_BYTES);
            put(bytes, static_cast<std::uint32_t>(size), WORD_BYTES);

            // Its payload's bytes, zeros past its words.
            const std::size_t start = bytes.size();

            for (const std::int32_t word : command.payload) {
                put(bytes, static_cast<std::uint32_t>(word), WORD_BYTES);
            }

            bytes.resize(start + size);
        }
    }

    return bytes;
}

std::optional<HiddenScript> script_of(std::span<const std::uint8_t> bytes) {
    Reader reader(bytes);
    const std::uint32_t steps = reader.take(WORD_BYTES);
    HiddenScript script;

    for (std::uint32_t step = 0; step < steps && !reader.short_of_bytes(); ++step) {
        std::vector<sim::Command>& commands = script.emplace_back();
        const std::uint32_t count = reader.take(COUNT_BYTES);

        for (std::uint32_t index = 0; index < count && !reader.short_of_bytes(); ++index) {
            const auto id = static_cast<sim::MessageId>(reader.take(WORD_BYTES));
            const std::uint32_t size = reader.take(WORD_BYTES);
            commands.push_back({.id = id, .payload = reader.words(size), .size = static_cast<std::int32_t>(size)});
        }
    }

    if (!reader.whole()) {
        return std::nullopt;
    }

    return script;
}

protocol::Sha256 script_digest(std::uint32_t turn, std::uint8_t player, const HiddenSalt& salt,
                               std::span<const std::uint8_t> script) {
    std::vector<std::uint8_t> bytes;
    put(bytes, turn, WORD_BYTES);
    bytes.push_back(player);
    bytes.insert(bytes.end(), salt.begin(), salt.end());
    bytes.insert(bytes.end(), script.begin(), script.end());
    return protocol::sha256(bytes);
}

}  // namespace wh::match_engine
