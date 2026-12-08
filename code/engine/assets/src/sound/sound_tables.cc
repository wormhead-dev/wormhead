// SPDX-License-Identifier: GPL-3.0-or-later
// The sound paths and the country defaults. The file tables are in
// sound_table_data.cc.
#include <wh/assets/sound/sound_tables.hh>

#include <algorithm>
#include <array>
#include <format>

namespace wh::assets {

namespace {

constexpr std::string_view EFFECTS_FOLDER = "data\\wav\\Effects";
constexpr std::string_view DEFAULT_BANK = "English";
constexpr std::string_view DEFAULT_FANFARE_NAME = "Simple";

struct CountryBank {
    std::int32_t country;
    std::string_view bank;
};

// The default speech bank by country.
constexpr std::array<CountryBank, 30> COUNTRY_BANKS{{
    {2, "Hispanic"},  {3, "Australian"}, {4, "German"},     {5, "French"},   {6, "Portuguese"},  {12, "Danish-Pyrus"},
    {13, "Finnish"},  {14, "French"},    {15, "Russian"},   {16, "German"},  {17, "Greek"},      {19, "Hungarian"},
    {23, "American"}, {24, "American"},  {25, "Irish"},     {27, "Italian"}, {29, "German"},     {30, "German"},
    {33, "Spanish"},  {35, "Dutch"},     {37, "Norwegian"}, {38, "Polish"},  {39, "Portuguese"}, {40, "Spanish"},
    {42, "Russian"},  {44, "Africaan"},  {45, "Spanish"},   {46, "Swedish"}, {47, "German"},     {49, "American"},
}};

// The default fanfare, for countries 1-49.
constexpr std::array<std::string_view, 49> COUNTRY_FANFARES{
    "UK",        "Argentina",    "Australia", "Austria", "Belgium",       "Brazil",
    "Canada",    "Croatia",      "Simple",    "Cyprus",  "Simple",        "Denmark",
    "Finland",   "France",       "Simple",    "Germany", "Greece",        "Simple",
    "Hungary",   "Iceland",      "India",     "Simple",  "Psycho Laugh",  "Psycho Laugh",
    "Ireland",   "Israel",       "Italy",     "Japan",   "Leichtenstein", "Luxembourg",
    "Simple",    "Malta",        "Mexico",    "Morocco", "Netherlands",   "New Zealand",
    "Norway",    "Poland",       "Portugal",  "Simple",  "Romania",       "Russia",
    "Singapore", "South Africa", "Spain",     "Sweden",  "Switzerland",   "Turkey",
    "USA",
};

constexpr std::array<std::string_view, 13> MATCH_TRACKS{
    "ingame-01-generic.wav", "ingame-02-cavern.wav",           "ingame-03-jungle.wav",     "ingame-04-battlezone.wav",
    "ingame-05-forest.wav",  "ingame-06-weird-alien-plan.wav", "ingame-07-outerspace.wav", "ingame-08-desert.wav",
    "ingame-09-hell.wav",    "ingame-10-mech-workshop.wav",    "ingame-11-rain&surf.wav",  "suddendeath2-loop.wav",
    "suddendeath1-loop.wav",
};

}  // namespace

std::optional<std::string> effect_path(EffectSample id) {
    const auto files = effect_files();
    const auto file = std::ranges::find(files, id, &EffectFile::id);
    if (file == files.end()) {
        return std::nullopt;
    }

    return std::format("{}\\{}.wav", EFFECTS_FOLDER, file->name);
}

std::string_view default_speech_bank(std::int32_t country) {
    const auto found = std::ranges::find(COUNTRY_BANKS, country, &CountryBank::country);
    return found == COUNTRY_BANKS.end() ? DEFAULT_BANK : found->bank;
}

std::string_view default_fanfare(std::int32_t country) {
    if (country < 1 || country > static_cast<std::int32_t>(COUNTRY_FANFARES.size())) {
        return DEFAULT_FANFARE_NAME;
    }

    return COUNTRY_FANFARES[static_cast<std::size_t>(country - 1)];
}

std::optional<std::string_view> match_track_file(std::int32_t track) {
    if (track < 1 || track > static_cast<std::int32_t>(MATCH_TRACKS.size())) {
        return std::nullopt;
    }

    return MATCH_TRACKS[static_cast<std::size_t>(track - 1)];
}

}  // namespace wh::assets
