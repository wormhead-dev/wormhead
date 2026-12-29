// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/ui.hh>

#include <cstdint>
#include <deque>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// A short notice over the pages (pages/toast.rml, on the overlay), which
// takes no input and goes by itself: the page fades it in and out, and the
// app takes it away when its time is up.
class Toast {
public:
    // What a toast says, a line each: what happened, what it happened to,
    // and why.
    struct Words {
        std::string heading;
        std::string name;
        std::string reason;

        bool operator==(const Words&) const = default;
    };

    // The data model the toast's page reads: `heading`, `name` and `reason`.
    static constexpr std::string_view MODEL = "toast";
    // The page's fade (pages/toast.rcss) takes as long.
    static constexpr std::uint64_t SHOWN_MS = 4000;

    // The toast's model. Made once, before its page shows.
    [[nodiscard]] static std::expected<void, std::string> add_model(rmlui::UI& ui);

    // A toast on the page in `page_file`.
    explicit Toast(std::filesystem::path page_file);

    // `words` over the pages, from the app's next moment for SHOWN_MS; a
    // toast shown before goes. The same words still shown stay as they are,
    // so a held key doesn't start them over.
    void show(rmlui::UI& ui, const Words& words);
    // `words` over the pages once no toast is shown, after those that wait
    // already, for SHOWN_MS of their own. Words shown or waiting aren't said
    // again.
    void show_next(const Words& words);
    // The toast's time starts on its first moment, and ends it; the one that
    // waits next takes its place.
    void follow(rmlui::UI& ui, std::uint64_t now_ms);
    // In place of follow() while nobody can see the toast: what is left of its
    // time is kept for when it is followed again. The page isn't updated
    // meanwhile, so its fade waits too, but for a step of up to a tenth of a
    // second as it is updated again: it may end that much before the toast's
    // time, and the page shows nothing from then on.
    void hold(std::uint64_t now_ms);

    [[nodiscard]] bool shown() const { return shown_; }

private:
    std::filesystem::path page_file_;
    Words words_;
    bool shown_ = false;
    std::optional<std::uint64_t> until_ms_;
    // What is left of its time, while it is held.
    std::optional<std::uint64_t> left_ms_;
    std::deque<Words> waiting_;
};

}  // namespace wh::app
