// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/update/update_check.hh>

#include <release_check.hh>

#include <atomic>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wh::update {

UpdateCheck::~UpdateCheck() { cancel(); }

void UpdateCheck::start(std::string_view url, std::string_view current) {
    cancel();
    immediate_.reset();
    if (url.empty()) {
        return;
    }
    cancelled_ = std::make_shared<std::atomic<bool>>(false);
    try {
        work_.emplace([address = std::string(url), now = std::string(current), flag = cancelled_] {
            return check_release(address, now, flag);
        });
    } catch (const std::exception& error) {
        cancelled_.reset();
        immediate_ = UpdateOutcome{.error = error.what()};
    } catch (...) {
        cancelled_.reset();
        immediate_ = UpdateOutcome{.error = "the update check didn't start"};
    }
}

void UpdateCheck::cancel() {
    if (cancelled_) {
        cancelled_->store(true, std::memory_order_release);
    }
    work_.reset();
    cancelled_.reset();
}

std::optional<UpdateOutcome> UpdateCheck::follow() {
    if (!work_) {
        if (immediate_) {
            UpdateOutcome outcome = std::move(*immediate_);
            immediate_.reset();
            return outcome;
        }
        return std::nullopt;
    }
    if (!work_->done()) {
        return std::nullopt;
    }
    UpdateOutcome outcome;
    try {
        outcome = work_->take();
    } catch (const std::exception& error) {
        outcome = UpdateOutcome{.error = error.what()};
    } catch (...) {
        outcome = UpdateOutcome{.error = "the release check failed"};
    }
    work_.reset();
    cancelled_.reset();
    return outcome;
}

}  // namespace wh::update
