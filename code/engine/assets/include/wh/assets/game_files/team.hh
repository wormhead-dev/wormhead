// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::team -- WA.exe 3.8.1's team file, User\Teams\WG.WGT, its
// reading, writing and the older versions' descrambling, and the flag and
// grave pictures a team record carries.
//
// A file is an 11-byte header and `count` team records back to back:
//   "WGT", missions won (s8), version (written as 4, never read),
//   count (s8: above 32 reads 32, negative reads none), 5 unlock bytes
// A record is 2032 bytes, or 3856 when its grave is negative: a custom
// grave's file name, palette and pixels follow the grave byte. Matches and
// replays use the pictures embedded in the record; the BMP files are read
// only by the team editor.
//
// Which file to read (the backups, the default team set WA.exe writes when
// WG.WGT is missing) is the caller's policy, as are the message boxes WA.exe
// shows; this reads and writes the bytes.
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::assets {

inline constexpr std::size_t TEAM_FILE_HEADER_SIZE = 11;
inline constexpr std::size_t MAX_STORED_TEAMS = 32;
inline constexpr std::uint8_t TEAM_FILE_WRITER_VERSION = 4;
inline constexpr std::size_t TEAM_NAME_SIZE = 17;  // 16 characters; WA.exe forces the 17th byte to 0
inline constexpr std::size_t TEAM_PATH_SIZE = 32;  // no room for the NUL; WA.exe adds one after the field
inline constexpr std::size_t TEAM_WORM_COUNT = 8;
inline constexpr std::size_t TEAM_STATISTIC_COUNT = 5;
inline constexpr std::size_t TEAM_MISSION_COUNT = 33;
inline constexpr std::size_t TEAM_TRAINING_SLOTS = 16;
inline constexpr std::size_t TEAM_TAIL_SIZE = 28;
inline constexpr std::size_t TEAM_RECORD_SIZE = 2032;
inline constexpr std::size_t TEAM_CUSTOM_GRAVE_SIZE = 1824;
inline constexpr std::size_t TEAM_UNLOCK_COUNT = 19;
inline constexpr std::size_t TEAM_PALETTE_SIZE = 256;
inline constexpr std::uint8_t MAX_CPU_LEVEL = 5;

// The unlock ids the game grants. Missions, training and deathmatch grant
// them; each gates a scheme option or a weapon-editor control.
enum class TeamUnlock : std::uint8_t {
    BLOOD = 0,                // scheme option byte 0x19
    SHEEP_HEAVEN = 1,         // scheme option byte 0x1B
    GOD_WORMS = 2,            // scheme option byte 0x1C
    WEAPON_EDITOR_03 = 3,     // 3-12: weapon-editor controls, not yet named
    WEAPON_EDITOR_04 = 4,
    WEAPON_EDITOR_05 = 5,
    WEAPON_EDITOR_06 = 6,
    WEAPON_EDITOR_07 = 7,
    WEAPON_EDITOR_08 = 8,
    WEAPON_EDITOR_09 = 9,
    WEAPON_EDITOR_10 = 10,
    WEAPON_EDITOR_11 = 11,
    WEAPON_EDITOR_12 = 12,
    INDESTRUCTIBLE_LAND = 13,  // scheme option byte 0x1D
    UNKNOWN_14 = 14,         // only counted by the options page
    UNKNOWN_15 = 15,         // 15-18: no reader found
    UNKNOWN_16 = 16,
    UNKNOWN_17 = 17,
    UNKNOWN_18 = 18,
};

struct TeamUnlocks {
    std::array<bool, TEAM_UNLOCK_COUNT> granted{};

    [[nodiscard]] bool has(TeamUnlock unlock) const;
    void set(TeamUnlock unlock, bool value);

    friend bool operator==(const TeamUnlocks&, const TeamUnlocks&) = default;
};

// The special weapon a team brings when the scheme has team weapons on.
enum class TeamWeapon : std::uint8_t {
    FLAME_THROWER,
    MOLE_BOMB,
    OLD_WOMAN,
    HOMING_PIGEON,
    SHEEP_LAUNCHER,
    MAD_COW,
    HOLY_GRENADE,
    SUPER_SHEEP,
};
inline constexpr std::size_t TEAM_WEAPON_COUNT = 8;

// The five statistics, in file order.
enum class TeamStatistic : std::uint8_t {
    GAMES_LOST,
    GAMES_WON,
    GAMES_DRAWN,  // nothing in WA.exe adds to it
    KILLS,
    KILLED,
};

// A mission's or a training event's medal; a mission's is a dword.
enum class Medal : std::uint32_t {
    NONE,
    BRONZE,
    SILVER,
    GOLD,
};

// A 17-byte name or a 32-byte path as the file stores it. The bytes after
// the first NUL are what the team editor left there; they are kept so a
// file round-trips.
using TeamName = std::array<std::uint8_t, TEAM_NAME_SIZE>;
using TeamPath = std::array<std::uint8_t, TEAM_PATH_SIZE>;

// The C string WA.exe uses: the bytes up to the first NUL (all of them for
// a 32-byte path; a name's 17th byte is always treated as NUL).
[[nodiscard]] std::string team_text(const TeamName& name);
[[nodiscard]] std::string team_text(const TeamPath& path);
// A field holding `text` and zeros, cut to fit (16 characters for a name).
[[nodiscard]] TeamName make_team_name(std::string_view text);
[[nodiscard]] TeamPath make_team_path(std::string_view text);

// A palette entry as a team record stores it: the colour and a fourth byte
// WA.exe's BMP reader writes as 0 and nothing reads.
struct TeamPaletteEntry {
    Rgb colour;
    std::uint8_t unused = 0;

    friend bool operator==(const TeamPaletteEntry&, const TeamPaletteEntry&) = default;
};

template <std::size_t Width, std::size_t Height>
struct TeamPicture {
    static constexpr std::size_t WIDTH = Width;
    static constexpr std::size_t HEIGHT = Height;

    std::array<TeamPaletteEntry, TEAM_PALETTE_SIZE> palette{};
    std::array<std::uint8_t, Width * Height> pixels{};  // top row first; index 0 is transparent in a match

    friend bool operator==(const TeamPicture&, const TeamPicture&) = default;
};

using FlagPicture = TeamPicture<20, 17>;
using GravePicture = TeamPicture<24, 32>;

struct TeamStat {
    std::uint32_t multiplayer = 0;  // the multiplayer end screens' column
    std::uint32_t deathmatch = 0;   // single-player deathmatch's column

    friend bool operator==(const TeamStat&, const TeamStat&) = default;
};

struct TeamMission {
    std::uint8_t failed_attempts = 0;            // saturates at 0x7F, cleared on a win
    std::array<std::uint8_t, 3> padding{};       // never read or written by WA.exe
    Medal medal = Medal::NONE;

    friend bool operator==(const TeamMission&, const TeamMission&) = default;
};

struct CustomGrave {
    TeamPath file{};  // the BMP's name in User\Graves
    GravePicture picture;

    friend bool operator==(const CustomGrave&, const CustomGrave&) = default;
};

struct Team {
    TeamName name{};
    std::array<TeamName, TEAM_WORM_COUNT> worm_names{};
    std::uint8_t cpu_level = 0;  // 0 human, 1-5 computer
    TeamPath speech_bank{};
    std::uint8_t speech_bank_built_in = 0;  // nonzero: the installed data's User\Speech, else the game's
    TeamPath fanfare{};
    std::uint8_t fanfare_built_in = 0;  // nonzero: the installed data's User\Fanfare, else the game's
    std::int8_t grave = 0;              // negative: custom (-1 from the editor), else grave1-6.spr less 1
    // In the file exactly when grave is negative. A loaded team keeps an
    // old one when the editor picks one of the game's graves, as the team
    // editor writes the grave's name and picture only for a grave below
    // zero; the file then leaves it out.
    std::optional<CustomGrave> custom_grave;
    TeamWeapon team_weapon{};  // 8 and above give none
    std::array<TeamStat, TEAM_STATISTIC_COUNT> statistics{};
    std::array<TeamMission, TEAM_MISSION_COUNT> missions{};
    TeamPath flag_file{};
    std::uint8_t flag_built_in = 0;  // nonzero: User\Flags\Default, else User\Flags
    FlagPicture flag;
    std::int8_t deathmatch_rank = 0;
    std::array<std::int32_t, TEAM_TRAINING_SLOTS> training_scores{};
    std::array<std::int8_t, TEAM_TRAINING_SLOTS> training_medals{};
    // The game writes these bytes unset and never reads them; kept so a file
    // round-trips, zero for a new team.
    std::array<std::uint8_t, TEAM_TAIL_SIZE> tail{};

    [[nodiscard]] TeamStat statistic(TeamStatistic statistic) const;
    [[nodiscard]] std::optional<TeamWeapon> weapon() const;
    // The lobby's player byte: (s8)(cpu_level * -20), 0 for a human, -20 to
    // -100 for the computer.
    [[nodiscard]] std::int8_t lobby_player() const;
    // The match roster's grave: 0 the custom picture, 1-6 grave1-6.spr.
    [[nodiscard]] std::int32_t roster_grave() const;
    [[nodiscard]] std::size_t record_size() const;

    friend bool operator==(const Team&, const Team&) = default;
};

struct TeamFile {
    std::int8_t missions_won = 0;  // the highest mission index won, plus 1
    std::uint8_t version = TEAM_FILE_WRITER_VERSION;  // as read; WA.exe ignores it
    TeamUnlocks unlocks;
    std::vector<Team> teams;

    friend bool operator==(const TeamFile&, const TeamFile&) = default;
};

enum class TeamFileWarning : std::uint8_t {
    COUNT_CLAMPED,          // a count above 32: WA.exe reads 32
    NEGATIVE_COUNT,         // a count of 0x80-0xFF: WA.exe reads no teams
    TRAILING_BYTES,         // bytes after the last team read; the next save drops them
    UNDEFINED_UNLOCK_BITS,  // unlock bits WA.exe does not read; the next save drops them
};

struct TeamFileRead {
    TeamFile file;
    std::vector<TeamFileWarning> warnings;
};

enum class TeamFileError : std::uint8_t {
    TRUNCATED_HEADER,  // under 11 bytes (TEAM_FORMAT_ERROR)
    SCRAMBLED,         // not "WG": an older version's file, see descramble_team_file
    BAD_MAGIC,         // "WG" but not "WGT" (TEAM_FORMAT_ERROR)
    TRUNCATED_RECORD,  // TEAM_FORMAT_ERROR; WA.exe keeps the teams before it but saves nothing
    TRUNCATED_CUSTOM_GRAVE,  // no message; WA.exe keeps the teams before it and saves nothing
};

struct TeamFileFailure {
    TeamFileError error = TeamFileError::TRUNCATED_HEADER;
    std::size_t team = 0;  // the record the file ends in
    TeamFile partial;      // the header and the complete teams before it, as WA.exe keeps them
};

// A team as the game keeps it after reading the file, 3856 bytes a team:
// an in-use byte (1), then the record's fields with a zero after each name
// and path, the custom grave the record holds, statistics 12 bytes apart
// and no tail. WA.exe's lobby builds the team it sends a host from these
// bytes.
inline constexpr std::size_t LOADED_TEAM_SIZE = 3856;
[[nodiscard]] std::array<std::uint8_t, LOADED_TEAM_SIZE> loaded_team(const Team& team);

// One read of the team file over a file's bytes.
[[nodiscard]] std::expected<TeamFileRead, TeamFileFailure> read_team_file(std::span<const std::uint8_t> file);

enum class TeamWriteError : std::uint8_t {
    TOO_MANY_TEAMS,  // over 32: the header's count byte and WA.exe's store hold no more
};

// The file: the header (version 4, the unlock bits WA.exe reads) and every
// team.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, TeamWriteError> write_team_file(const TeamFile& file);

// Undoes an older version's scrambling of a file that does not start with
// "WG", with the low byte of the profile value Data\SubLogicSeed (0 when
// absent). The result starts with "WG"; a file already starting with "WG",
// or under 2 bytes, comes back as it is.
[[nodiscard]] std::vector<std::uint8_t> descramble_team_file(std::span<const std::uint8_t> file, std::uint8_t seed);

// The values the editor can produce: CPU level 0-5, grave -1 or 0-5, team
// weapon 0-7, medals 0-3. Others load, and each misbehaves in a match.
enum class TeamIssue : std::uint8_t {
    CPU_LEVEL_OUT_OF_RANGE,     // 6 gives a player byte a replay rejects, 7+ wraps positive
    GRAVE_OUT_OF_RANGE,         // other negatives draw sprite 12 or below, 6+ draws unrelated sprites
    TEAM_WEAPON_OUT_OF_RANGE,   // no team weapon
    MISSION_MEDAL_OUT_OF_RANGE,
    TRAINING_MEDAL_OUT_OF_RANGE,
};

[[nodiscard]] std::vector<TeamIssue> check_team(const Team& team);

// Flag and grave pictures from BMP files, as the team editor reads them
// into a record. WA.exe checks almost nothing (it copies whatever rows the
// file has into the record and reads 256 colours from offset 54 whatever
// the header says); this accepts the files it reads correctly and names
// the rest.
enum class TeamPictureError : std::uint8_t {
    NOT_BMP,             // under 54 bytes or no "BM"
    UNSUPPORTED_HEADER,  // not a 40-byte BITMAPINFOHEADER with one plane, or the pixels not right
                         // after the colour table
    COMPRESSED,
    BIT_DEPTH,           // not 8 bits per pixel: WA.exe copies packed or wider rows into the record
    TOP_DOWN,            // a negative height: WA.exe's row order for it is not verified
    SIZE_MISMATCH,       // not exactly 20 x 17 (flag) or 24 x 32 (grave): the game may crash
    TRUNCATED_COLOUR_TABLE,  // under 1078 bytes: the game reads no palette and keeps unset bytes
    TRUNCATED_PIXELS,
    PIXEL_PAST_COLOUR_TABLE,  // a pixel past a short table: what LoadImageA maps it to is not settled
};

template <class Picture>
struct LoadedTeamPicture {
    Picture picture;
    // The file's colour table holds fewer than 256 entries; as in WA.exe the
    // rest of the 256 come from the bytes after it (the first pixels).
    bool short_colour_table = false;
};

[[nodiscard]] std::expected<LoadedTeamPicture<FlagPicture>, TeamPictureError> read_flag_picture(
    std::span<const std::uint8_t> bmp);
[[nodiscard]] std::expected<LoadedTeamPicture<GravePicture>, TeamPictureError> read_grave_picture(
    std::span<const std::uint8_t> bmp);

}  // namespace wh::assets
