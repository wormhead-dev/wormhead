// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/socket.hh>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::network {

class NameLookup;

namespace test {
struct StreamAddresses;
struct StreamSocket;
}  // namespace test

enum class StreamState : std::uint8_t {
    RESOLVING,   // the host's name is being looked up, or no update came yet
    CONNECTING,
    OPEN,
    CLOSED,  // the other side closed it, or close() did
    FAILED,  // no such host, no answer, or the connection broke
};

// A TCP connection that never waits: the app calls update() once a frame,
// which moves the connection on by what the system has ready. A host's
// name is looked up on a thread of its own, and a stream dropped during the
// lookup does not wait for it. An address written out needs no lookup: the
// first update() starts connecting to it.
class TcpStream {
public:
    // Starts connecting to `host`, a name or an address as "127.0.0.1".
    TcpStream(std::string&& host, std::uint16_t port);
    ~TcpStream();

    TcpStream(const TcpStream&) = delete;
    TcpStream(TcpStream&&) noexcept;
    TcpStream& operator=(const TcpStream&) = delete;
    TcpStream& operator=(TcpStream&&) noexcept;

    // The most bytes one update() reads from the socket.
    static constexpr std::size_t MAX_READ_PER_UPDATE = std::size_t{16} * 4096;

    // The lookup's answer, the connection made, queued bytes out and arrived
    // bytes in, as far as each has come.
    StreamState update();

    [[nodiscard]] StreamState state() const { return state_; }

    // Queues bytes; they go out once the connection is open, in order.
    // Nothing is queued on a stream that is closed, closing or failed.
    void send(std::span<const std::uint8_t> bytes);

    // What arrived since the last call.
    [[nodiscard]] std::vector<std::uint8_t> take_received();

    // This machine's end of the connection from the moment it opened, still
    // known once it has ended; the other end while it is open.
    [[nodiscard]] std::optional<Endpoint> local_endpoint() const;
    [[nodiscard]] std::optional<Endpoint> remote_endpoint() const;

    // True when the last update() exhausted its per-update socket read limit
    // and more bytes may still be readable.
    [[nodiscard]] bool read_limit_hit() const { return read_limit_hit_; }

    // The bytes queued that the system has not taken yet; none once the
    // stream has ended.
    [[nodiscard]] std::size_t unsent() const { return outgoing_.size() - sent_; }

    // Closes once the queued bytes have gone out. What arrived by then is
    // still there to take.
    void close();

    // Closes immediately without waiting for queued bytes.
    void abort();

private:
    friend class TcpListener;
    // The tests' way to a host with several addresses.
    friend struct test::StreamAddresses;
    // The tests' way to the system's socket, to make their own end of a
    // loopback connection answer at once.
    friend struct test::StreamSocket;

    // Starts connecting to the first of a host's addresses that takes it.
    TcpStream(std::vector<std::uint32_t>&& addresses, std::uint16_t port);
    // A connection a listener accepted.
    explicit TcpStream(Socket&& accepted);

    void take_lookup();
    void connect_next();
    void await_connection();
    void opened();
    void send_queued();
    void end_closing();
    void receive_arrived();
    void end(StreamState state);

    std::unique_ptr<NameLookup> lookup_;
    std::vector<std::uint32_t> addresses_;
    std::size_t next_address_ = 0;
    std::uint16_t port_ = 0;
    Socket socket_;
    std::vector<std::uint8_t> outgoing_;
    std::size_t sent_ = 0;
    std::vector<std::uint8_t> received_;
    bool closing_ = false;
    bool read_limit_hit_ = false;
    StreamState state_ = StreamState::RESOLVING;
    std::optional<Endpoint> local_;
};

}  // namespace wh::network
