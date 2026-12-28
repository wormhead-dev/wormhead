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
// Two characters plus the terminating NUL that GetGeoInfoW counts.
constexpr int ISO2_WRITTEN_LENGTH = 3;

// The last character a char holds on every code page.
constexpr wchar_t LAST_ASCII = L'\x7F';

}  // namespace

std::string user_country() {
    const GEOID geo = GetUserGeoID(GEOCLASS_NATION);
    if (geo == GEOID_NOT_AVAILABLE) {
        return {};
    }

    std::array<wchar_t, ISO2_BUFFER_SIZE> code{};
    const int written = GetGeoInfoW(geo, GEO_ISO2, code.data(), static_cast<int>(code.size()), 0);
    if (written != ISO2_WRITTEN_LENGTH || code[0] > LAST_ASCII || code[1] > LAST_ASCII) {
        return {};
    }

    return {static_cast<char>(code[0]), static_cast<char>(code[1])};
}

}  // namespace wh::windows
