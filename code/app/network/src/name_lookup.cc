// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/name_lookup.hh>

#include <native_sockets.hh>

#include <system_error>
#include <thread>  // NOLINT(portability-restrict-system-includes): the lookup's thread, which nothing joins
#include <utility>

namespace wh::network {

NameLookup::NameLookup(std::string&& host) : answer_(std::make_shared<Answer>()) {
    try {
        std::thread([answer = answer_, name = std::move(host)] {
            answer->addresses = native::resolve(name);
            answer->done.store(true, std::memory_order_release);
        }).detach();
    } catch (const std::system_error&) {
        // The system has no thread to give: the host is not found.
        answer_->done.store(true, std::memory_order_release);
    }
}

}  // namespace wh::network
