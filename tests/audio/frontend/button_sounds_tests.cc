// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::frontend::ButtonSounds: the front end's button samples on a sink.
#include <wh/assets/sound/sound_tables.hh>
#include <wh/audio/bank/pcm.hh>
#include <wh/audio/frontend/button_sounds.hh>
#include <wh/audio/frontend/previews.hh>

#include <support/recording_sink.hh>

#include <catch2/catch_test_macros.hpp>

#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using wh::audio::frontend::button_sound_entry;
using wh::audio::frontend::ButtonSound;
using wh::audio::frontend::ButtonSounds;
using wh::audio::frontend::frontend_level;
using Log = std::vector<std::string>;

namespace {

constexpr std::uint32_t RATE = 22050;

// The start-up samples under their places, each at RATE.
class EntryBank final : public wh::audio::SoundBank {
public:
    void hold(std::size_t entry) {
        held_[static_cast<wh::audio::SampleId>(entry)] = {.rate = RATE, .channels = 1, .frames = 0, .samples = {}};
    }

    [[nodiscard]] std::optional<wh::audio::SampleId> resolve(const wh::ids::Sound& /*sound*/) const override {
        return std::nullopt;
    }

    [[nodiscard]] const wh::audio::Pcm* pcm(wh::audio::SampleId sample) const override {
        const auto found = held_.find(sample);
        return found == held_.end() ? nullptr : &found->second;
    }

private:
    std::map<wh::audio::SampleId, wh::audio::Pcm> held_;
};

std::string started(wh::audio::VoiceId voice, ButtonSound sound, std::int32_t level) {
    return std::format("start {} sample={} loop=0 rate={} level={} pan=0", voice, button_sound_entry(sound), RATE,
                       level);
}

}  // namespace

TEST_CASE("the buttons' sounds are WA.exe's front-end samples for them", "[button_sounds]") {
    const auto files = wh::assets::frontend_sample_files();
    const auto path = [&](ButtonSound sound) { return files[button_sound_entry(sound)].path; };
    CHECK(path(ButtonSound::HOVER) == std::string_view("fesfx\\softclick.wav"));
    CHECK(path(ButtonSound::CLICK) == std::string_view("fesfx\\increaseiconnumber.wav"));
    CHECK(path(ButtonSound::REFUSED) == std::string_view("fesfx\\cantclickhere.wav"));
    CHECK(path(ButtonSound::YES) == std::string_view("fesfx\\positive.wav"));
    CHECK(path(ButtonSound::NO) == std::string_view("fesfx\\negative-soft.wav"));
    // Heard in the background, as menu-loop.wav is not.
    CHECK(files[button_sound_entry(ButtonSound::HOVER)].focus == 0);
}

TEST_CASE("a button's sound plays once from its start, at the effects volume's level", "[button_sounds]") {
    wh::audio::test::RecordingSink sink;
    EntryBank bank;

    for (const ButtonSound sound :
         {ButtonSound::HOVER, ButtonSound::CLICK, ButtonSound::REFUSED, ButtonSound::YES, ButtonSound::NO}) {
        bank.hold(button_sound_entry(sound));
    }

    ButtonSounds sounds(sink, bank);
    sounds.play(ButtonSound::HOVER, 50);
    sounds.play(ButtonSound::CLICK, 100);
    CHECK(sink.take() ==
          Log{started(1, ButtonSound::HOVER, frontend_level(50)), started(2, ButtonSound::CLICK, frontend_level(100))});

    // Played again, the one buffer starts over; the others go on.
    sounds.play(ButtonSound::HOVER, 70);
    CHECK(sink.take() == Log{"stop 1", started(3, ButtonSound::HOVER, frontend_level(70))});

    sounds.play(ButtonSound::REFUSED, 0);
    sounds.play(ButtonSound::YES, 100);
    sounds.play(ButtonSound::NO, 100);
    CHECK(sink.take() == Log{started(4, ButtonSound::REFUSED, frontend_level(0)),
                             started(5, ButtonSound::YES, frontend_level(100)),
                             started(6, ButtonSound::NO, frontend_level(100))});
}

TEST_CASE("a sound whose sample the bank does not hold plays nothing", "[button_sounds]") {
    wh::audio::test::RecordingSink sink;
    EntryBank bank;
    ButtonSounds sounds(sink, bank);
    sounds.play(ButtonSound::CLICK, 100);
    CHECK(sink.log.empty());
}
