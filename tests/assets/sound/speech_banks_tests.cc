// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::speech_banks: first choices, alternatives, the fallback to
// the common bank with the last alternative's name, shared numbers, the
// 63-character key and the limits.
#include <wh/assets/sound/sound_tables.hh>
#include <wh/assets/sound/speech_banks.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <format>
#include <set>
#include <string>
#include <utility>
#include <vector>

using wh::assets::SpeechBankError;
using wh::assets::SpeechBankPlace;
using wh::assets::SpeechCategory;

namespace {

const std::string BASE = "Data\\user\\speech";

// The files of a bank that has the first choice of every category.
std::set<std::string> full_bank(const std::string& bank) {
    std::set<std::string> files;
    SpeechCategory previous{};

    for (const auto& file : wh::assets::speech_files()) {
        if (file.category != previous) {
            files.insert(std::format("{}\\{}\\{}.wav", BASE, bank, file.name));
        }

        previous = file.category;
    }

    return files;
}

struct Disk {
    std::set<std::string> files;
    std::vector<std::pair<std::string, std::uint16_t>> calls;

    wh::assets::SampleLoader loader() {
        return [this](std::string_view path, std::uint16_t id) {
            calls.emplace_back(std::string(path), id);
            return files.contains(std::string(path));
        };
    }
};

std::uint16_t id_of(const wh::assets::TeamSpeech& speech, std::size_t team, SpeechCategory category) {
    return speech.sample_ids[team][std::to_underlying(category)];
}

const wh::assets::SpeechSample& sample(const wh::assets::TeamSpeech& speech, std::uint16_t id) {
    return speech.samples[static_cast<std::size_t>(id - wh::assets::FIRST_SPEECH_SAMPLE_ID)];
}

}  // namespace

TEST_CASE("a full bank loads every category in table order from 127", "[speech_banks]") {
    Disk disk{.files = full_bank("English"), .calls = {}};
    const SpeechBankPlace english{BASE, "English"};
    const auto speech = wh::assets::load_team_speech(std::vector{english, english}, english, disk.loader());
    REQUIRE(speech.has_value());
    CHECK(speech->samples.size() == 54);
    CHECK(id_of(*speech, 0, SpeechCategory::AMAZING) == 127);
    CHECK(id_of(*speech, 0, SpeechCategory::BORING) == 128);
    // ow1-ow3 come after Ouch in the table.
    CHECK(id_of(*speech, 0, SpeechCategory::OW1) == id_of(*speech, 0, SpeechCategory::OUCH) + 1);
    // The second team shares every number and loads nothing.
    CHECK(id_of(*speech, 1, SpeechCategory::YOULL_REGRET_THAT) == id_of(*speech, 0, SpeechCategory::YOULL_REGRET_THAT));
    CHECK(disk.calls.size() == 54);
    CHECK(speech->samples[0].key == "English\\Amazing.wav");
    CHECK(speech->samples[0].path == BASE + "\\English\\Amazing.wav");
    CHECK(id_of(*speech, 0, static_cast<SpeechCategory>(21)) == 0);
}

TEST_CASE("alternatives are tried in turn, then the last one's name in the common bank", "[speech_banks]") {
    Disk disk{.files = full_bank("English"), .calls = {}};
    // Cad lacks OhDear but has "Oh Dear"; Empty has nothing.
    disk.files.insert(BASE + "\\Cad\\Oh Dear.wav");
    const SpeechBankPlace english{BASE, "English"};
    const auto speech = wh::assets::load_team_speech(std::vector<SpeechBankPlace>{{BASE, "Cad"}, {BASE, "Empty"}},
                                                     english, disk.loader());
    REQUIRE(speech.has_value());
    const std::uint16_t cad_oh_dear = id_of(*speech, 0, SpeechCategory::OH_DEAR);
    CHECK(sample(*speech, cad_oh_dear).key == "Cad\\Oh Dear.wav");
    // Cad's Amazing falls back to English\Amazing.wav, which Empty then shares.
    CHECK(id_of(*speech, 1, SpeechCategory::AMAZING) == id_of(*speech, 0, SpeechCategory::AMAZING));
    CHECK(sample(*speech, id_of(*speech, 0, SpeechCategory::AMAZING)).key == "English\\Amazing.wav");
    // Empty's OhDear: OhDear, Oh Dear, OhDeer in Empty, then OhDeer in English, which does not exist.
    CHECK(id_of(*speech, 1, SpeechCategory::OH_DEAR) == 0);
    std::vector<std::string> tried;

    for (const auto& [path, id] : disk.calls) {
        if (path.contains("Dear") || path.contains("Deer")) {
            tried.push_back(path);
        }
    }

    CHECK(tried == std::vector<std::string>{BASE + "\\Cad\\OhDear.wav", BASE + "\\Cad\\Oh Dear.wav",
                                            BASE + "\\Empty\\OhDear.wav", BASE + "\\Empty\\Oh Dear.wav",
                                            BASE + "\\Empty\\OhDeer.wav", BASE + "\\English\\OhDeer.wav"});
}

TEST_CASE("a key over 63 characters never matches and loads again", "[speech_banks]") {
    const std::string bank(60, 'b');
    Disk disk{.files = full_bank(bank), .calls = {}};
    const SpeechBankPlace place{BASE, bank};
    const auto speech = wh::assets::load_team_speech(std::vector{place, place}, place, disk.loader());
    REQUIRE(speech.has_value());
    // "<60>\Amazing.wav" is 72 characters; "<60>\Drop.wav" 69: every key is cut.
    CHECK(speech->samples.size() == 108);
    CHECK(speech->samples[0].key.size() == 63);
    CHECK(id_of(*speech, 1, SpeechCategory::AMAZING) == 127 + 54);
}

TEST_CASE("more than six teams or names over the fields fail", "[speech_banks]") {
    Disk disk;
    const SpeechBankPlace english{BASE, "English"};
    CHECK(wh::assets::load_team_speech(std::vector(7, english), english, disk.loader()).error() ==
          SpeechBankError::TOO_MANY_TEAMS);
    CHECK(wh::assets::load_team_speech(std::vector{SpeechBankPlace{BASE, std::string(65, 'x')}}, english, disk.loader())
              .error() == SpeechBankError::NAME_TOO_LONG);
    CHECK(wh::assets::load_team_speech({}, SpeechBankPlace{std::string(129, 'x'), "English"}, disk.loader()).error() ==
          SpeechBankError::NAME_TOO_LONG);
    CHECK(wh::assets::load_team_speech({}, english, disk.loader())->samples.empty());
}

TEST_CASE("a team's bank is in the data root's folder when built in, else the game folder's", "[speech_banks]") {
    const std::vector<std::uint8_t> russian = {'R', 'u', 's', 's', 'i', 'a', 'n', 0, 'x'};

    CHECK(wh::assets::team_speech_place(true, russian).base == "Data\\user\\speech");
    CHECK(wh::assets::team_speech_place(true, russian).bank == "Russian");
    CHECK(wh::assets::team_speech_place(false, russian).base == "user\\speech");
    CHECK(wh::assets::team_speech_place(false, std::vector<std::uint8_t>{'A', 'b'}).bank == "Ab");
    CHECK(wh::assets::team_speech_place(false, {}).bank.empty());
}

TEST_CASE("each line's sample settled is a step of the loading, a file that doesn't load none", "[speech_banks]") {
    Disk disk{.files = full_bank("English"), .calls = {}};
    // Cad has only "Oh Dear", its second spelling; every other line falls
    // back to English.
    disk.files.insert(BASE + "\\Cad\\Oh Dear.wav");
    const SpeechBankPlace english{BASE, "English"};
    std::size_t steps = 0;
    const auto speech =
        wh::assets::load_team_speech(std::vector<SpeechBankPlace>{english, {BASE, "Cad"}, {BASE, "Empty"}}, english,
                                     disk.loader(), [&steps] { ++steps; });
    REQUIRE(speech.has_value());
    // English loads its 54. The others fall back to English with a line's
    // last spelling, which English lacks for the six lines that have more
    // than one (OhDeer, oof1-oof3, TakeOver, UhOh): Cad settles 48 that way
    // and its own Oh Dear, Empty 48.
    CHECK(steps == 54 + 49 + 48);
}
