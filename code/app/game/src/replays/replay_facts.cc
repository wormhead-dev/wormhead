// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/replays/replay_facts.hh>

#include <files/file_bytes.hh>

#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/commands.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/utils/windows_1252.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

namespace wagame = protocol::wagame;

constexpr std::int32_t OLDEST_LOGIC_VERSION = 33;

constexpr std::size_t WORD_BYTES = 2;
constexpr std::size_t DWORD_BYTES = 4;
constexpr unsigned BYTE_BITS = 8;

std::uint8_t byte_of(char unit) { return static_cast<std::uint8_t>(unit); }

std::optional<std::vector<std::uint8_t>> read_bytes(std::ifstream& stream, std::size_t count) {
    std::string text(count, '\0');
    if (!stream.read(text.data(), static_cast<std::streamsize>(count))) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> bytes(count);
    std::ranges::transform(text, bytes.begin(), byte_of);
    return bytes;
}

// A little-endian number of `count` bytes.
std::optional<std::uint32_t> read_number(std::ifstream& stream, std::size_t count) {
    const auto bytes = read_bytes(stream, count);
    if (!bytes) {
        return std::nullopt;
    }

    std::uint32_t number = 0;
    for (std::size_t index = count; index-- > 0;) {
        number = (number << BYTE_BITS) | static_cast<std::uint32_t>((*bytes)[index]);
    }

    return number;
}

std::span<const std::uint8_t> name_bytes(const wagame::RawName& name) { return name; }

template <std::size_t MAX>
std::span<const std::uint8_t> name_bytes(const wagame::CountedString<MAX>& name) {
    return name.bytes;
}

std::vector<ReplayTeam> teams_of(const wagame::Header& header) {
    std::vector<ReplayTeam> teams;
    for (const auto& slot : header.teams) {
        if (!slot) {
            continue;
        }

        teams.push_back({
            .name = std::visit([](const auto& name) { return utils::utf8_from_windows_1252(name_bytes(name)); },
                               slot->name),
            .alliance = slot->alliance,
            .worms = slot->worm_count,
        });
    }

    return teams;
}

// The frame ends counted one command at a time: the whole list of a long
// match's commands takes far longer to build than to count.
std::optional<std::uint64_t> length_ms_of(const wagame::File& file, const wagame::HeaderSummary& prefix) {
    if (wagame::engine_runs_frames(file.container_format, prefix)) {
        return std::nullopt;
    }

    const protocol::commands::Stream stream = wagame::replay_stream(file.container_format, prefix);
    std::span<const std::uint8_t> rest = file.body;
    std::uint64_t frames = 0;
    while (!rest.empty()) {
        const auto decoded = protocol::commands::decode(rest, stream);
        if (!decoded) {
            return std::nullopt;
        }

        if (decoded->command.id == protocol::commands::Id::FRAME_END) {
            ++frames;
        }

        rest = rest.subspan(decoded->size);
    }

    return frames * static_cast<std::uint64_t>(sim::FRAME_MS);
}

}  // namespace

bool too_old(std::int32_t logic_version) { return logic_version < OLDEST_LOGIC_VERSION; }

std::optional<ReplayFacts> read_replay_facts(const std::filesystem::path& file) {
    const auto bytes = file_bytes(file);
    if (!bytes) {
        return std::nullopt;
    }

    const auto parsed = wagame::parse(*bytes);
    if (!parsed) {
        return std::nullopt;
    }

    const auto header = wagame::parse_header(parsed->header, parsed->container_format);
    if (!header) {
        return std::nullopt;
    }

    return ReplayFacts{
        .logic_version = header->prefix.logic_version,
        .made_by_3_8_1 = header->build_stamp && header->build_stamp->build() == match_setup::BUILD_STAMP_3_8_1.build(),
        .wormhead = parsed->container_format == wagame::WORMHEAD_FORMAT,
        .teams = teams_of(*header),
        .length_ms = length_ms_of(*parsed, header->prefix),
    };
}

std::optional<std::int32_t> read_logic_version(const std::filesystem::path& file) {
    std::error_code error;
    const std::uintmax_t file_size = std::filesystem::file_size(file, error);
    std::ifstream stream(file, std::ios::binary);
    if (error || !stream) {
        return std::nullopt;
    }

    const auto magic = read_number(stream, WORD_BYTES);
    const auto format = read_number(stream, WORD_BYTES);
    if (!magic || *magic != wagame::MAGIC || !format) {
        return std::nullopt;
    }

    // A seek past the end fails the next read.
    const auto descriptor_size = read_number(stream, DWORD_BYTES);
    if (!descriptor_size) {
        return std::nullopt;
    }

    stream.seekg(static_cast<std::streamoff>(*descriptor_size), std::ios::cur);

    // A size past the file's end is a broken file, not one to make room for.
    const auto header_size = read_number(stream, DWORD_BYTES);
    if (!header_size || *header_size > file_size) {
        return std::nullopt;
    }

    const auto header = read_bytes(stream, *header_size);
    if (!header) {
        return std::nullopt;
    }

    const auto prefix = wagame::summarize(*header, static_cast<std::uint16_t>(*format));
    if (!prefix) {
        return std::nullopt;
    }

    return prefix->logic_version;
}

}  // namespace wh::game
