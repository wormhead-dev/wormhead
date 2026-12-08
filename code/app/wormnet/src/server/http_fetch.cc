// SPDX-License-Identifier: GPL-3.0-or-later
#include <server/http_fetch.hh>

#include <wire_text.hh>

#include <wh/network/endpoint.hh>
#include <wh/protocol/wormnet/http.hh>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace wh::wormnet {

namespace {

// The header that says how long the body is, in small letters, after the
// end of the line before it.
constexpr std::string_view LENGTH_HEADER = "\ncontent-length:";
constexpr std::string_view HEAD_END = "\r\n\r\n";

char small(std::uint8_t byte) {
    const char letter = static_cast<char>(byte);
    return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
}

// Whether `answer` says how long its body is and holds all of it. Headers
// that end their lines with a line feed alone are not looked into: such an
// answer counts as cut.
bool whole(std::span<const std::uint8_t> answer) {
    std::string text(answer.size(), '\0');
    std::ranges::transform(answer, text.begin(), small);
    const std::size_t head_end = text.find(HEAD_END);
    if (head_end == std::string::npos) {
        return false;
    }

    const std::string_view head = std::string_view(text).substr(0, head_end);
    const std::size_t named = head.find(LENGTH_HEADER);
    if (named == std::string_view::npos) {
        return false;
    }

    std::string_view digits = head.substr(named + LENGTH_HEADER.size());
    digits.remove_prefix(std::min(digits.find_first_not_of(' '), digits.size()));
    std::size_t length = 0;
    const char* const first = digits.data();
    const auto [parsed, error] = std::from_chars(first, first + digits.size(), length);
    if (error != std::errc() || parsed == first) {
        return false;
    }

    return text.size() - head_end - HEAD_END.size() >= length;
}

}  // namespace

HttpFetch::HttpFetch(const protocol::wormnet::HttpGet& get, std::int64_t now) : give_up_(now + HTTP_TIME_LIMIT) {
    if (!get.host.empty()) {
        stream_.emplace(std::string(get.host), get.port);
        stream_->send(bytes_of(get.request));
    }
}

FetchState HttpFetch::update(std::int64_t now) {
    if (!stream_) {
        return FetchState::FAILED;
    }

    const network::StreamState stream = stream_->update();
    // Not only on an update that leaves the connection open: one update can
    // see it open, take the whole answer and end.
    if (local_address_.empty()) {
        if (const std::optional<network::Endpoint> local = stream_->local_endpoint()) {
            local_address_ = network::address_text(local->address);
        }
    }

    const std::vector<std::uint8_t> arrived = stream_->take_received();
    answer_.insert(answer_.end(), arrived.begin(), arrived.end());

    if (answer_.size() > protocol::wormnet::http::MAX_RESPONSE_SIZE) {
        return FetchState::FAILED;
    }
    if (stream == network::StreamState::CLOSED) {
        return FetchState::ANSWERED;
    }
    if (stream == network::StreamState::FAILED) {
        // A server may break the connection where it should close it: an
        // answer that is all there is its answer still.
        return whole(answer_) ? FetchState::ANSWERED : FetchState::FAILED;
    }
    return now >= give_up_ ? FetchState::FAILED : FetchState::RUNNING;
}

}  // namespace wh::wormnet
