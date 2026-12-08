// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/app.hh>

#include <running_app.hh>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace wh::app {

App::App(std::unique_ptr<RunningApp>&& running) : running_(std::move(running)) {}

App::App(App&& other) noexcept = default;
App& App::operator=(App&& other) noexcept = default;
App::~App() = default;

std::expected<App, std::string> App::create(AppOptions&& options) {
    auto running = RunningApp::create(std::move(options));
    if (!running) {
        return std::unexpected(std::move(running.error()));
    }

    return App(std::make_unique<RunningApp>(std::move(*running)));
}

bool App::running() const { return running_->running(); }

const std::optional<std::string>& App::failure() const { return running_->failure(); }

void App::handle_events() { running_->handle_events(); }

void App::advance(std::uint64_t now_ms) { running_->advance(now_ms); }

std::expected<void, std::string> App::draw() { return running_->draw(); }

std::optional<std::uint64_t> App::next_frame_ns(std::uint64_t now_ns) { return running_->next_frame_ns(now_ns); }

const Settings& App::settings() const { return running_->settings(); }

bool App::take_settings_changed() { return running_->take_settings_changed(); }

}  // namespace wh::app
