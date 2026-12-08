// SPDX-License-Identifier: GPL-3.0-or-later
#include <menu/stage_worm.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

using ids::Sprite;

constexpr std::uint32_t STEPS_A_SECOND = 50;
constexpr std::uint32_t FRAME = 0x10000;
// A sprite the game steps by hand, as a weapon's aim, has no pace of its
// own: WA's usual 25 frames a second.
constexpr std::uint32_t USUAL_RATE = 25 * FRAME;
// A fidget comes 2 to 7 seconds after the last.
constexpr std::uint32_t LEAST_FIDGET_WAIT = 100;
constexpr std::uint32_t FIDGET_WAIT_SPREAD = 250;
// Left alone, one fidget in three is a long one.
constexpr std::uint32_t LONG_ONE_IN = 3;
// The generator's low bits come round soonest, so a pick reads the high ones.
constexpr std::uint32_t PICK_SHIFT = 16;

// A blink is the commonest.
constexpr std::array SHORT_FIDGETS{Sprite::WBLINK1, Sprite::WBLINK1, Sprite::WBLINK1, Sprite::WBLINK2, Sprite::WGLNCE1,
                                   Sprite::WGLNCE2, Sprite::WOLOOK,  Sprite::WULOOK,  Sprite::WPEEK};

// A long fidget's sprite, and how many times over it plays.
struct LongFidget {
    Sprite sprite;
    std::int32_t times;
};

constexpr std::array LONG_FIDGETS{
    LongFidget{.sprite = Sprite::WSCRTCH, .times = 1}, LongFidget{.sprite = Sprite::WLAZY, .times = 3},
    LongFidget{.sprite = Sprite::WSKIPGO, .times = 8}, LongFidget{.sprite = Sprite::WBACKFLP, .times = 1}};

std::uint32_t frames_a_step(const StageSprite& sprite) {
    return (sprite.rate != 0 ? sprite.rate : USUAL_RATE) / STEPS_A_SECOND;
}

// The frame `played` frames into a sprite of `count` that runs there and
// back.
std::size_t there_and_back(std::size_t played, std::size_t count) {
    const std::size_t round = std::max<std::size_t>(count * 2 - 2, 1);
    const std::size_t at = played % round;
    return at < count ? at : round - at;
}

}  // namespace

StageWorm::StageWorm(std::uint32_t seed)
    : random_(seed)
    , fidget_in_(static_cast<std::int32_t>(LEAST_FIDGET_WAIT + pick(FIDGET_WAIT_SPREAD))) {}

std::uint32_t StageWorm::pick(std::uint32_t choices) { return (random_.next() >> PICK_SHIFT) % choices; }

void StageWorm::fidget() {
    if (alone_ >= ALONE_STEPS && pick(LONG_ONE_IN) == 0) {
        const LongFidget& chosen = LONG_FIDGETS[pick(static_cast<std::uint32_t>(LONG_FIDGETS.size()))];
        moves_.insert(moves_.end(), static_cast<std::size_t>(chosen.times),
                      StageMove{.sprite = chosen.sprite, .play = StagePlay::FORWARD});
    } else {
        moves_.push_back({.sprite = SHORT_FIDGETS[pick(static_cast<std::uint32_t>(SHORT_FIDGETS.size()))],
                          .play = StagePlay::THERE_AND_BACK});
    }

    fidget_in_ = static_cast<std::int32_t>(LEAST_FIDGET_WAIT + pick(FIDGET_WAIT_SPREAD));
}

bool StageWorm::play(const StageMove& move, const StageSprite& sprite) {
    const std::size_t count = sprite.frames;
    if (move.play == StagePlay::HOLD) {
        pose_ = {.sprite = move.sprite, .frame = std::min(move.frame, count - 1)};
        return std::cmp_less(++played_, move.steps);
    }

    const std::size_t at = played_ / FRAME;
    played_ += frames_a_step(sprite);
    const std::size_t last = move.play == StagePlay::THERE_AND_BACK ? count * 2 - 2 : count - 1;
    const std::size_t shown = std::min(at, last);
    switch (move.play) {
    case StagePlay::BACKWARD:
        pose_ = {.sprite = move.sprite, .frame = count - 1 - shown};
        break;
    case StagePlay::THERE_AND_BACK:
        pose_ = {.sprite = move.sprite, .frame = there_and_back(shown, count)};
        break;
    case StagePlay::FORWARD:
    case StagePlay::HOLD:
        pose_ = {.sprite = move.sprite, .frame = shown};
        break;
    }

    return played_ / FRAME <= last;
}

void StageWorm::breathe(const StageSprites& sprites) {
    const auto found = sprites.find(Sprite::WBRTH1);
    if (found == sprites.end()) {
        return;
    }

    const StageSprite& sprite = found->second;
    const std::size_t played = breath_ / FRAME;
    const std::size_t count = sprite.frames;
    pose_ = {.sprite = Sprite::WBRTH1, .frame = sprite.there_and_back ? there_and_back(played, count) : played % count};
    breath_ += frames_a_step(sprite);
}

void StageWorm::step(const StageSprites& sprites) {
    alone_ = std::min(alone_ + 1, ALONE_STEPS);
    // The next move there is a sprite for.
    while (!move_ && !moves_.empty()) {
        if (sprites.contains(moves_.front().sprite)) {
            move_ = moves_.front();
            played_ = 0;
        }

        moves_.pop_front();
    }

    if (move_) {
        if (!play(*move_, sprites.at(move_->sprite))) {
            move_.reset();
        }

        return;
    }

    breathe(sprites);
    if (--fidget_in_ <= 0) {
        fidget();
    }
}

void StageWorm::react(const std::vector<StageMove>& moves) {
    moves_.assign(moves.begin(), moves.end());
    move_.reset();
    alone_ = 0;
}

}  // namespace wh::game
