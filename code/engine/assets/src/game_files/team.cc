// SPDX-License-Identifier: GPL-3.0-or-later
// Teams: the team file's reader and writer, the older versions'
// descrambler, and the flag and grave BMPs.
#include <wh/assets/game_files/team.hh>

#include <byte_stream.hh>

#include <wh/assets/pictures/bmp.hh>

#include <algorithm>
#include <bit>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>

namespace wh::assets {

namespace {

constexpr std::array<std::uint8_t, 3> MAGIC{'W', 'G', 'T'};
constexpr std::size_t MISSIONS_WON_OFFSET = 3;
constexpr std::size_t VERSION_OFFSET = 4;
constexpr std::size_t COUNT_OFFSET = 5;
constexpr std::size_t UNLOCK_BYTES_OFFSET = 6;
constexpr std::size_t UNLOCK_BYTE_COUNT = 5;
constexpr std::size_t PALETTE_BYTES = TEAM_PALETTE_SIZE * 4;
constexpr std::uint8_t LOBBY_PLAYER_PER_LEVEL = 0xEC;  // -20 in an 8-bit multiply
constexpr std::int8_t EDITOR_CUSTOM_GRAVE = -1;
constexpr std::int8_t BUILT_IN_GRAVE_COUNT = 6;

struct UnlockBit {
    std::uint8_t header_byte;
    std::uint8_t bit;
    TeamUnlock unlock;
};

// The loader's order; bits not listed are dropped.
constexpr std::array<UnlockBit, TEAM_UNLOCK_COUNT> UNLOCK_BITS{{
    {6, 0, TeamUnlock::WEAPON_EDITOR_03}, {6, 1, TeamUnlock::WEAPON_EDITOR_04},    {6, 2, TeamUnlock::WEAPON_EDITOR_05},
    {6, 3, TeamUnlock::WEAPON_EDITOR_06}, {6, 4, TeamUnlock::WEAPON_EDITOR_07},    {7, 0, TeamUnlock::WEAPON_EDITOR_08},
    {7, 1, TeamUnlock::WEAPON_EDITOR_10}, {7, 2, TeamUnlock::WEAPON_EDITOR_11},    {7, 3, TeamUnlock::WEAPON_EDITOR_12},
    {7, 4, TeamUnlock::WEAPON_EDITOR_09}, {8, 0, TeamUnlock::GOD_WORMS},           {8, 1, TeamUnlock::BLOOD},
    {8, 2, TeamUnlock::SHEEP_HEAVEN},     {9, 0, TeamUnlock::INDESTRUCTIBLE_LAND}, {9, 1, TeamUnlock::UNKNOWN_14},
    {10, 0, TeamUnlock::UNKNOWN_15},      {10, 1, TeamUnlock::UNKNOWN_16},         {10, 2, TeamUnlock::UNKNOWN_17},
    {10, 3, TeamUnlock::UNKNOWN_18},
}};

constexpr std::uint8_t bit_mask(std::uint8_t bit) { return static_cast<std::uint8_t>(1U << bit); }

// The bits of each unlock byte the loader looks at.
constexpr std::array<std::uint8_t, UNLOCK_BYTE_COUNT> READ_UNLOCK_MASKS = [] {
    std::array<std::uint8_t, UNLOCK_BYTE_COUNT> masks{};

    for (const UnlockBit& entry : UNLOCK_BITS) {
        std::uint8_t& mask = masks[entry.header_byte - UNLOCK_BYTES_OFFSET];
        mask = static_cast<std::uint8_t>(mask | bit_mask(entry.bit));
    }

    return masks;
}();

template <std::size_t Size>
bool read_into(ByteStream& stream, std::array<std::uint8_t, Size>& out) {
    const auto bytes = stream.take(Size);
    if (!bytes) {
        return false;
    }

    std::ranges::copy(*bytes, out.begin());
    return true;
}

bool read_palette(ByteStream& stream, std::array<TeamPaletteEntry, TEAM_PALETTE_SIZE>& palette) {
    const auto bytes = stream.take(PALETTE_BYTES);
    if (!bytes) {
        return false;
    }

    for (std::size_t index = 0; index < TEAM_PALETTE_SIZE; ++index) {
        const auto entry = bytes->subspan(index * 4, 4);
        palette[index] = TeamPaletteEntry{Rgb{entry[0], entry[1], entry[2]}, entry[3]};
    }

    return true;
}

template <class Picture>
bool read_picture(ByteStream& stream, Picture& picture) {
    return read_palette(stream, picture.palette) && read_into(stream, picture.pixels);
}

std::optional<std::int8_t> read_s8(ByteStream& stream) {
    const auto value = stream.u8();
    if (!value) {
        return std::nullopt;
    }

    return std::bit_cast<std::int8_t>(*value);
}

// One record, field by field as the loader reads it.
std::expected<Team, TeamFileError> read_team(ByteStream& stream) {
    constexpr auto TRUNCATED = std::unexpected(TeamFileError::TRUNCATED_RECORD);
    Team team;
    if (!read_into(stream, team.name)) {
        return TRUNCATED;
    }

    for (TeamName& worm : team.worm_names) {
        if (!read_into(stream, worm)) {
            return TRUNCATED;
        }
    }

    const auto cpu_level = stream.u8();
    if (!cpu_level) {
        return TRUNCATED;
    }

    team.cpu_level = *cpu_level;

    if (!read_into(stream, team.speech_bank)) {
        return TRUNCATED;
    }

    const auto speech_bank_built_in = stream.u8();
    if (!speech_bank_built_in) {
        return TRUNCATED;
    }

    team.speech_bank_built_in = *speech_bank_built_in;

    if (!read_into(stream, team.fanfare)) {
        return TRUNCATED;
    }

    const auto fanfare_built_in = stream.u8();
    if (!fanfare_built_in) {
        return TRUNCATED;
    }

    team.fanfare_built_in = *fanfare_built_in;
    const auto grave = read_s8(stream);
    if (!grave) {
        return TRUNCATED;
    }

    team.grave = *grave;

    if (team.grave < 0) {
        // A short read in here returns without a message.
        CustomGrave custom;
        if (!read_into(stream, custom.file) || !read_picture(stream, custom.picture)) {
            return std::unexpected(TeamFileError::TRUNCATED_CUSTOM_GRAVE);
        }

        team.custom_grave = custom;
    }

    const auto team_weapon = stream.u8();
    if (!team_weapon) {
        return TRUNCATED;
    }

    team.team_weapon = static_cast<TeamWeapon>(*team_weapon);

    for (TeamStat& stat : team.statistics) {
        const auto multiplayer = stream.u32();
        const auto deathmatch = stream.u32();
        if (!multiplayer || !deathmatch) {
            return TRUNCATED;
        }

        stat = TeamStat{*multiplayer, *deathmatch};
    }

    // One 264-byte read.
    const auto missions = stream.take(TEAM_MISSION_COUNT * 8);
    if (!missions) {
        return TRUNCATED;
    }

    // The block holds every mission, so no read in it runs short.
    ByteStream mission_stream(*missions);

    for (TeamMission& mission : team.missions) {
        mission.failed_attempts = mission_stream.u8().value();
        std::ranges::copy(mission_stream.take(mission.padding.size()).value(), mission.padding.begin());
        mission.medal = static_cast<Medal>(mission_stream.u32().value());
    }

    if (!read_into(stream, team.flag_file)) {
        return TRUNCATED;
    }

    const auto flag_built_in = stream.u8();
    if (!flag_built_in) {
        return TRUNCATED;
    }

    team.flag_built_in = *flag_built_in;

    if (!read_picture(stream, team.flag)) {
        return TRUNCATED;
    }

    const auto rank = read_s8(stream);
    if (!rank) {
        return TRUNCATED;
    }

    team.deathmatch_rank = *rank;
    const auto scores = stream.take(TEAM_TRAINING_SLOTS * 4);
    if (!scores) {
        return TRUNCATED;
    }

    ByteStream score_stream(*scores);

    for (std::int32_t& score : team.training_scores) {
        score = std::bit_cast<std::int32_t>(score_stream.u32().value_or(0));
    }

    const auto medals = stream.take(TEAM_TRAINING_SLOTS);
    if (!medals) {
        return TRUNCATED;
    }

    std::ranges::transform(*medals, team.training_medals.begin(),
                           [](std::uint8_t medal) { return std::bit_cast<std::int8_t>(medal); });

    if (!read_into(stream, team.tail)) {
        return TRUNCATED;
    }

    return team;
}

class Writer {
public:
    void byte(std::uint8_t value) { bytes_.push_back(value); }

    void signed_byte(std::int8_t value) { byte(std::bit_cast<std::uint8_t>(value)); }

    void u32(std::uint32_t value) {
        for (std::uint32_t shift = 0; shift < 32; shift += 8) {
            byte(static_cast<std::uint8_t>(value >> shift));
        }
    }

    void bytes(std::span<const std::uint8_t> values) { bytes_.insert(bytes_.end(), values.begin(), values.end()); }

    void palette(const std::array<TeamPaletteEntry, TEAM_PALETTE_SIZE>& entries) {
        for (const TeamPaletteEntry& entry : entries) {
            byte(entry.colour.red);
            byte(entry.colour.green);
            byte(entry.colour.blue);
            byte(entry.unused);
        }
    }

    template <class Picture>
    void picture(const Picture& value) {
        palette(value.palette);
        bytes(value.pixels);
    }

    [[nodiscard]] std::vector<std::uint8_t> take() { return std::move(bytes_); }

private:
    std::vector<std::uint8_t> bytes_;
};

// Bytes put at offsets of a loaded team.
class Placer {
public:
    explicit Placer(std::array<std::uint8_t, LOADED_TEAM_SIZE>& bytes) : bytes_(bytes) {}

    void byte(std::size_t at, std::uint8_t value) { bytes_.at(at) = value; }

    void bytes(std::size_t at, std::span<const std::uint8_t> values) {
        std::ranges::copy(values, bytes_.begin() + static_cast<std::ptrdiff_t>(at));
    }

    void u32(std::size_t at, std::uint32_t value) {
        for (std::size_t index = 0; index < 4; ++index) {
            byte(at + index, static_cast<std::uint8_t>(value >> (8 * index)));
        }
    }

    template <class Picture>
    void picture(std::size_t at, const Picture& value) {
        for (const TeamPaletteEntry& entry : value.palette) {
            byte(at, entry.colour.red);
            byte(at + 1, entry.colour.green);
            byte(at + 2, entry.colour.blue);
            byte(at + 3, entry.unused);
            at += 4;
        }

        bytes(at, value.pixels);
    }

private:
    std::array<std::uint8_t, LOADED_TEAM_SIZE>& bytes_;
};

// Where the loader's reads land (less the record's 36-byte offset in the
// store).
namespace loaded {
constexpr std::size_t NAME = 1;
constexpr std::size_t WORM_NAMES = 18;
constexpr std::size_t CPU_LEVEL = 154;
constexpr std::size_t SPEECH_BANK = 155;
constexpr std::size_t SPEECH_BANK_BUILT_IN = 188;
constexpr std::size_t FANFARE = 189;
constexpr std::size_t FANFARE_BUILT_IN = 222;
constexpr std::size_t GRAVE = 223;
constexpr std::size_t GRAVE_FILE = 224;
constexpr std::size_t GRAVE_PICTURE = 257;
constexpr std::size_t TEAM_WEAPON = 2049;
constexpr std::size_t STATISTICS = 2052;
constexpr std::size_t STATISTIC_STRIDE = 12;
constexpr std::size_t MISSIONS = 2112;
constexpr std::size_t MISSION_SIZE = 8;
constexpr std::size_t FLAG_FILE = 2376;
constexpr std::size_t FLAG_BUILT_IN = 2409;
constexpr std::size_t FLAG_PICTURE = 2410;
constexpr std::size_t DEATHMATCH_RANK = 3774;
constexpr std::size_t TRAINING_SCORES = 3776;
constexpr std::size_t TRAINING_MEDALS = 3840;
}  // namespace loaded

// The writer's order.
void write_team(Writer& out, const Team& team) {
    out.bytes(team.name);

    for (const TeamName& worm : team.worm_names) {
        out.bytes(worm);
    }

    out.byte(team.cpu_level);
    out.bytes(team.speech_bank);
    out.byte(team.speech_bank_built_in);
    out.bytes(team.fanfare);
    out.byte(team.fanfare_built_in);
    out.signed_byte(team.grave);

    if (team.grave < 0) {
        const CustomGrave custom = team.custom_grave.value_or(CustomGrave{});
        out.bytes(custom.file);
        out.picture(custom.picture);
    }

    out.byte(std::to_underlying(team.team_weapon));

    for (const TeamStat& stat : team.statistics) {
        out.u32(stat.multiplayer);
        out.u32(stat.deathmatch);
    }

    for (const TeamMission& mission : team.missions) {
        out.byte(mission.failed_attempts);
        out.bytes(mission.padding);
        out.u32(std::to_underlying(mission.medal));
    }

    out.bytes(team.flag_file);
    out.byte(team.flag_built_in);
    out.picture(team.flag);
    out.signed_byte(team.deathmatch_rank);

    for (const std::int32_t score : team.training_scores) {
        out.u32(std::bit_cast<std::uint32_t>(score));
    }

    for (const std::int8_t medal : team.training_medals) {
        out.signed_byte(medal);
    }

    out.bytes(team.tail);
}

template <std::size_t Size>
std::string field_text(const std::array<std::uint8_t, Size>& field, std::size_t limit) {
    std::string text;

    for (std::size_t index = 0; index < limit && field[index] != 0; ++index) {
        text.push_back(static_cast<char>(field[index]));
    }

    return text;
}

template <std::size_t Size>
std::array<std::uint8_t, Size> make_field(std::string_view text, std::size_t limit) {
    std::array<std::uint8_t, Size> field{};

    for (std::size_t index = 0; index < std::min(limit, text.size()); ++index) {
        field[index] = static_cast<std::uint8_t>(text[index]);
    }

    return field;
}

TeamFileFailure header_failure(TeamFileError error) { return TeamFileFailure{error, 0, TeamFile{}}; }

// BMP header fields (BITMAPFILEHEADER + BITMAPINFOHEADER).
constexpr std::size_t BMP_HEADERS_SIZE = 54;
constexpr std::size_t BMP_INFO_SIZE = 40;
constexpr std::size_t BMP_PIXEL_OFFSET_AT = 10;
constexpr std::size_t BMP_INFO_SIZE_AT = 14;
constexpr std::size_t BMP_WIDTH_AT = 18;
constexpr std::size_t BMP_HEIGHT_AT = 22;
constexpr std::size_t BMP_PLANES_AT = 26;
constexpr std::size_t BMP_BIT_COUNT_AT = 28;
constexpr std::size_t BMP_COMPRESSION_AT = 30;
constexpr std::size_t BMP_COLOURS_USED_AT = 46;
constexpr std::uint16_t BMP_BIT_COUNT = 8;

std::uint32_t le32(std::span<const std::uint8_t> bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) | (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

std::uint16_t le16(std::span<const std::uint8_t> bytes, std::size_t offset) {
    return static_cast<std::uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
}

// Where a BMP that WA.exe reads as this project does keeps its pixels.
struct BmpLayout {
    std::uint32_t pixel_offset = 0;
    bool short_colour_table = false;
    // LoadImageA's DIB section takes each pixel by its colour: the first
    // entry of the file's table with the same red, green and blue.
    std::array<std::uint8_t, TEAM_PALETTE_SIZE> first_of_colour{};
};

std::expected<BmpLayout, TeamPictureError> check_bmp(std::span<const std::uint8_t> bmp, std::size_t picture_width,
                                                     std::size_t picture_height) {
    if (bmp.size() < BMP_HEADERS_SIZE || bmp[0] != 'B' || bmp[1] != 'M') {
        return std::unexpected(TeamPictureError::NOT_BMP);
    }

    const std::uint32_t pixel_offset = le32(bmp, BMP_PIXEL_OFFSET_AT);
    const std::uint32_t colours_used = le32(bmp, BMP_COLOURS_USED_AT);
    const std::size_t colours = colours_used == 0 ? TEAM_PALETTE_SIZE : colours_used;
    if (le32(bmp, BMP_INFO_SIZE_AT) != BMP_INFO_SIZE || le16(bmp, BMP_PLANES_AT) != 1 || colours > TEAM_PALETTE_SIZE ||
        pixel_offset != BMP_HEADERS_SIZE + colours * 4) {
        return std::unexpected(TeamPictureError::UNSUPPORTED_HEADER);
    }

    if (static_cast<BmpCompression>(le32(bmp, BMP_COMPRESSION_AT)) != BmpCompression::UNCOMPRESSED) {
        return std::unexpected(TeamPictureError::COMPRESSED);
    }

    if (le16(bmp, BMP_BIT_COUNT_AT) != BMP_BIT_COUNT) {
        return std::unexpected(TeamPictureError::BIT_DEPTH);
    }

    const auto columns = std::bit_cast<std::int32_t>(le32(bmp, BMP_WIDTH_AT));
    const auto rows = std::bit_cast<std::int32_t>(le32(bmp, BMP_HEIGHT_AT));
    if (rows < 0) {
        return std::unexpected(TeamPictureError::TOP_DOWN);
    }

    if (std::cmp_not_equal(columns, picture_width) || std::cmp_not_equal(rows, picture_height)) {
        return std::unexpected(TeamPictureError::SIZE_MISMATCH);
    }

    // 1 << 8 entries from offset 54, whatever the header says.
    if (bmp.size() < BMP_HEADERS_SIZE + PALETTE_BYTES) {
        return std::unexpected(TeamPictureError::TRUNCATED_COLOUR_TABLE);
    }

    if (bmp.size() - pixel_offset < picture_width * picture_height) {
        return std::unexpected(TeamPictureError::TRUNCATED_PIXELS);
    }

    const auto pixels = bmp.subspan(pixel_offset, picture_width * picture_height);
    if (std::ranges::any_of(pixels, [&](std::uint8_t pixel) { return pixel >= colours; })) {
        return std::unexpected(TeamPictureError::PIXEL_PAST_COLOUR_TABLE);
    }

    BmpLayout layout{.pixel_offset = pixel_offset, .short_colour_table = colours < TEAM_PALETTE_SIZE};
    const auto table = bmp.subspan(BMP_HEADERS_SIZE, colours * 4);
    const auto colour_of = [&](std::size_t index) { return table.subspan(index * 4, 3); };

    for (std::size_t index = 0; index < colours; ++index) {
        std::size_t first = 0;
        while (!std::ranges::equal(colour_of(first), colour_of(index))) {
            ++first;
        }

        layout.first_of_colour[index] = static_cast<std::uint8_t>(first);
    }

    return layout;
}

template <class Picture>
std::expected<LoadedTeamPicture<Picture>, TeamPictureError> read_bmp_picture(std::span<const std::uint8_t> bmp) {
    // 8-bit rows of these widths need no padding, so a row is width bytes.
    static_assert(Picture::WIDTH % 4 == 0);
    const auto layout = check_bmp(bmp, Picture::WIDTH, Picture::HEIGHT);
    if (!layout) {
        return std::unexpected(layout.error());
    }

    LoadedTeamPicture<Picture> loaded;
    loaded.short_colour_table = layout->short_colour_table;

    for (std::size_t index = 0; index < TEAM_PALETTE_SIZE; ++index) {
        // An RGBQUAD is blue, green, red; the record keeps red, green, blue
        // and a 0.
        const auto quad = bmp.subspan(BMP_HEADERS_SIZE + index * 4, 4);
        loaded.picture.palette[index] = TeamPaletteEntry{Rgb{quad[2], quad[1], quad[0]}, 0};
    }

    // Bottom-up rows: the record's top row is the file's last.
    const auto pixels = bmp.subspan(layout->pixel_offset, Picture::WIDTH * Picture::HEIGHT);

    for (std::size_t row = 0; row < Picture::HEIGHT; ++row) {
        const auto source = pixels.subspan((Picture::HEIGHT - 1 - row) * Picture::WIDTH, Picture::WIDTH);
        std::ranges::transform(source, std::span(loaded.picture.pixels).subspan(row * Picture::WIDTH).begin(),
                               [&](std::uint8_t pixel) { return layout->first_of_colour[pixel]; });
    }

    return loaded;
}

}  // namespace

bool TeamUnlocks::has(TeamUnlock unlock) const { return granted[std::to_underlying(unlock)]; }

void TeamUnlocks::set(TeamUnlock unlock, bool value) { granted[std::to_underlying(unlock)] = value; }

std::string team_text(const TeamName& name) { return field_text(name, TEAM_NAME_SIZE - 1); }

std::string team_text(const TeamPath& path) { return field_text(path, TEAM_PATH_SIZE); }

TeamName make_team_name(std::string_view text) { return make_field<TEAM_NAME_SIZE>(text, TEAM_NAME_SIZE - 1); }

TeamPath make_team_path(std::string_view text) { return make_field<TEAM_PATH_SIZE>(text, TEAM_PATH_SIZE); }

TeamStat Team::statistic(TeamStatistic statistic) const { return statistics[std::to_underlying(statistic)]; }

std::optional<TeamWeapon> Team::weapon() const {
    if (std::to_underlying(team_weapon) >= TEAM_WEAPON_COUNT) {
        return std::nullopt;
    }

    return team_weapon;
}

std::int8_t Team::lobby_player() const {
    return std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(cpu_level * LOBBY_PLAYER_PER_LEVEL));
}

std::int32_t Team::roster_grave() const { return grave + 1; }

std::size_t Team::record_size() const { return TEAM_RECORD_SIZE + (grave < 0 ? TEAM_CUSTOM_GRAVE_SIZE : 0); }

std::expected<TeamFileRead, TeamFileFailure> read_team_file(std::span<const std::uint8_t> file) {
    // The descrambler looks at two bytes first, the loader at the length and
    // then the magic.
    if (file.size() >= 2 && (file[0] != MAGIC[0] || file[1] != MAGIC[1])) {
        return std::unexpected(header_failure(TeamFileError::SCRAMBLED));
    }

    if (file.size() < TEAM_FILE_HEADER_SIZE) {
        return std::unexpected(header_failure(TeamFileError::TRUNCATED_HEADER));
    }

    if (file[2] != MAGIC[2]) {
        return std::unexpected(header_failure(TeamFileError::BAD_MAGIC));
    }

    TeamFileRead read;
    read.file.missions_won = std::bit_cast<std::int8_t>(file[MISSIONS_WON_OFFSET]);
    read.file.version = file[VERSION_OFFSET];

    for (const UnlockBit& entry : UNLOCK_BITS) {
        read.file.unlocks.set(entry.unlock, (file[entry.header_byte] & bit_mask(entry.bit)) != 0);
    }

    for (std::size_t index = 0; index < UNLOCK_BYTE_COUNT; ++index) {
        if ((file[UNLOCK_BYTES_OFFSET + index] & ~READ_UNLOCK_MASKS[index]) != 0) {
            read.warnings.push_back(TeamFileWarning::UNDEFINED_UNLOCK_BITS);
            break;
        }
    }

    // A signed count, clamped to 32; a negative one reads nothing.
    std::int32_t count = std::bit_cast<std::int8_t>(file[COUNT_OFFSET]);
    if (count > static_cast<std::int32_t>(MAX_STORED_TEAMS)) {
        count = static_cast<std::int32_t>(MAX_STORED_TEAMS);
        read.warnings.push_back(TeamFileWarning::COUNT_CLAMPED);
    } else if (count < 0) {
        count = 0;
        read.warnings.push_back(TeamFileWarning::NEGATIVE_COUNT);
    }

    ByteStream stream(file);
    stream.seek(TEAM_FILE_HEADER_SIZE);

    for (std::int32_t index = 0; index < count; ++index) {
        auto team = read_team(stream);
        if (!team) {
            return std::unexpected(
                TeamFileFailure{team.error(), static_cast<std::size_t>(index), std::move(read.file)});
        }

        read.file.teams.push_back(*team);
    }

    if (stream.remaining() != 0) {
        read.warnings.push_back(TeamFileWarning::TRAILING_BYTES);
    }

    return read;
}

// The loader's read loop: a name's 17th byte and the byte after each path
// are zero.
std::array<std::uint8_t, LOADED_TEAM_SIZE> loaded_team(const Team& team) {
    std::array<std::uint8_t, LOADED_TEAM_SIZE> bytes{};
    Placer out(bytes);
    out.byte(0, 1);
    out.bytes(loaded::NAME, std::span(team.name).first(TEAM_NAME_SIZE - 1));

    for (std::size_t worm = 0; worm < TEAM_WORM_COUNT; ++worm) {
        out.bytes(loaded::WORM_NAMES + (worm * TEAM_NAME_SIZE),
                  std::span(team.worm_names.at(worm)).first(TEAM_NAME_SIZE - 1));
    }

    out.byte(loaded::CPU_LEVEL, team.cpu_level);
    out.bytes(loaded::SPEECH_BANK, team.speech_bank);
    out.byte(loaded::SPEECH_BANK_BUILT_IN, team.speech_bank_built_in);
    out.bytes(loaded::FANFARE, team.fanfare);
    out.byte(loaded::FANFARE_BUILT_IN, team.fanfare_built_in);
    out.byte(loaded::GRAVE, std::bit_cast<std::uint8_t>(team.grave));

    // The file holds one only for a negative grave; a loaded team keeps any.
    if (team.custom_grave) {
        out.bytes(loaded::GRAVE_FILE, team.custom_grave->file);
        out.picture(loaded::GRAVE_PICTURE, team.custom_grave->picture);
    }

    out.byte(loaded::TEAM_WEAPON, std::to_underlying(team.team_weapon));

    for (std::size_t index = 0; index < TEAM_STATISTIC_COUNT; ++index) {
        const std::size_t at = loaded::STATISTICS + (index * loaded::STATISTIC_STRIDE);
        out.u32(at, team.statistics.at(index).multiplayer);
        out.u32(at + 4, team.statistics.at(index).deathmatch);
    }

    for (std::size_t index = 0; index < TEAM_MISSION_COUNT; ++index) {
        const std::size_t at = loaded::MISSIONS + (index * loaded::MISSION_SIZE);
        const TeamMission& mission = team.missions.at(index);
        out.byte(at, mission.failed_attempts);
        out.bytes(at + 1, mission.padding);
        out.u32(at + 4, std::to_underlying(mission.medal));
    }

    out.bytes(loaded::FLAG_FILE, team.flag_file);
    out.byte(loaded::FLAG_BUILT_IN, team.flag_built_in);
    out.picture(loaded::FLAG_PICTURE, team.flag);
    out.byte(loaded::DEATHMATCH_RANK, std::bit_cast<std::uint8_t>(team.deathmatch_rank));

    for (std::size_t index = 0; index < TEAM_TRAINING_SLOTS; ++index) {
        out.u32(loaded::TRAINING_SCORES + (index * 4), std::bit_cast<std::uint32_t>(team.training_scores.at(index)));
        out.byte(loaded::TRAINING_MEDALS + index, std::bit_cast<std::uint8_t>(team.training_medals.at(index)));
    }

    return bytes;
}

std::expected<std::vector<std::uint8_t>, TeamWriteError> write_team_file(const TeamFile& file) {
    if (file.teams.size() > MAX_STORED_TEAMS) {
        return std::unexpected(TeamWriteError::TOO_MANY_TEAMS);
    }

    std::array<std::uint8_t, UNLOCK_BYTE_COUNT> unlock_bytes{};

    for (const UnlockBit& entry : UNLOCK_BITS) {
        if (!file.unlocks.has(entry.unlock)) {
            continue;
        }

        std::uint8_t& unlock_byte = unlock_bytes[entry.header_byte - UNLOCK_BYTES_OFFSET];
        unlock_byte = static_cast<std::uint8_t>(unlock_byte | bit_mask(entry.bit));
    }

    Writer out;
    out.bytes(MAGIC);
    out.signed_byte(file.missions_won);
    out.byte(TEAM_FILE_WRITER_VERSION);
    out.byte(static_cast<std::uint8_t>(file.teams.size()));
    out.bytes(unlock_bytes);

    for (const Team& team : file.teams) {
        write_team(out, team);
    }

    return out.take();
}

std::vector<std::uint8_t> descramble_team_file(std::span<const std::uint8_t> file, std::uint8_t seed) {
    std::vector<std::uint8_t> bytes(file.begin(), file.end());
    const std::size_t size = bytes.size();
    if (size < 2 || (bytes[0] == MAGIC[0] && bytes[1] == MAGIC[1])) {
        return bytes;
    }

    bytes[0] = static_cast<std::uint8_t>(bytes[0] - seed);

    // Forward, each byte less the next one as it still is.
    for (std::size_t index = 0; index + 1 < size; ++index) {
        bytes[index] = static_cast<std::uint8_t>(bytes[index] - bytes[index + 1]);
    }

    bytes[size - 1] = static_cast<std::uint8_t>(bytes[size - 1] >> 1);

    // Backward, each byte less the one before it after the forward pass.
    for (std::size_t index = size - 1; index > 0; --index) {
        bytes[index] = static_cast<std::uint8_t>(bytes[index] - bytes[index - 1]);
    }

    bytes[0] = MAGIC[0];
    bytes[1] = MAGIC[1];
    return bytes;
}

std::vector<TeamIssue> check_team(const Team& team) {
    const auto medal_in_range = [](std::int64_t medal) {
        return medal >= std::to_underlying(Medal::NONE) && medal <= std::to_underlying(Medal::GOLD);
    };
    std::vector<TeamIssue> issues;

    if (team.cpu_level > MAX_CPU_LEVEL) {
        issues.push_back(TeamIssue::CPU_LEVEL_OUT_OF_RANGE);
    }

    if (team.grave < EDITOR_CUSTOM_GRAVE || team.grave >= BUILT_IN_GRAVE_COUNT) {
        issues.push_back(TeamIssue::GRAVE_OUT_OF_RANGE);
    }

    if (std::to_underlying(team.team_weapon) >= TEAM_WEAPON_COUNT) {
        issues.push_back(TeamIssue::TEAM_WEAPON_OUT_OF_RANGE);
    }

    if (!std::ranges::all_of(team.missions, medal_in_range,
                             [](const TeamMission& mission) { return std::to_underlying(mission.medal); })) {
        issues.push_back(TeamIssue::MISSION_MEDAL_OUT_OF_RANGE);
    }

    if (!std::ranges::all_of(team.training_medals, medal_in_range)) {
        issues.push_back(TeamIssue::TRAINING_MEDAL_OUT_OF_RANGE);
    }

    return issues;
}

std::expected<LoadedTeamPicture<FlagPicture>, TeamPictureError> read_flag_picture(std::span<const std::uint8_t> bmp) {
    return read_bmp_picture<FlagPicture>(bmp);
}

std::expected<LoadedTeamPicture<GravePicture>, TeamPictureError> read_grave_picture(std::span<const std::uint8_t> bmp) {
    return read_bmp_picture<GravePicture>(bmp);
}

}  // namespace wh::assets
