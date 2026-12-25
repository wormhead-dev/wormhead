// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/windows/random.hh>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

// NOLINTNEXTLINE(portability-restrict-system-includes): this library is the app's way into Windows
#include <windows.h>
// NOLINTNEXTLINE(portability-restrict-system-includes): this library is the app's way into Windows
#include <bcrypt.h>

namespace wh::windows {

bool fill_random_bytes(std::span<std::uint8_t> out) {
    std::size_t offset = 0;
    while (offset < out.size()) {
        const std::size_t remaining = out.size() - offset;
        const std::size_t step = std::min<std::size_t>(remaining, std::numeric_limits<ULONG>::max());
        const NTSTATUS status =
            BCryptGenRandom(nullptr, out.data() + offset, static_cast<ULONG>(step), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        if (!BCRYPT_SUCCESS(status)) {
            return false;
        }

        offset += step;
    }

    return true;
}

}  // namespace wh::windows
