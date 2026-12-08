// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/windows/sockets.hh>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <cstddef>
#include <cstring>
#include <memory>
#include <string>
#include <winsock2.h>  // NOLINT(portability-restrict-system-includes): this library is the app's way into Windows
#include <ws2tcpip.h>

namespace wh::windows::sockets {

namespace {

constexpr WORD WINSOCK_2_2 = 0x0202;
// Room for any name gethostname gives, which Winsock holds to 256 bytes.
constexpr std::size_t HOST_NAME_SIZE = 257;

// Winsock, started once. It is never stopped: a name's lookup may still be
// in it when the app ends, and Windows frees it with the process.
bool winsock_started() {
    static const bool STARTED = [] {
        WSADATA data{};
        return WSAStartup(WINSOCK_2_2, &data) == 0;
    }();
    return STARTED;
}

// Addresses and ports are big endian on the wire and in Winsock's
// structures.
template <typename T>
T network_order(T value) {
    return std::endian::native == std::endian::little ? std::byteswap(value) : value;
}

sockaddr_in to_system(Endpoint endpoint) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = network_order(endpoint.port);
    address.sin_addr.s_addr = network_order(endpoint.address);
    return address;
}

Endpoint from_system(const sockaddr_in& address) {
    return {.address = network_order(std::uint32_t{address.sin_addr.s_addr}),
            .port = network_order(std::uint16_t{address.sin_port})};
}

// Winsock takes every kind of address as a sockaddr.
const sockaddr* generic(const sockaddr_in& address) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<const sockaddr*>(&address);
}

sockaddr* generic(sockaddr_in& address) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<sockaddr*>(&address);
}

// Winsock takes bytes as chars.
const char* chars(std::span<const std::uint8_t> bytes) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<const char*>(bytes.data());
}

char* chars(std::span<std::uint8_t> bytes) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<char*>(bytes.data());
}

// Winsock counts bytes in an int.
int length(std::size_t size) { return static_cast<int>(std::min(size, std::size_t{INT_MAX})); }

bool never_wait(SOCKET handle) {
    u_long on = 1;
    return ioctlsocket(handle, static_cast<long>(FIONBIO), &on) == 0;
}

Transfer transferred(int count) {
    if (count >= 0) {
        return {.outcome = Outcome::DONE, .bytes = static_cast<std::size_t>(count)};
    }
    return {.outcome = WSAGetLastError() == WSAEWOULDBLOCK ? Outcome::PENDING : Outcome::FAILED};
}

struct FreeAddresses {
    void operator()(addrinfo* addresses) const { freeaddrinfo(addresses); }
};

// Makes a new socket one that never waits, or closes it.
Handle prepared(SOCKET handle) {
    if (handle == INVALID_SOCKET) {
        return NO_SOCKET;
    }
    if (!never_wait(handle)) {
        closesocket(handle);
        return NO_SOCKET;
    }
    return handle;
}

}  // namespace

Handle open(Protocol protocol) {
    if (!winsock_started()) {
        return NO_SOCKET;
    }
    return prepared(::socket(AF_INET, protocol == Protocol::TCP ? SOCK_STREAM : SOCK_DGRAM, 0));
}

void close(Handle handle) { closesocket(handle); }

Outcome connect(Handle handle, Endpoint to) {
    const sockaddr_in address = to_system(to);
    if (::connect(handle, generic(address), static_cast<int>(sizeof(address))) == 0) {
        return Outcome::DONE;
    }
    return WSAGetLastError() == WSAEWOULDBLOCK ? Outcome::PENDING : Outcome::FAILED;
}

Outcome connected(Handle handle) {
    // A connection made is writable; one that failed is among the failed.
    fd_set writable{};
    writable.fd_count = 1;
    writable.fd_array[0] = handle;
    fd_set failed = writable;
    timeval no_wait{};
    const int ready = select(0, nullptr, &writable, &failed, &no_wait);
    if (ready == 0) {
        return Outcome::PENDING;
    }
    if (ready < 0 || failed.fd_count != 0) {
        return Outcome::FAILED;
    }
    return Outcome::DONE;
}

Transfer send(Handle handle, std::span<const std::uint8_t> bytes) {
    return transferred(::send(handle, chars(bytes), length(bytes.size()), 0));
}

Transfer receive(Handle handle, std::span<std::uint8_t> into) {
    const Transfer transfer = transferred(recv(handle, chars(into), length(into.size()), 0));
    // A stream reads nothing only at its end.
    if (transfer.outcome == Outcome::DONE && transfer.bytes == 0) {
        return {.outcome = Outcome::CLOSED};
    }
    return transfer;
}

bool bind(Handle handle, Endpoint at) {
    const sockaddr_in address = to_system(at);
    return ::bind(handle, generic(address), static_cast<int>(sizeof(address))) == 0;
}

bool listen(Handle handle) { return ::listen(handle, SOMAXCONN) == 0; }

Handle accept(Handle handle) { return prepared(::accept(handle, nullptr, nullptr)); }

std::optional<Endpoint> local_endpoint(Handle handle) {
    sockaddr_in address{};
    int size = static_cast<int>(sizeof(address));
    if (getsockname(handle, generic(address), &size) != 0 || size < static_cast<int>(sizeof(address))) {
        return std::nullopt;
    }
    return from_system(address);
}

std::optional<Endpoint> remote_endpoint(Handle handle) {
    sockaddr_in address{};
    int size = static_cast<int>(sizeof(address));
    if (getpeername(handle, generic(address), &size) != 0 || size < static_cast<int>(sizeof(address))) {
        return std::nullopt;
    }
    return from_system(address);
}

bool allow_broadcast(Handle handle) {
    const BOOL on = TRUE;
    // Winsock takes the option's value as chars.
    std::array<char, sizeof(on)> value{};
    std::memcpy(value.data(), &on, sizeof(on));
    return setsockopt(handle, SOL_SOCKET, SO_BROADCAST, value.data(), static_cast<int>(value.size())) == 0;
}

Transfer send_to(Handle handle, Endpoint to, std::span<const std::uint8_t> bytes) {
    const sockaddr_in address = to_system(to);
    return transferred(
        sendto(handle, chars(bytes), length(bytes.size()), 0, generic(address), static_cast<int>(sizeof(address))));
}

Received receive_from(Handle handle, std::span<std::uint8_t> into) {
    sockaddr_in address{};
    int count = 0;
    int error = 0;
    do {
        int size = static_cast<int>(sizeof(address));
        count = recvfrom(handle, chars(into), length(into.size()), 0, generic(address), &size);
        error = count < 0 ? WSAGetLastError() : 0;
        // WSAECONNRESET and WSAENETRESET tell that an earlier datagram of
        // this socket's reached no one or ran out of hops: that is no
        // datagram, and the ones behind it are still there.
    } while (error == WSAECONNRESET || error == WSAENETRESET);
    // A longer datagram filled `into`, and Winsock dropped the rest.
    if (error == WSAEMSGSIZE) {
        return {.transfer = {.outcome = Outcome::DONE, .bytes = into.size()}, .from = from_system(address)};
    }
    if (count < 0) {
        return {.transfer = {.outcome = error == WSAEWOULDBLOCK ? Outcome::PENDING : Outcome::FAILED}, .from = {}};
    }
    return {.transfer = {.outcome = Outcome::DONE, .bytes = static_cast<std::size_t>(count)},
            .from = from_system(address)};
}

std::vector<std::uint32_t> resolve(const std::string& host) {
    // Winsock reads an empty name as this machine's.
    if (host.empty() || !winsock_started()) {
        return {};
    }
    addrinfo wanted{};
    wanted.ai_family = AF_INET;
    wanted.ai_socktype = SOCK_STREAM;
    addrinfo* first = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &wanted, &first) != 0) {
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
    if (!winsock_started() || gethostname(name.data(), static_cast<int>(name.size())) != 0) {
        return {};
    }
    // A name as long as the buffer comes without its end.
    name.back() = '\0';
    return std::string(name.data());
}

}  // namespace wh::windows::sockets
