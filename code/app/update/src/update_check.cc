// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/update/update_check.hh>

#include <release_check.hh>

#include <atomic>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace wh::update {

UpdateCheck::~UpdateCheck() { stop(); }

void UpdateCheck::start(std::string_view url, std::string_view current) {
    stop();
    not_started_.reset();
    if (url.empty()) {
        return;
    }
    cancelled_ = std::make_shared<std::atomic<bool>>(false);
    try {
        work_.emplace([address = std::string(url), build = std::string(current), flag = cancelled_] {
            return check_release(address, build, {.cancelled = flag});
        });
    } catch (const std::system_error& error) {
        // The system had no thread to give.
        cancelled_.reset();
        not_started_ = std::unexpected(std::format("the update check didn't start: {}", error.what()));
    }
}

void UpdateCheck::stop() {
    if (cancelled_) {
        cancelled_->store(true, std::memory_order_release);
    }
    work_.reset();
    cancelled_.reset();
}

std::optional<ReleaseAnswer> UpdateCheck::follow() {
    if (!work_) {
        return std::exchange(not_started_, std::nullopt);
    }
    if (!work_->done()) {
        return std::nullopt;
    }
    ReleaseAnswer answer = work_->take();
    work_.reset();
    cancelled_.reset();
    return answer;
}

}  // namespace wh::update
