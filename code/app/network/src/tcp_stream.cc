// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/tcp_stream.hh>

#include <native_sockets.hh>

#include <wh/network/name_lookup.hh>

#include <array>
#include <memory>
#include <optional>
#include <utility>

namespace wh::network {

namespace {

constexpr std::size_t CHUNK_SIZE = 4096;
// The most one update reads, so a flood cannot hold a frame.
constexpr int CHUNKS_PER_UPDATE = 16;
static_assert(TcpStream::MAX_READ_PER_UPDATE == CHUNK_SIZE * static_cast<std::size_t>(CHUNKS_PER_UPDATE));

}  // namespace

TcpStream::TcpStream(std::string&& host, std::uint16_t port) : port_(port) {
    // An address written out needs no lookup, and so no thread.
    if (const std::optional<std::uint32_t> address = written_address(host)) {
        addresses_.push_back(*address);
    } else {
        lookup_ = std::make_unique<NameLookup>(std::move(host));
    }
}

TcpStream::TcpStream(std::vector<std::uint32_t>&& addresses, std::uint16_t port)
    : addresses_(std::move(addresses))
    , port_(port) {}

TcpStream::TcpStream(Socket&& accepted) : socket_(std::move(accepted)) { opened(); }

TcpStream::~TcpStream() = default;
TcpStream::TcpStream(TcpStream&&) noexcept = default;
TcpStream& TcpStream::operator=(TcpStream&&) noexcept = default;

StreamState TcpStream::update() {
    read_limit_hit_ = false;
    if (state_ == StreamState::RESOLVING) {
        take_lookup();
    }
    if (state_ == StreamState::CONNECTING) {
        await_connection();
    }
    if (state_ == StreamState::OPEN) {
        send_queued();
    }
    if (state_ == StreamState::OPEN) {
        receive_arrived();
    }
    return state_;
}

void TcpStream::send(std::span<const std::uint8_t> bytes) {
    if (closing_ || state_ == StreamState::CLOSED || state_ == StreamState::FAILED) {
        return;
    }
    outgoing_.insert(outgoing_.end(), bytes.begin(), bytes.end());
}

std::vector<std::uint8_t> TcpStream::take_received() { return std::exchange(received_, {}); }

std::optional<Endpoint> TcpStream::local_endpoint() const { return local_; }

std::optional<Endpoint> TcpStream::remote_endpoint() const {
    if (state_ != StreamState::OPEN) {
        return std::nullopt;
    }
    return native::remote_endpoint(socket_.handle());
}

void TcpStream::close() {
    if (state_ == StreamState::CLOSED || state_ == StreamState::FAILED) {
        return;
    }
    closing_ = true;
    // Nothing waits to go out: an open connection's update would only close.
    if (sent_ == outgoing_.size()) {
        end_closing();
    }
}

void TcpStream::abort() {
    if (state_ == StreamState::CLOSED || state_ == StreamState::FAILED) {
        return;
    }
    end(StreamState::CLOSED);
}

void TcpStream::take_lookup() {
    if (lookup_) {
        if (!lookup_->done()) {
            return;
        }
        addresses_ = lookup_->addresses();
        lookup_.reset();
    }
    connect_next();
}

// Tries the host's addresses in turn until one takes the connection.
void TcpStream::connect_next() {
    while (next_address_ < addresses_.size()) {
        const Endpoint to{.address = addresses_[next_address_], .port = port_};
        ++next_address_;
        socket_ = Socket(native::open(native::Protocol::TCP));
        if (!socket_.open()) {
            continue;
        }
        const native::Outcome outcome = native::connect(socket_.handle(), to);
        if (outcome == native::Outcome::DONE) {
            opened();
            return;
        }
        if (outcome == native::Outcome::PENDING) {
            state_ = StreamState::CONNECTING;
            return;
        }
    }
    end(StreamState::FAILED);
}

void TcpStream::await_connection() {
    const native::Outcome outcome = native::connected(socket_.handle());
    if (outcome == native::Outcome::DONE) {
        opened();
    } else if (outcome != native::Outcome::PENDING) {
        connect_next();
    }
}

// The local end is read as the connection opens: an update can open it,
// read the whole answer and see it closed, and a closed socket has no end.
void TcpStream::opened() {
    state_ = StreamState::OPEN;
    local_ = native::local_endpoint(socket_.handle());
}

void TcpStream::send_queued() {
    while (sent_ < outgoing_.size()) {
        const native::Transfer transfer =
            native::send(socket_.handle(), std::span<const std::uint8_t>(outgoing_).subspan(sent_));
        if (transfer.outcome == native::Outcome::PENDING) {
            return;
        }
        if (transfer.outcome != native::Outcome::DONE) {
            end(StreamState::FAILED);
            return;
        }
        sent_ += transfer.bytes;
    }
    outgoing_.clear();
    sent_ = 0;
    if (closing_) {
        end_closing();
    }
}

// What arrived is read first: the system resets a connection closed with
// bytes unread, and the other side then loses what it has not read yet. One
// update's worth is read, CHUNKS_PER_UPDATE chunks: more than the lines a
// chat server sends, and a close never holds a frame.
void TcpStream::end_closing() {
    if (state_ == StreamState::OPEN) {
        receive_arrived();
    }
    end(StreamState::CLOSED);
}

void TcpStream::receive_arrived() {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init): the system writes it before it is read
    std::array<std::uint8_t, CHUNK_SIZE> chunk;
    for (int read = 0; read < CHUNKS_PER_UPDATE; ++read) {
        const native::Transfer transfer = native::receive(socket_.handle(), chunk);
        if (transfer.outcome == native::Outcome::PENDING) {
            return;
        }
        if (transfer.outcome != native::Outcome::DONE) {
            end(transfer.outcome == native::Outcome::CLOSED ? StreamState::CLOSED : StreamState::FAILED);
            return;
        }
        received_.insert(received_.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(transfer.bytes));
    }

    read_limit_hit_ = true;
}

void TcpStream::end(StreamState state) {
    lookup_.reset();
    socket_.close();
    outgoing_.clear();
    sent_ = 0;
    state_ = state;
}

}  // namespace wh::network
