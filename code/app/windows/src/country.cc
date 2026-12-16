// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/windows/country.hh>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <array>
#include <cstddef>
#include <string>

// NOLINTNEXTLINE(portability-restrict-system-includes): this library is the app's way into Windows
#include <windows.h>

namespace wh::windows {

namespace {

constexpr std::size_t ISO2_BUFFER_SIZE = 4;
// Two ASCII letters plus the terminating NUL that GetGeoInfoW counts.
constexpr int ISO2_WRITTEN_LENGTH = 3;

bool is_ascii_letter(wchar_t letter) {
    return (letter >= L'A' && letter <= L'Z') || (letter >= L'a' && letter <= L'z');
}

}  // namespace

std::string user_country() {
    const GEOID geo = GetUserGeoID(GEOCLASS_NATION);
    if (geo == GEOID_NOT_AVAILABLE) {
        return {};
    }

    std::array<wchar_t, ISO2_BUFFER_SIZE> code{};
    const int written = GetGeoInfoW(geo, GEO_ISO2, code.data(), static_cast<int>(code.size()), 0);
    if (written != ISO2_WRITTEN_LENGTH || !is_ascii_letter(code[0]) || !is_ascii_letter(code[1])) {
        return {};
    }

    return {static_cast<char>(code[0]), static_cast<char>(code[1])};
}

}  // namespace wh::windows
