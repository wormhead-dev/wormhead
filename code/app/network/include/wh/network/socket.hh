// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::network {

// Why a socket could not be opened.
enum class OpenError : std::uint8_t {
    NO_SOCKET,  // the system gave none
    NOT_BOUND,  // the address or port is taken, or not this machine's
    NOT_LISTENING,  // bound, but the system takes no connections on it
};

// One of the system's sockets, closed when it goes.
class Socket {
public:
    // The system's handle; an empty Socket holds NONE.
    using Handle = std::uintptr_t;
    static constexpr Handle NONE = ~Handle{0};

    Socket() = default;

    explicit Socket(Handle handle) : handle_(handle) {}

    ~Socket() { close(); }

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    Socket(Socket&& other) noexcept : handle_(other.release()) {}

    Socket& operator=(Socket&& other) noexcept {
        if (this != &other) {
            close();
            handle_ = other.release();
        }
        return *this;
    }

    [[nodiscard]] bool open() const { return handle_ != NONE; }

    [[nodiscard]] Handle handle() const { return handle_; }

    void close();

private:
    Handle release() {
        const Handle held = handle_;
        handle_ = NONE;
        return held;
    }

    Handle handle_ = NONE;
};

}  // namespace wh::network
