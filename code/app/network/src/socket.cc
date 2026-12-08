// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/socket.hh>

#include <native_sockets.hh>

namespace wh::network {

void Socket::close() {
    if (open()) {
        native::close(release());
    }
}

}  // namespace wh::network
