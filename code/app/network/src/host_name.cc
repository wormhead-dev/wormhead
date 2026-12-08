// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/host_name.hh>

#include <native_sockets.hh>

#include <string>

namespace wh::network {

std::string host_name() { return native::host_name(); }

}  // namespace wh::network
