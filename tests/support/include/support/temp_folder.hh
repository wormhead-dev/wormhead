// SPDX-License-Identifier: GPL-3.0-or-later
// A folder of the tests' own under the system's temporary folder, named
// `prefix` and a random number, made empty and removed with everything in
// it at the end.
#pragma once

#include <support/unique_name.hh>

#include <filesystem>
#include <string_view>
#include <system_error>

namespace wh::testing {

class TempFolder {
public:
    explicit TempFolder(std::string_view prefix) : root_(std::filesystem::temp_directory_path() / unique_name(prefix)) {
        std::filesystem::create_directories(root_);
    }

    ~TempFolder() {
        std::error_code error;
        std::filesystem::remove_all(root_, error);
    }

    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;
    TempFolder(TempFolder&&) = delete;
    TempFolder& operator=(TempFolder&&) = delete;

    [[nodiscard]] const std::filesystem::path& root() const { return root_; }

private:
    std::filesystem::path root_;
};

}  // namespace wh::testing
