// SPDX-License-Identifier: GPL-3.0-or-later
// A match observer that keeps every event it is told, in order.
#pragma once

#include <wh/sim/match_observer.hh>

#include <vector>

namespace wh::sim::testing {

class EventLog final : public MatchObserver {
public:
    void on_event(const MatchEvent& event) noexcept override { events.push_back(event); }

    // The events of one kind, in the order told.
    template <typename T>
    [[nodiscard]] std::vector<T> told() const {
        std::vector<T> found;

        for (const MatchEvent& event : events) {
            if (const T* const kind = std::get_if<T>(&event)) {
                found.push_back(*kind);
            }
        }

        return found;
    }

    std::vector<MatchEvent> events;
};

}  // namespace wh::sim::testing
