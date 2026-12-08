// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/windows/registry.hh>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <catch2/catch_test_macros.hpp>

#include <format>
#include <string>
#include <string_view>

// NOLINTNEXTLINE(portability-restrict-system-includes): the test writes the key it reads
#include <windows.h>

using wh::windows::user_registry_text;

namespace {

// A key of the test's process alone. ctest runs each case in a process of
// its own, beside the others, so a key they shared would change under them.
// The keys sit under one key of their own, so a run killed before its test
// ended leaves its key where one delete takes all of them.
std::wstring own_key() { return std::format(L"Software\\wormlab\\wormhead-tests\\{}", GetCurrentProcessId()); }

// The process's key, gone again when the test ends as it should.
class TestKey {
public:
    TestKey() : name_(own_key()) { RegDeleteTreeW(HKEY_CURRENT_USER, name_.c_str()); }

    ~TestKey() { RegDeleteTreeW(HKEY_CURRENT_USER, name_.c_str()); }

    TestKey(const TestKey&) = delete;
    TestKey& operator=(const TestKey&) = delete;
    TestKey(TestKey&&) = delete;
    TestKey& operator=(TestKey&&) = delete;

    [[nodiscard]] const std::wstring& name() const { return name_; }

    [[nodiscard]] bool set(std::wstring_view value, std::wstring_view text) const {
        const std::wstring value_name(value);
        const std::wstring data(text);
        const auto bytes = static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t));
        return RegSetKeyValueW(HKEY_CURRENT_USER, name_.c_str(), value_name.c_str(), REG_SZ, data.c_str(), bytes) ==
               ERROR_SUCCESS;
    }

private:
    std::wstring name_;
};

}  // namespace

TEST_CASE("a value of the user's registry reads as its text", "[app]") {
    const TestKey key;
    REQUIRE(key.set(L"SteamPath", L"c:/gry/steam \u0142"));
    REQUIRE(key.set(L"Empty", L""));

    CHECK(user_registry_text(key.name(), L"SteamPath") == L"c:/gry/steam \u0142");
    CHECK(user_registry_text(key.name(), L"Empty") == L"");
}

TEST_CASE("a missing key or value is no text", "[app]") {
    const TestKey key;
    CHECK_FALSE(user_registry_text(key.name(), L"SteamPath").has_value());
    REQUIRE(key.set(L"Other", L"x"));
    CHECK_FALSE(user_registry_text(key.name(), L"SteamPath").has_value());
}
