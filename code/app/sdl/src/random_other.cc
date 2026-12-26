// SPDX-License-Identifier: GPL-3.0-or-later
#include <random_platform.hh>

#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#include <cstdlib>
#elif defined(__linux__)
#include <cerrno>
#include <sys/random.h>
#include <sys/types.h>
#else
#include <algorithm>
#include <cstring>
#include <random>
#endif

#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::sdl {

bool fill_system_random_bytes(std::span<std::uint8_t> out) {
    if (out.empty()) {
        return true;
    }

#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    arc4random_buf(out.data(), out.size());
    return true;
#elif defined(__linux__)
    std::size_t offset = 0;
    while (offset < out.size()) {
        const ssize_t got = getrandom(out.data() + offset, out.size() - offset, 0U);
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }

            return false;
        }

        if (got == 0) {
            return false;
        }

        offset += static_cast<std::size_t>(got);
    }

    return true;
#else
    try {
        std::random_device device;
        std::size_t offset = 0;
        while (offset < out.size()) {
            const unsigned int value = device();
            const std::size_t chunk = std::min(out.size() - offset, sizeof(value));
            std::memcpy(out.data() + offset, &value, chunk);
            offset += chunk;
        }

        return true;
    } catch (...) {
        return false;
    }
#endif
}

}  // namespace wh::sdl
