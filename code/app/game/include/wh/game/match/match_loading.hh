// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/match/match.hh>

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace wh::sound {
class MatchSound;
}  // namespace wh::sound

namespace wh::game {

// A match loading on a thread of its own while the app's thread shows WA.exe's
// loading screen over it. The app's thread goes through the steps the
// loading made as WA's goes through them (match_engine::LoadProgress), only
// sooner or later: each step it publishes plays the screen's tick on the
// match's sound, the icon shows the last one's phase, and an online round
// tells its peers the percent. The steps can be paced: never published
// faster than a whole loading's worth in a given time, however soon the
// loading itself is done. The match is let go on the app's thread, loaded or
// not: an online round's session is the app's thread's, beside the lobby
// that carries its bytes.
class MatchLoading {
public:
    // How a match is set up, telling its loading to the steps it is given:
    // Match::load, start or start_next.
    using SetUp = std::function<std::expected<Match, std::string>(const MatchLoadSteps& steps)>;

    // `set_up` run on a thread of its own, and the match's art loaded after
    // it for a screen `width` pixels wide (Match::load_art), its steps
    // published no faster than its total in `fill_ms` milliseconds, or as
    // soon as they are made with 0.
    MatchLoading(SetUp&& set_up, std::int32_t width, std::uint64_t fill_ms);

    // An online round set up already, its land made, as WA's lobby makes it
    // before its loading screen: its sound and then its art loaded on a
    // thread of its own (Match::load_sound, load_art), its peers told on the
    // app's (Match::loading_peers), its steps paced to `fill_ms` as above.
    MatchLoading(Match&& set_up, std::int32_t width, std::uint64_t fill_ms);

    MatchLoading(MatchLoading&&) noexcept;
    MatchLoading& operator=(MatchLoading&&) noexcept;
    // Waits for the thread.
    ~MatchLoading();

    // Whether the match is set up, its land made, and its loading screen
    // shows: WA's front end makes the land before it.
    [[nodiscard]] bool set_up() const;

    // The steps made since the last call, published as WA's loading screen
    // publishes them: each one's tick played on the match's sound, held
    // until the sound is loaded, and an online round's peers told it with
    // the session serviced up to `now_ms`. Paced, the first step made is
    // published at once and the rest as their share of the fill time has
    // gone by since that call; the others wait for a later one. The phase of
    // the last one published while `in_front`, the window in front, as WA
    // draws the icon only then; none when none was.
    [[nodiscard]] std::optional<std::int32_t> follow(bool in_front, std::uint64_t now_ms);

    // The match's sound once it is loaded, for the app to hear the ticks on;
    // none before, or when it doesn't load.
    [[nodiscard]] std::shared_ptr<sound::MatchSound> sound() const;

    // Whether the loading has ended, so take() doesn't wait.
    [[nodiscard]] bool done() const;

    // Whether every step the loading made so far is published: once it is
    // done too, the screen has shown the whole of it.
    [[nodiscard]] bool followed() const;

    // Whether an online round's peers are told each step as it is
    // published: until the match is taken, and never for a match that isn't
    // online. Steps published after the take reach no peer.
    [[nodiscard]] bool tells_peers() const;

    // The steps published from now on play no tick, and those not heard yet
    // never are: for a way into a match that shows nothing of WA's loading
    // screen. Peers are still told every step.
    void drop_ticks();

    // The match loaded with its art, or why it isn't, the match let go here:
    // waits for it when it isn't done. Taken once.
    [[nodiscard]] std::expected<Match, std::string> take();

private:
    // What both threads see, the thread and what the app's thread has gone
    // through: on the heap, so the loading moves while its thread runs.
    struct Parts;

    std::unique_ptr<Parts> parts_;
};

}  // namespace wh::game
