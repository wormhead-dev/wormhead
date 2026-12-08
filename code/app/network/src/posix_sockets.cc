// SPDX-License-Identifier: GPL-3.0-or-later
#include <native_sockets.hh>

#include <array>
#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

namespace wh::network::native {

namespace {

// A send to a connection the other side closed fails; it must not raise
// SIGPIPE, which would end the app.
#ifdef MSG_NOSIGNAL
constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
constexpr int SEND_FLAGS = 0;
#endif

// Room for any name gethostname gives, which POSIX holds to 255 bytes.
constexpr std::size_t HOST_NAME_SIZE = 256;

int descriptor(Socket::Handle socket) { return static_cast<int>(socket); }

Socket::Handle handle(int descriptor) {
    return descriptor < 0 ? Socket::NONE : static_cast<Socket::Handle>(descriptor);
}

// Addresses and ports are big endian on the wire and in the system's
// structures.
template <typename T>
T network_order(T value) {
    return std::endian::native == std::endian::little ? std::byteswap(value) : value;
}

sockaddr_in to_system(Endpoint endpoint) {
    sockaddr_in address{};
    address.sin_family = static_cast<sa_family_t>(AF_INET);
    address.sin_port = network_order(endpoint.port);
    address.sin_addr.s_addr = network_order(endpoint.address);
    return address;
}

Endpoint from_system(const sockaddr_in& address) {
    return {.address = network_order(std::uint32_t{address.sin_addr.s_addr}),
            .port = network_order(std::uint16_t{address.sin_port})};
}

// The sockets API takes every kind of address as a sockaddr.
const sockaddr* generic(const sockaddr_in& address) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<const sockaddr*>(&address);
}

sockaddr* generic(sockaddr_in& address) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<sockaddr*>(&address);
}

bool would_wait(int error) {
#if EAGAIN != EWOULDBLOCK
    if (error == EWOULDBLOCK) {
        return true;
    }
#endif
    return error == EAGAIN || error == EINTR;
}

bool never_wait(int descriptor) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): fcntl is the one way to it
    const int flags = ::fcntl(descriptor, F_GETFL);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
    return flags >= 0 && ::fcntl(descriptor, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool set_option(int descriptor, int option) {
    const int on = 1;
    return ::setsockopt(descriptor, SOL_SOCKET, option, &on, sizeof(on)) == 0;
}

Transfer transferred(ssize_t count) {
    if (count >= 0) {
        return {.outcome = Outcome::DONE, .bytes = static_cast<std::size_t>(count)};
    }
    return {.outcome = would_wait(errno) ? Outcome::PENDING : Outcome::FAILED};
}

struct FreeAddresses {
    void operator()(addrinfo* addresses) const { ::freeaddrinfo(addresses); }
};

// Makes a new socket one that never waits, or closes it.
Socket::Handle prepared(int descriptor) {
    if (descriptor < 0) {
        return Socket::NONE;
    }
    bool ready = never_wait(descriptor);
#ifdef SO_NOSIGPIPE
    ready = ready && set_option(descriptor, SO_NOSIGPIPE);
#endif
    if (!ready) {
        ::close(descriptor);
        return Socket::NONE;
    }
    return handle(descriptor);
}

}  // namespace

Socket::Handle open(Protocol protocol) {
    return prepared(::socket(AF_INET, protocol == Protocol::TCP ? SOCK_STREAM : SOCK_DGRAM, 0));
}

void close(Socket::Handle socket) { ::close(descriptor(socket)); }

Outcome connect(Socket::Handle socket, Endpoint to) {
    const sockaddr_in address = to_system(to);
    if (::connect(descriptor(socket), generic(address), sizeof(address)) == 0) {
        return Outcome::DONE;
    }
    return errno == EINPROGRESS || errno == EINTR ? Outcome::PENDING : Outcome::FAILED;
}

Outcome connected(Socket::Handle socket) {
    pollfd waiting{.fd = descriptor(socket), .events = POLLOUT, .revents = 0};
    const int ready = ::poll(&waiting, 1, 0);
    if (ready == 0 || (ready < 0 && errno == EINTR)) {
        return Outcome::PENDING;
    }
    // A connection that failed is ready too, with its error to take.
    int error = 0;
    socklen_t size = sizeof(error);
    if (ready < 0 || ::getsockopt(descriptor(socket), SOL_SOCKET, SO_ERROR, &error, &size) != 0 || error != 0) {
        return Outcome::FAILED;
    }
    return Outcome::DONE;
}

Transfer send(Socket::Handle socket, std::span<const std::uint8_t> bytes) {
    return transferred(::send(descriptor(socket), bytes.data(), bytes.size(), SEND_FLAGS));
}

Transfer receive(Socket::Handle socket, std::span<std::uint8_t> into) {
    const Transfer transfer = transferred(::recv(descriptor(socket), into.data(), into.size(), 0));
    // A stream reads nothing only at its end.
    if (transfer.outcome == Outcome::DONE && transfer.bytes == 0) {
        return {.outcome = Outcome::CLOSED};
    }
    return transfer;
}

bool bind(Socket::Handle socket, Endpoint at) {
    const sockaddr_in address = to_system(at);
    return ::bind(descriptor(socket), generic(address), sizeof(address)) == 0;
}

void allow_port_reuse(Socket::Handle socket) { static_cast<void>(set_option(descriptor(socket), SO_REUSEADDR)); }

bool listen(Socket::Handle socket) { return ::listen(descriptor(socket), SOMAXCONN) == 0; }

Socket::Handle accept(Socket::Handle socket) { return prepared(::accept(descriptor(socket), nullptr, nullptr)); }

std::optional<Endpoint> local_endpoint(Socket::Handle socket) {
    sockaddr_in address{};
    socklen_t size = sizeof(address);
    if (::getsockname(descriptor(socket), generic(address), &size) != 0 || size < sizeof(address)) {
        return std::nullopt;
    }
    return from_system(address);
}

std::optional<Endpoint> remote_endpoint(Socket::Handle socket) {
    sockaddr_in address{};
    socklen_t size = sizeof(address);
    if (::getpeername(descriptor(socket), generic(address), &size) != 0 || size < sizeof(address)) {
        return std::nullopt;
    }
    return from_system(address);
}

bool allow_broadcast(Socket::Handle socket) { return set_option(descriptor(socket), SO_BROADCAST); }

Transfer send_to(Socket::Handle socket, Endpoint to, std::span<const std::uint8_t> bytes) {
    const sockaddr_in address = to_system(to);
    return transferred(
        ::sendto(descriptor(socket), bytes.data(), bytes.size(), SEND_FLAGS, generic(address), sizeof(address)));
}

Received receive_from(Socket::Handle socket, std::span<std::uint8_t> into) {
    sockaddr_in address{};
    ssize_t count = 0;
    do {
        socklen_t size = sizeof(address);
        count = ::recvfrom(descriptor(socket), into.data(), into.size(), 0, generic(address), &size);
        // Some systems tell here that an earlier datagram of this socket's
        // reached no one (Linux never does on a socket not connected): that
        // is no datagram, and the ones behind it are still there.
    } while (count < 0 && errno == ECONNREFUSED);
    return {.transfer = transferred(count), .from = from_system(address)};
}

std::vector<std::uint32_t> resolve(const std::string& host) {
    if (host.empty()) {
        return {};
    }
    addrinfo wanted{};
    wanted.ai_family = AF_INET;
    wanted.ai_socktype = SOCK_STREAM;
    addrinfo* first = nullptr;
    if (::getaddrinfo(host.c_str(), nullptr, &wanted, &first) != 0) {
        return {};
    }
    const std::unique_ptr<addrinfo, FreeAddresses> found(first);

    std::vector<std::uint32_t> addresses;
    for (const addrinfo* entry = found.get(); entry != nullptr; entry = entry->ai_next) {
        if (entry->ai_family == AF_INET && entry->ai_addrlen >= sizeof(sockaddr_in)) {
            sockaddr_in address{};
            std::memcpy(&address, entry->ai_addr, sizeof(address));
            addresses.push_back(from_system(address).address);
        }
    }
    return addresses;
}

std::string host_name() {
    std::array<char, HOST_NAME_SIZE> name{};
    if (::gethostname(name.data(), name.size()) != 0) {
        return {};
    }
    // A name as long as the buffer comes without its end.
    name.back() = '\0';
    return std::string(name.data());
}

}  // namespace wh::network::native
