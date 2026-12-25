// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <span>

namespace wh::windows {

// Fills `out` from the operating system's cryptographic random generator
// (BCryptGenRandom with BCRYPT_USE_SYSTEM_PREFERRED_RNG).
[[nodiscard]] bool fill_random_bytes(std::span<std::uint8_t> out);

}  // namespace wh::windows
