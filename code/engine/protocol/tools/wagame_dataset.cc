// SPDX-License-Identifier: GPL-3.0-or-later
// Checks every .WAgame file in one or more directories with wh::protocol::wagame:
// the file reads and writes back byte for byte, its whole header chunk reads
// and writes back byte for byte (wagame_header.hh), and
// every command of its stream decodes in WA.exe's stream mode to the last
// byte and, in the newest format (the one WA.exe writes), encodes back to the
// same bytes. Files are checked on every core; a line per
// file and the totals are printed in name order. Exits 0 when every file
// passes.
//
//     wh-protocol-wagame-dataset <directory>...
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>

#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <print>
#include <ranges>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace commands = wh::protocol::commands;
namespace wagame = wh::protocol::wagame;

namespace {

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::vector<std::uint8_t> bytes;
    std::transform(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>(), std::back_inserter(bytes),
                   [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

struct Result {
    std::string failure;  // empty when the file passes
    std::uint16_t container_format = 0;
    std::int32_t mode = 0;
    std::map<unsigned, std::size_t> by_id;
    std::size_t commands = 0;
};

// Decodes the stream command by command and encodes each command again, so
// no file's commands are held at once (the Win32 tools have 2 GB).
Result check(const std::vector<std::uint8_t>& bytes) {
    Result result;
    const auto file = wagame::parse(bytes);
    if (!file) {
        result.failure = std::format("container error {} (WA.exe {})", static_cast<int>(file.error()),
                                     wagame::original_result(file.error()));
        return result;
    }

    result.container_format = file->container_format;

    if (wagame::write(*file) != bytes) {
        result.failure = "the container does not write back byte for byte";
        return result;
    }

    const auto header = wagame::parse_header(file->header, file->container_format);
    if (!header) {
        result.failure = std::format("header error {} (WA.exe {})", static_cast<int>(header.error()),
                                     wagame::original_result(header.error()));
        return result;
    }

    const auto written = wagame::write_header(*header);
    if (!written || *written != file->header) {
        result.failure = "the header chunk does not write back byte for byte";
        return result;
    }

    const auto stream = wagame::replay_stream(file->container_format, header->prefix);
    result.mode = stream.mode;
    const std::span<const std::uint8_t> body(file->body);
    std::array<std::uint8_t, 0x1000> scratch{};
    for (std::size_t offset = 0; offset < body.size();) {
        const auto decoded = commands::decode(body.subspan(offset), stream);
        if (!decoded) {
            result.failure = std::format("command stream error {} at byte {} of {}", static_cast<int>(decoded.error()),
                                         offset, body.size());
            return result;
        }

        // WA.exe's encoder writes only the newest format: older files decode, and
        // some of their commands (opcode 99 below format 17) are not written again.
        const auto encoded = commands::encode(decoded->command, stream, scratch);
        const auto original = body.subspan(offset, decoded->size);

        if (file->container_format == wagame::NEWEST_FORMAT &&
            (!encoded || !std::ranges::equal(std::span(scratch).first(*encoded), original))) {
            result.failure = std::format(
                "command {} at byte {} encodes back differently: {::02x} became {::02x}",
                static_cast<int>(decoded->command.id), offset, original,
                encoded ? std::span<const std::uint8_t>(scratch).first(*encoded) : std::span<const std::uint8_t>());
            return result;
        }

        ++result.by_id[static_cast<unsigned>(decoded->command.id)];
        ++result.commands;
        offset += decoded->size;
    }

    return result;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::println(std::cerr, "usage: wh-protocol-wagame-dataset <directory>...");
        return 2;
    }

    std::vector<std::filesystem::path> paths;

    for (int index = 1; index < argc; ++index) {
        for (const auto& entry : std::filesystem::directory_iterator(argv[index])) {
            if (entry.path().extension() == ".WAgame") {
                paths.push_back(entry.path());
            }
        }
    }

    std::ranges::sort(paths);

    std::vector<Result> results(paths.size());
    std::atomic<std::size_t> next{0};
    {
        const unsigned count = std::max(1U, std::thread::hardware_concurrency());
        std::vector<std::jthread> workers;
        workers.reserve(count);

        for (unsigned worker = 0; worker < count; ++worker) {
            workers.emplace_back([&] {
                for (std::size_t index = next++; index < paths.size(); index = next++) {
                    results[index] = check(read_file(paths[index]));
                }
            });
        }
    }

    int passed = 0;
    std::size_t commands = 0;
    std::map<unsigned, std::size_t> by_id;
    std::map<std::pair<std::uint16_t, std::int32_t>, int> by_format_and_mode;

    for (std::size_t index = 0; index < paths.size(); ++index) {
        const Result& result = results[index];
        const std::string name = paths[index].filename().string();
        if (!result.failure.empty()) {
            std::println("FAIL {}: {}", name, result.failure);
            continue;
        }

        ++passed;
        std::println("ok   {}", name);
        commands += result.commands;

        for (const auto& [id, count] : result.by_id) {
            by_id[id] += count;
        }

        ++by_format_and_mode[{result.container_format, result.mode}];
    }

    std::string formats;

    for (const auto& [key, count] : by_format_and_mode) {
        formats += std::format(" {}/{}:{}", key.first, key.second, count);
    }

    std::println("passing replays by container format/stream mode:{}", formats);
    std::string ids;

    for (const auto& [id, count] : by_id) {
        ids += std::format(" {}:{}", id, count);
    }

    std::println("{} of {} replays pass; {} commands; by id:{}", passed, paths.size(), commands, ids);
    return std::cmp_equal(passed, paths.size()) && !paths.empty() ? 0 : 1;
}
