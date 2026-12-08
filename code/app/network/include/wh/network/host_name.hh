// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace wh::network {

// This machine's name, which its own addresses are looked up by
// (NameLookup); empty when the system gives none. The system has it at
// hand, so nothing waits.
[[nodiscard]] std::string host_name();

}  // namespace wh::network
