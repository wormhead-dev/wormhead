// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/steam/app_folders.hh>

#include <vdf.hh>

#include <wh/utils/utf8.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace wh::steam {

namespace {

std::optional<std::string> read_text(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        return std::nullopt;
    }

    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

std::optional<std::vector<VDFNode>> read_vdf(const std::filesystem::path& file) {
    const std::optional<std::string> text = read_text(file);
    if (!text) {
        return std::nullopt;
    }

    auto nodes = parse_vdf(*text);
    if (!nodes) {
        spdlog::warn("Steam's {}: {}", file.filename().string(), nodes.error());
        return std::nullopt;
    }

    return std::move(*nodes);
}

bool is_number(std::string_view text) {
    return !text.empty() && std::ranges::all_of(text, [](char letter) { return letter >= '0' && letter <= '9'; });
}

// The Steam folder, then the libraries its libraryfolders.vdf lists: a
// numbered block's "path", or in files from before 2021 the number's text.
std::vector<std::filesystem::path> libraries(const std::filesystem::path& steam) {
    std::vector<std::filesystem::path> found{steam};
    const auto nodes = read_vdf(steam / "steamapps" / "libraryfolders.vdf");
    const VDFNode* list = nodes ? find_node(*nodes, "libraryfolders") : nullptr;
    if (list == nullptr) {
        return found;
    }

    for (const VDFNode& library : list->nodes) {
        if (const VDFNode* path = find_node(library.nodes, "path"); path != nullptr) {
            found.push_back(utils::utf8_path(path->text));
        } else if (is_number(library.key) && !library.text.empty()) {
            found.push_back(utils::utf8_path(library.text));
        }
    }

    return found;
}

// Where the library's app manifest says Steam installed the app.
std::optional<std::filesystem::path> app_in(const std::filesystem::path& library, std::uint32_t app_id) {
    const std::filesystem::path apps = library / "steamapps";
    const auto nodes = read_vdf(apps / std::format("appmanifest_{}.acf", app_id));
    const VDFNode* state = nodes ? find_node(*nodes, "AppState") : nullptr;
    const VDFNode* folder = state != nullptr ? find_node(state->nodes, "installdir") : nullptr;
    if (folder == nullptr || folder->text.empty()) {
        return std::nullopt;
    }

    std::filesystem::path app = apps / "common" / utils::utf8_path(folder->text);
    std::error_code error;
    if (!std::filesystem::is_directory(app, error)) {
        return std::nullopt;
    }

    return app;
}

}  // namespace

std::vector<std::filesystem::path> app_folders(std::span<const std::filesystem::path> install_folders,
                                               std::uint32_t app_id) {
    std::vector<std::filesystem::path> found;
    for (const std::filesystem::path& steam : install_folders) {
        for (const std::filesystem::path& library : libraries(steam)) {
            if (auto app = app_in(library, app_id)) {
                found.push_back(std::move(*app));
            }
        }
    }

    return found;
}

}  // namespace wh::steam
