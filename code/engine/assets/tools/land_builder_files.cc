// SPDX-License-Identifier: GPL-3.0-or-later
// Runs wh-assets' land.dat writer and builder on files from a WA game
// folder, for code/engine/assets/tools/check_land_builder.py, which keeps the
// expected hashes (C++ has no SHA-256 to hand). Each line of the case file
// is one case, its fields separated by tabs (a path may hold spaces):
//
//     roundtrip LAND.DAT OUTPUT
//         read_land with a fresh PaletteRegistry(1, 255), write_land, and
//         write the result to OUTPUT
//     build MAP.THM SPAWN_LIMIT QUOTA_RAISES WATER_CAP OUTPUT
//         build_land_file on a .thm (a replay's map block), with the theme
//         archive from the game folder; WATER_CAP "-" for none
//
// Prints one line per case ("ok" and the spawn point count, or the error)
// and exits 1 when any case fails.
//
//     wh-assets-land-builder WA CASES.TXT
#include <wh/assets/dir_archive.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <print>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace assets = wh::assets;

namespace {

std::optional<std::vector<std::uint8_t>> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> bytes;
    std::transform(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>(), std::back_inserter(bytes),
                   [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

bool write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);

    for (const std::uint8_t byte : bytes) {
        file.put(static_cast<char>(byte));
    }

    return static_cast<bool>(file);
}

std::optional<std::int32_t> number(const std::string& text) {
    std::int32_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);

    if (error != std::errc() || end != text.data() + text.size()) {
        return std::nullopt;
    }

    return value;
}

// WA.exe's relative path, under the game folder.
std::filesystem::path game_path(const std::filesystem::path& game, std::string relative) {
    std::ranges::replace(relative, '\\', '/');
    return game / relative;
}

std::string roundtrip(const std::string& input, const std::string& output) {
    const auto file = read_file(input);
    if (!file) {
        return "cannot read " + input;
    }

    assets::PaletteRegistry registry(1, 255);
    const auto land = assets::read_land(*file, registry);
    if (!land) {
        return std::format("read_land error {}", static_cast<int>(land.error().error));
    }

    const auto written = assets::write_land(*land, registry);
    if (!written) {
        return std::format("write_land error {}", static_cast<int>(written.error()));
    }

    if (!write_file(output, *written)) {
        return "cannot write " + output;
    }

    return std::format("ok {} spawn points, {} bytes, {}", land->spawn_points.size(), written->size(),
                       *written == *file ? "same bytes" : "DIFFERENT BYTES");
}

std::string build(const std::filesystem::path& game, const std::vector<std::string>& words) {
    const auto map_bytes = read_file(words[1]);
    if (!map_bytes) {
        return "cannot read " + words[1];
    }

    const auto map = assets::read_thm(*map_bytes);
    if (!map) {
        return std::format("read_thm error {}", static_cast<int>(map.error().error));
    }

    const auto limit = number(words[2]);
    const auto raises = number(words[3]);
    const auto cap = words[4] == "-" ? std::optional<std::int32_t>(0) : number(words[4]);
    if (!limit || !raises || !cap) {
        return "bad numbers";
    }

    assets::LandLimits limits;
    limits.spawn_limit = static_cast<std::uint16_t>(*limit);
    limits.quota_raises_spawn_limit = *raises != 0;

    if (words[4] != "-") {
        limits.water_percent_cap = *cap;
    }

    const auto archive_path = assets::land_level_archive_path(map->type, map->header.terrain().index);
    if (!archive_path) {
        return "unknown terrain";
    }

    auto archive_bytes = read_file(game_path(game, *archive_path));
    if (!archive_bytes) {
        return "cannot read " + *archive_path;
    }

    const auto archive = assets::DirArchive::open(std::move(*archive_bytes));
    if (!archive) {
        return "bad archive " + *archive_path;
    }

    const auto land = assets::build_land_file(*map, limits, {.level = *archive});
    if (!land) {
        return std::format("build error {} {}", static_cast<int>(land.error().error), land.error().detail);
    }

    if (!write_file(words[5], *land)) {
        return "cannot write " + words[5];
    }

    return std::format("ok {} bytes", land->size());
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::println(std::cerr, "usage: wh-assets-land-builder GAME_DIR CASES.TXT");
        return 2;
    }

    const std::filesystem::path game = argv[1];
    std::ifstream cases(argv[2]);
    int failures = 0;
    for (std::string line; std::getline(cases, line);) {
        if (line.empty()) {
            continue;
        }

        std::vector<std::string> words;

        for (const auto field : std::views::split(line, '\t')) {
            words.emplace_back(field.begin(), field.end());
        }

        std::string result;
        if (words.size() == 3 && words[0] == "roundtrip") {
            result = roundtrip(words[1], words[2]);
        } else if (words.size() == 6 && words[0] == "build") {
            result = build(game, words);
        } else {
            result = "bad case";
        }

        if (!result.starts_with("ok") || result.ends_with("DIFFERENT BYTES")) {
            ++failures;
        }

        std::println("{}: {}", line, result);
    }

    std::println("{} failures", failures);
    return failures == 0 ? 0 : 1;
}
