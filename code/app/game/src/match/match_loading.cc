// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/match/match_loading.hh>

#include <wh/assets/load_step.hh>
#include <wh/game/match/match.hh>
#include <wh/match_engine/load_progress.hh>
#include <wh/sound/match_sound.hh>
#include <wh/utils/background.hh>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

// What the loading's thread tells the app's.
struct Told {
    // The total, set before `set_up` is.
    std::atomic<std::int32_t> total{0};
    std::atomic<bool> set_up{false};
    std::atomic<std::int32_t> steps{0};
    mutable std::mutex lock;
    std::shared_ptr<sound::MatchSound> sound;

    [[nodiscard]] std::shared_ptr<sound::MatchSound> heard() const {
        const std::scoped_lock held(lock);
        return sound;
    }
};

// What the loading's thread hands back: the match, kept when it doesn't
// load so that it goes on the app's thread, and why it doesn't.
struct Loaded {
    std::optional<Match> match;
    std::optional<std::string> refused;
};

// The steps the loading's thread tells `told`.
MatchLoadSteps steps_told(const std::shared_ptr<Told>& told) {
    return {.set_up =
                [told](std::int32_t total) {
                    told->total.store(total, std::memory_order_relaxed);
                    told->set_up.store(true, std::memory_order_release);
                },
            .heard =
                [told](const std::shared_ptr<sound::MatchSound>& sound) {
                    const std::scoped_lock held(told->lock);
                    told->sound = sound;
                },
            .step = [told] { told->steps.fetch_add(1, std::memory_order_release); }};
}

// `match`'s art loaded for a screen `width` pixels wide, its steps told to
// `steps`.
Loaded with_art(Match&& match, std::int32_t width, const MatchLoadSteps& steps) {
    Loaded loaded{.match = std::move(match), .refused = std::nullopt};
    if (auto art = loaded.match->load_art(width, steps.step); !art) {
        loaded.refused = std::move(art.error());
    }

    return loaded;
}

// The loading run on its thread: `set_up`, then the match's art.
Loaded load(const std::shared_ptr<Told>& told, const MatchLoading::SetUp& set_up, std::int32_t width) {
    const MatchLoadSteps steps = steps_told(told);
    auto match = set_up(steps);
    if (!match) {
        return {.match = std::nullopt, .refused = std::move(match.error())};
    }

    return with_art(std::move(*match), width, steps);
}

// An online round's loading on its thread: its sound, then its art.
Loaded load_set_up(const std::shared_ptr<Told>& told, Match&& match, std::int32_t width) {
    const MatchLoadSteps steps = steps_told(told);
    if (auto sound = match.load_sound(steps); !sound) {
        return {.match = std::move(match), .refused = std::move(sound.error())};
    }

    return with_art(std::move(match), width, steps);
}

// How many of `total` steps may be published once `paced_ms` of the fill
// time has gone by, filled in `fill_ms`: the first at once, each after it as
// its share of the fill time has gone by, and every one once it has, the
// steps past the total a loader makes too. With no fill time, every one.
[[nodiscard]] std::int32_t paced_steps(std::int32_t total, std::uint64_t paced_ms, std::uint64_t fill_ms) {
    if (paced_ms >= fill_ms) {
        return std::numeric_limits<std::int32_t>::max();
    }

    const std::uint64_t share = static_cast<std::uint64_t>(total) * paced_ms / fill_ms;
    return static_cast<std::int32_t>(share) + 1;
}

}  // namespace

struct MatchLoading::Parts {
    Parts(SetUp&& set_up, std::int32_t width, std::uint64_t fill)
        : told(std::make_shared<Told>())
        , fill_ms(fill)
        , job([shared = told, work = std::move(set_up), width] { return load(shared, work, width); }) {}

    Parts(Match&& set_up, std::int32_t width, std::uint64_t fill, Match::LoadingPeers&& tell)
        : told(set_up_told(set_up.load_total()))
        , fill_ms(fill)
        , peers(std::move(tell))
        // The thread moves the match out, so that only the loading's result
        // holds it.
        // NOLINTNEXTLINE(clang-analyzer-cplusplus.NewDeleteLeaks): the capture owns the match
        , job([shared = told, held = std::make_shared<Match>(std::move(set_up)), width] {
            return load_set_up(shared, std::move(*held), width);
        }) {}

    // What a loading set up already tells from the start.
    static std::shared_ptr<Told> set_up_told(std::int32_t total) {
        auto told = std::make_shared<Told>();
        told->total.store(total, std::memory_order_relaxed);
        told->set_up.store(true, std::memory_order_release);
        return told;
    }

    std::shared_ptr<Told> told;
    // The shortest time the whole loading's steps are published in.
    std::uint64_t fill_ms;
    // An online round's peers, until the match is taken.
    Match::LoadingPeers peers;
    utils::Background<Loaded> job;
    // What the app's thread has gone through, from the set-up on.
    std::optional<match_engine::LoadProgress> progress;
    // The time that counts toward the pace: only while a step made waits to
    // be published, so that a loading slower than the pace for a while
    // doesn't rush its screen after. When the last call was, and whether it
    // left a step waiting.
    std::uint64_t paced_ms = 0;
    std::uint64_t last_ms = 0;
    bool waiting = false;
    // Whether the steps published play their ticks.
    bool ticks = true;
    // The percents of the ticks published before the sound was there.
    std::vector<std::int32_t> unheard;
};

MatchLoading::MatchLoading(SetUp&& set_up, std::int32_t width, std::uint64_t fill_ms)
    : parts_(std::make_unique<Parts>(std::move(set_up), width, fill_ms)) {}

MatchLoading::MatchLoading(Match&& set_up, std::int32_t width, std::uint64_t fill_ms) {
    Match::LoadingPeers peers = set_up.loading_peers();
    parts_ = std::make_unique<Parts>(std::move(set_up), width, fill_ms, std::move(peers));
}

MatchLoading::MatchLoading(MatchLoading&&) noexcept = default;
MatchLoading& MatchLoading::operator=(MatchLoading&&) noexcept = default;
MatchLoading::~MatchLoading() = default;

bool MatchLoading::set_up() const { return parts_->told->set_up.load(std::memory_order_acquire); }

std::optional<std::int32_t> MatchLoading::follow(bool in_front, std::uint64_t now_ms) {
    Parts& parts = *parts_;
    if (!set_up()) {
        return std::nullopt;
    }

    if (!parts.progress) {
        parts.progress.emplace(parts.told->total.load(std::memory_order_relaxed));
        parts.last_ms = now_ms;
    }

    if (parts.waiting && now_ms > parts.last_ms) {
        parts.paced_ms += now_ms - parts.last_ms;
    }

    parts.last_ms = std::max(parts.last_ms, now_ms);
    const std::int32_t made = parts.told->steps.load(std::memory_order_acquire);
    const std::int32_t due = std::min(made, paced_steps(parts.progress->total(), parts.paced_ms, parts.fill_ms));
    std::optional<std::int32_t> phase;
    while (parts.progress->steps() < due) {
        if (const auto published = parts.progress->advance()) {
            if (parts.peers) {
                parts.peers(published->percent, now_ms);
            }

            if (parts.ticks) {
                parts.unheard.push_back(published->percent);
            }

            if (in_front) {
                phase = published->phase;
            }
        }
    }

    parts.waiting = parts.progress->steps() < made;

    // A tick no sound is there for by the loading's end is never heard.
    const bool ended = done();
    if (const auto heard = parts.told->heard()) {
        for (const std::int32_t percent : parts.unheard) {
            heard->loading_tick(percent);
        }

        parts.unheard.clear();
    } else if (ended) {
        parts.unheard.clear();
    }

    return phase;
}

std::shared_ptr<sound::MatchSound> MatchLoading::sound() const { return parts_->told->heard(); }

bool MatchLoading::done() const { return parts_->job.done(); }

bool MatchLoading::followed() const {
    const std::int32_t published = parts_->progress ? parts_->progress->steps() : 0;
    return published >= parts_->told->steps.load(std::memory_order_acquire);
}

bool MatchLoading::tells_peers() const { return static_cast<bool>(parts_->peers); }

void MatchLoading::drop_ticks() {
    parts_->ticks = false;
    parts_->unheard.clear();
}

std::expected<Match, std::string> MatchLoading::take() {
    parts_->peers = {};
    Loaded loaded = parts_->job.take();
    if (loaded.refused) {
        return std::unexpected(std::move(*loaded.refused));
    }

    return std::move(loaded.match).value();
}

}  // namespace wh::game
