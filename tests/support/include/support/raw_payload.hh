// SPDX-License-Identifier: GPL-3.0-or-later
// A payload from raw words, for tests that hand a handler the words WA.exe
// would (a command from a replay, a message as WA.exe builds it), so the
// handler's own decode is checked against them and not against itself.
#pragma once

#include <wh/sim/messages/payload.hh>

#include <algorithm>
#include <cstdint>
#include <initializer_list>

namespace wh::sim {

[[nodiscard]] inline Payload payload_of(std::initializer_list<std::int32_t> words) {
    Payload payload{};
    std::ranges::copy(words, payload.begin());
    return payload;
}

}  // namespace wh::sim
