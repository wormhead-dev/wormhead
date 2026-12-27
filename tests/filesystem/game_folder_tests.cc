// SPDX-License-Identifier: GPL-3.0-or-later
// wh::filesystem::GameFolder: the game's folder read, written and listed by
// WA.exe's relative paths, in any case, never outside itself.
#include <read_stream.hh>

#include <wh/filesystem/game_folder.hh>

#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <istream>
#include <streambuf>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/locking.h>
#include <sys/stat.h>
#endif

using wh::filesystem::EntryKind;
using wh::filesystem::GameFolder;
using wh::testing::TempFolder;

namespace {

const std::vector<std::uint8_t> BYTES = {1, 2, 3};
const std::vector<std::uint8_t> OTHER_BYTES = {9, 9, 9, 9};

// `bytes` written at `relative` in `temp`, which must take them.
void write(const TempFolder& temp, std::string_view relative, const std::vector<std::uint8_t>& bytes) {
    REQUIRE(GameFolder(temp.root()).write(relative, bytes));
}

}  // namespace

TEST_CASE("a file reads by its path in any case, split at either slash", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "DATA\\Gfx\\one.bin", BYTES);

    CHECK(folder.read("data\\GFX\\ONE.BIN") == BYTES);
    CHECK(folder.read("Data/Gfx//one.bin") == BYTES);
    CHECK_FALSE(folder.read("Data\\Gfx\\two.bin"));
    CHECK_FALSE(folder.read("Data\\Gfx"));
    CHECK(folder.has_folder("data\\gfx"));
    CHECK_FALSE(folder.has_folder("Data\\Gfx\\one.bin"));
    CHECK_FALSE(folder.has_folder("Data\\Sounds"));
}

TEST_CASE("the game folder finds files and folders in any case, by either separator", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "DATA\\Gfx\\Gfx.dir", {1, 2});

    CHECK(folder.read("data/gfx/GFX.DIR") == std::vector<std::uint8_t>{1, 2});
    CHECK(folder.read("\\DATA\\\\Gfx\\Gfx.dir") == std::vector<std::uint8_t>{1, 2});
    CHECK_FALSE(folder.read("DATA\\Gfx\\Gfx0.dir").has_value());
    CHECK_FALSE(folder.read("DATA\\Gfx\\Gfx.dir\\inside").has_value());
    // A folder is not a file.
    CHECK_FALSE(folder.read("DATA\\Gfx").has_value());
    CHECK(folder.has_folder("data\\GFX"));
    CHECK(folder.has_folder(""));
    CHECK_FALSE(folder.has_folder("DATA\\Gfx\\Gfx.dir"));
    CHECK_FALSE(folder.has_folder("DATA\\Water"));
}

TEST_CASE("a folder that is not there has nothing in it", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root() / "missing");

    CHECK_FALSE(folder.read("DATA\\Gfx\\Gfx.dir"));
    CHECK_FALSE(folder.has_folder("DATA"));
    CHECK_FALSE(folder.path_of("User\\Teams\\WG.WGT", false));
    CHECK(folder.entries("", EntryKind::FILES).empty());
}

TEST_CASE("a path takes the folders already there in their own case, and the rest as given, inside the folder",
          "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Teams\\WG.WGT", BYTES);
    // A name that is not ASCII is never a path's.
    std::filesystem::create_directory(folder.root() / "User" / "Teams" / std::filesystem::path(u8"N\u00e9e"));

    CHECK(folder.path_of("USER\\teams\\wg.wgt", false) == folder.root() / "User" / "Teams" / "WG.WGT");
    CHECK(folder.path_of("user\\teams\\new.wgt", false) == folder.root() / "User" / "Teams" / "new.wgt");
    CHECK_FALSE(folder.path_of("user\\Schemes\\new.wsc", false));
    CHECK_FALSE(std::filesystem::exists(folder.root() / "User" / "Schemes"));
    CHECK_FALSE(folder.path_of("User\\\\Teams", false));
    CHECK_FALSE(folder.path_of("User\\Teams\\WG.WGT\\inside", false));
    CHECK(folder.path_of("user/teams/wg.wgt", false) == folder.root() / "User" / "Teams" / "WG.WGT");
    // No component leaves the folder or names a drive.
    CHECK_FALSE(folder.path_of("..\\..\\x.bin", true));
    CHECK_FALSE(folder.path_of("User\\..\\x.bin", false));
    CHECK_FALSE(folder.path_of(".\\x.bin", false));
    CHECK_FALSE(folder.path_of("C:\\x.bin", true));
    CHECK_FALSE(folder.path_of("/etc/x.bin", true));
    CHECK_FALSE(folder.write("..\\x.bin", BYTES));
    CHECK_FALSE(std::filesystem::exists(folder.root().parent_path() / "x.bin"));

    CHECK(folder.path_of("user\\Schemes\\new.wsc", true) == folder.root() / "User" / "Schemes" / "new.wsc");
    CHECK(std::filesystem::is_directory(folder.root() / "User" / "Schemes"));
}

TEST_CASE("a write replaces the whole file and makes its folders", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());

    REQUIRE(folder.write("User\\Schemes\\Mine.wsc", OTHER_BYTES));
    REQUIRE(folder.write("user\\schemes\\MINE.WSC", BYTES));
    CHECK(folder.read("User\\Schemes\\Mine.wsc") == BYTES);
    CHECK(folder.entries("User\\Schemes", EntryKind::FILES) == std::vector<std::string>{"Mine.wsc"});

    CHECK_FALSE(folder.write("User\\\\Mine.wsc", BYTES));
    CHECK_FALSE(folder.write("User\\Schemes", BYTES));
}

TEST_CASE("a folder lists its files or its folders by name in the system's narrow encoding, in order ignoring case",
          "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Graves\\b.bmp", BYTES);
    write(temp, "User\\Graves\\A.bmp", BYTES);
    write(temp, "User\\Graves\\c.bmp", BYTES);
    write(temp, "User\\Graves\\Old\\d.bmp", BYTES);
    // Names that aren't ASCII, as WA.exe's narrow listing sees them.
    const std::filesystem::path graves = folder.root() / "User" / "Graves";
    const std::filesystem::path nee(u8"N\u00e9e");
    const std::filesystem::path nee_file(u8"N\u00e9e.bmp");
    std::filesystem::create_directory(graves / nee);
    std::ofstream(graves / nee_file) << "grave";

    CHECK(folder.entries("user\\graves", EntryKind::FILES) ==
          std::vector<std::string>{"A.bmp", "b.bmp", "c.bmp", nee_file.string()});
    CHECK(folder.entries("User\\Graves", EntryKind::FOLDERS) == std::vector<std::string>{nee.string(), "Old"});
    // What it lists, it reads.
    CHECK(folder.read(std::format("User\\Graves\\{}", nee_file.string())).has_value());
    CHECK(folder.entries("User\\Graves\\A.bmp", EntryKind::FILES).empty());
    CHECK(folder.entries("User\\Teams", EntryKind::FILES).empty());
    CHECK(folder.entries("User\\\\Graves", EntryKind::FILES).empty());
}

TEST_CASE("a name on disk keeps only to ASCII", "[game folder]") {
    CHECK(wh::filesystem::ascii_file_name("User/Teams/WG.WGT") == "WG.WGT");
    CHECK_FALSE(wh::filesystem::ascii_file_name(std::filesystem::path(u8"User/N\u00e9e.wgt")));
}

TEST_CASE("a name in the system's narrow encoding reads in UTF-8", "[game folder]") {
    CHECK(wh::filesystem::utf8_file_name("Skull") == "Skull");
    CHECK(wh::filesystem::utf8_file_name(std::filesystem::path(u8"Ren\u00e9").string()) == "Ren\xC3\xA9");
    CHECK(wh::filesystem::utf8_file_name("") == "");
}

#if !defined(_WIN32)
TEST_CASE("elsewhere than on Windows a narrow name is UTF-8, of up to four bytes a character", "[game folder]") {
    CHECK(wh::filesystem::utf8_file_name("\xE2\x9C\x9D") == "\xE2\x9C\x9D");
    CHECK(wh::filesystem::utf8_file_name("\xF0\x9F\x92\x80") == "\xF0\x9F\x92\x80");
    // The ends of the narrower ranges after E0, ED, F0 and F4.
    CHECK(wh::filesystem::utf8_file_name("\xE0\xA0\x80") == "\xE0\xA0\x80");
    CHECK(wh::filesystem::utf8_file_name("\xED\x9F\xBF") == "\xED\x9F\xBF");
    CHECK(wh::filesystem::utf8_file_name("\xF0\x90\x80\x80") == "\xF0\x90\x80\x80");
    CHECK(wh::filesystem::utf8_file_name("\xF4\x8F\xBF\xBF") == "\xF4\x8F\xBF\xBF");
}

TEST_CASE("elsewhere than on Windows bytes that aren't UTF-8 are no narrow name", "[game folder]") {
    const auto other = GENERATE(std::string_view("Sk\xFCll"), std::string_view("\x80"), std::string_view("\xC1\xBF"),
                                std::string_view("\xF5\x80\x80\x80"), std::string_view("N\xC3"),
                                std::string_view("N\xC3g"), std::string_view("\xF0\x9F\x92"),
                                // Longer than it needs, a UTF-16 surrogate, past U+10FFFF.
                                std::string_view("\xE0\x9F\xBF"), std::string_view("\xF0\x8F\xBF\xBF"),
                                std::string_view("\xED\xA0\x80"), std::string_view("\xF4\x90\x80\x80"));
    CAPTURE(other);
    CHECK_FALSE(wh::filesystem::utf8_file_name(other));
}

TEST_CASE("elsewhere than on Windows a listing leaves out a name that isn't UTF-8", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Graves\\A.bmp", BYTES);
    std::ofstream(folder.root() / "User" / "Graves" / "Sk\xFCll.bmp") << "grave";
    CHECK(folder.entries("User\\Graves", EntryKind::FILES) == std::vector<std::string>{"A.bmp"});
}
#endif

#if defined(_WIN32)
TEST_CASE("on Windows a listing leaves out a name no narrow encoding holds", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Graves\\A.bmp", BYTES);
    // Half of a UTF-16 pair, alone: a Windows name may hold one, and no code
    // page has a character for it.
    const std::wstring lone{L'S', L'k', wchar_t{0xD800}, L'l', L'l', L'.', L'b', L'm', L'p'};
    std::ofstream(folder.root() / "User" / "Graves" / std::filesystem::path(lone)) << "grave";
    CHECK(folder.entries("User\\Graves", EntryKind::FILES) == std::vector<std::string>{"A.bmp"});
}
#endif

TEST_CASE("a name in UTF-8 goes in the system's narrow encoding, and back", "[game folder]") {
    CHECK(wh::filesystem::narrow_file_name("Skull") == "Skull");
    CHECK(wh::filesystem::narrow_file_name("") == "");
    // Whether the code page holds them or not, a name never comes back as
    // another.
    for (const std::string_view name :
         {std::string_view("Ren\xC3\xA9"), std::string_view("Za\xC5\xBC\xC3\xB3\xC5\x82\xC4\x87"),
          std::string_view("\xE2\x9C\x9D"), std::string_view("\xE5\xAF\xBF")}) {
        CAPTURE(name);
        if (const auto narrow = wh::filesystem::narrow_file_name(name)) {
            CHECK(wh::filesystem::utf8_file_name(*narrow) == name);
        }
    }

    for (const std::string_view other : {std::string_view("Sk\xFCll"), std::string_view("N\xC3")}) {
        CAPTURE(other);
        CHECK_FALSE(wh::filesystem::narrow_file_name(other));
    }
}

#if !defined(_WIN32)
TEST_CASE("elsewhere than on Windows a name in UTF-8 is its own narrow name", "[game folder]") {
    CHECK(wh::filesystem::narrow_file_name("Ren\xC3\xA9") == "Ren\xC3\xA9");
    CHECK(wh::filesystem::narrow_file_name("\xF0\x9F\x92\x80") == "\xF0\x9F\x92\x80");
}
#endif

TEST_CASE("a save writes a new file whole, its folders made, or replaces the one there in any case", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    REQUIRE(folder.save("User\\Schemes\\Mine.wsc", BYTES).has_value());
    CHECK(folder.read("User\\Schemes\\Mine.wsc") == BYTES);
    CHECK(folder.entries("User\\Schemes", EntryKind::FILES) == std::vector<std::string>{"Mine.wsc"});

    REQUIRE(folder.save("user\\schemes\\MINE.WSC", OTHER_BYTES).has_value());
    CHECK(folder.read("User\\Schemes\\Mine.wsc") == OTHER_BYTES);
    CHECK(folder.entries("User\\Schemes", EntryKind::FILES) == std::vector<std::string>{"Mine.wsc"});

    // A file at the folder's top, and one named in the narrow encoding,
    // listed by that name.
    REQUIRE(folder.save("Top.bin", BYTES).has_value());
    CHECK(folder.read("top.bin") == BYTES);
    if (const auto narrow = wh::filesystem::narrow_file_name("Ren\xC3\xA9.wsc")) {
        REQUIRE(folder.save(std::format("User\\Schemes\\{}", *narrow), BYTES).has_value());
        CHECK(folder.entries("User\\Schemes", EntryKind::FILES) == std::vector<std::string>{"Mine.wsc", *narrow});
    }
}

TEST_CASE("a save that can't finish leaves no file of its own, and says why", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    for (const std::string_view relative : {"User\\..", "User\\.", "User\\", "C:x"}) {
        CAPTURE(relative);
        const auto saved = folder.save(relative, BYTES);
        REQUIRE_FALSE(saved.has_value());
        CHECK(saved.error() == std::errc::invalid_argument);
    }

    // No folder can be made where a file is.
    write(temp, "User\\Teams", BYTES);
    const auto blocked = folder.save("User\\Teams\\WG.WGT", BYTES);
    REQUIRE_FALSE(blocked.has_value());
    CHECK(blocked.error() == std::errc::not_a_directory);
    CHECK(folder.read("User\\Teams") == BYTES);
    // Nor past it.
    const auto beyond = folder.save("User\\Teams\\Old\\WG.WGT", BYTES);
    REQUIRE_FALSE(beyond.has_value());
    CHECK(beyond.error() == std::errc::not_a_directory);
    CHECK(folder.read("User\\Teams") == BYTES);

    // The new file can't be made where a folder is, which stays.
    std::filesystem::create_directories(temp.root() / "User" / "Schemes" / "Mine.wsc.new");
    CHECK_FALSE(folder.save("User\\Schemes\\Mine.wsc", BYTES).has_value());
    CHECK(folder.entries("User\\Schemes", EntryKind::FILES).empty());
    CHECK(folder.has_folder("User\\Schemes\\Mine.wsc.new"));

#if !defined(_WIN32)
    // A folder that is a link to itself never opens.
    std::filesystem::create_symlink("Loop", temp.root() / "User" / "Loop");
    const auto looped = folder.save("User\\Loop\\Mine.wsc", BYTES);
    REQUIRE_FALSE(looped.has_value());
    CHECK(looped.error() == std::errc::too_many_symbolic_link_levels);

    // A disk that fills up: the bytes never all land, and nothing is left.
    std::filesystem::remove(temp.root() / "User" / "Schemes" / "Mine.wsc.new");
    std::filesystem::create_symlink("/dev/full", temp.root() / "User" / "Schemes" / "Mine.wsc.new");
    const auto full = folder.save("User\\Schemes\\Mine.wsc", BYTES);
    REQUIRE_FALSE(full.has_value());
    CHECK(full.error() == std::errc::no_space_on_device);
    CHECK(std::filesystem::is_empty(temp.root() / "User" / "Schemes"));
#endif
}

#if defined(_WIN32)
TEST_CASE("on Windows a save into a folder no name can hold, or past bytes another program locked, says why",
          "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    // No Windows name holds '|': the folder is never made.
    const auto unnamed = folder.save("User\\Bad|Name\\Mine.wsc", BYTES);
    REQUIRE_FALSE(unnamed.has_value());
    CHECK(unnamed.error() != std::errc::not_a_directory);
    CHECK_FALSE(folder.has_folder("User\\Bad|Name"));

    // Another program holds the new file's first bytes locked: the bytes
    // can't land, and the file to save is not made.
    const std::filesystem::path saving = temp.root() / "User" / "Schemes" / "Mine.wsc.new";
    write(temp, "User\\Schemes\\Mine.wsc.new", OTHER_BYTES);
    int held = -1;
    REQUIRE(_wsopen_s(&held, saving.c_str(), _O_RDWR | _O_BINARY, _SH_DENYNO, _S_IREAD | _S_IWRITE) == 0);
    REQUIRE(_locking(held, _LK_NBLCK, static_cast<long>(OTHER_BYTES.size())) == 0);
    const auto locked = folder.save("User\\Schemes\\Mine.wsc", BYTES);
    CHECK_FALSE(locked.has_value());
    CHECK_FALSE(folder.read("User\\Schemes\\Mine.wsc"));
    CHECK(_locking(held, _LK_UNLCK, static_cast<long>(OTHER_BYTES.size())) == 0);
    CHECK(_close(held) == 0);
}
#endif

TEST_CASE("a replace swaps the whole file in, by its path in any case, and leaves nothing beside it", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Teams\\WG.WGT", BYTES);
    REQUIRE(folder.replace("user\\teams\\wg.wgt", OTHER_BYTES).has_value());
    CHECK(folder.read("User\\Teams\\WG.WGT") == OTHER_BYTES);
    CHECK(folder.entries("User\\Teams", EntryKind::FILES) == std::vector<std::string>{"WG.WGT"});

    // There must be a file to replace.
    const auto missing = folder.replace("User\\Teams\\Other.wgt", BYTES);
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error() == std::errc::no_such_file_or_directory);
    CHECK_FALSE(folder.read("User\\Teams\\Other.wgt"));
}

TEST_CASE("a replace through a link replaces the file it links to, and keeps the link", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "Shared\\WG.WGT", BYTES);
    std::filesystem::create_directories(temp.root() / "User" / "Teams");
    const std::filesystem::path link = temp.root() / "User" / "Teams" / "WG.WGT";
    // Windows makes links only for an administrator, or in Developer Mode.
    std::error_code linked;
    std::filesystem::create_symlink(temp.root() / "Shared" / "WG.WGT", link, linked);
    if (linked) {
        SKIP("no links can be made here: " << linked.message());
    }

    REQUIRE(folder.replace("User\\Teams\\WG.WGT", OTHER_BYTES).has_value());
    CHECK(std::filesystem::is_symlink(link));
    CHECK(folder.read("Shared\\WG.WGT") == OTHER_BYTES);
    CHECK(folder.entries("Shared", EntryKind::FILES) == std::vector<std::string>{"WG.WGT"});

    // A link to nothing is no file to replace.
    std::filesystem::create_symlink(temp.root() / "Shared" / "Gone.wgt", temp.root() / "User" / "Teams" / "Gone.wgt");
    CHECK_FALSE(folder.replace("User\\Teams\\Gone.wgt", BYTES).has_value());
}

TEST_CASE("a replace that can't finish leaves the file as it was, and nothing of its own beside it", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Teams\\WG.WGT", BYTES);

    // The new file can't be made where a folder is, which stays.
    std::filesystem::create_directories(temp.root() / "User" / "Teams" / "WG.WGT.new");
    CHECK_FALSE(folder.replace("User\\Teams\\WG.WGT", OTHER_BYTES).has_value());
    CHECK(folder.read("User\\Teams\\WG.WGT") == BYTES);
    CHECK(folder.has_folder("User\\Teams\\WG.WGT.new"));
    std::filesystem::remove(temp.root() / "User" / "Teams" / "WG.WGT.new");

    // A folder can't be replaced by a file.
    write(temp, "User\\Teams\\Old\\a.bin", BYTES);
    CHECK_FALSE(folder.replace("User\\Teams\\Old", OTHER_BYTES).has_value());
    CHECK(folder.read("User\\Teams\\Old\\a.bin") == BYTES);
    CHECK(folder.entries("User\\Teams", EntryKind::FILES) == std::vector<std::string>{"WG.WGT"});

#if !defined(_WIN32)
    // A disk that fills up: the bytes never all land.
    std::filesystem::create_symlink("/dev/full", temp.root() / "User" / "Teams" / "WG.WGT.new");
    const auto full = folder.replace("User\\Teams\\WG.WGT", OTHER_BYTES);
    REQUIRE_FALSE(full.has_value());
    CHECK(full.error() == std::errc::no_space_on_device);
    CHECK(folder.read("User\\Teams\\WG.WGT") == BYTES);
    CHECK(folder.entries("User\\Teams", EntryKind::FILES) == std::vector<std::string>{"WG.WGT"});
#endif
}

TEST_CASE("a remove takes the file away by its path in any case, and never a folder", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Schemes\\Mine.wsc", BYTES);
    write(temp, "User\\Schemes\\Other.wsc", OTHER_BYTES);
    REQUIRE(folder.remove("user\\schemes\\MINE.WSC").has_value());
    CHECK_FALSE(folder.read("User\\Schemes\\Mine.wsc"));
    CHECK(folder.entries("User\\Schemes", EntryKind::FILES) == std::vector<std::string>{"Other.wsc"});

    const auto missing = folder.remove("User\\Schemes\\Mine.wsc");
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error() == std::errc::no_such_file_or_directory);

    write(temp, "User\\Schemes\\Old\\a.wsc", BYTES);
    const auto held = folder.remove("User\\Schemes\\Old");
    REQUIRE_FALSE(held.has_value());
    CHECK(held.error() == std::errc::is_a_directory);
    CHECK(folder.read("User\\Schemes\\Old\\a.wsc") == BYTES);
}

#if defined(__linux__)
TEST_CASE("on Linux a file the system won't let go of stays, and the remove says why", "[game folder]") {
    // No one removes a process's own files, not even root.
    const GameFolder folder("/proc/self");
    const auto held = folder.remove("comm");
    REQUIRE_FALSE(held.has_value());
    CHECK(held.error() == std::errc::operation_not_permitted);
    CHECK(folder.read("comm").has_value());
}
#endif

#if defined(_WIN32)
TEST_CASE("on Windows a file another program holds open stays, and the remove says why", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Schemes\\Mine.wsc", BYTES);
    // A stream opens its file shared for reading and writing, not for
    // removing.
    std::ifstream held(temp.root() / "User" / "Schemes" / "Mine.wsc", std::ios::binary);
    REQUIRE(held.is_open());
    const auto removed = folder.remove("User\\Schemes\\Mine.wsc");
    REQUIRE_FALSE(removed.has_value());
    CHECK(removed.error());
    CHECK(folder.read("User\\Schemes\\Mine.wsc") == BYTES);
}
#endif

TEST_CASE("a remove of a link takes the link away and leaves the file it links to", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "Shared\\Mine.wsc", BYTES);
    std::filesystem::create_directories(temp.root() / "User" / "Schemes");
    const std::filesystem::path link = temp.root() / "User" / "Schemes" / "Mine.wsc";
    // Windows makes links only for an administrator, or in Developer Mode.
    std::error_code linked;
    std::filesystem::create_symlink(temp.root() / "Shared" / "Mine.wsc", link, linked);
    if (linked) {
        SKIP("no links can be made here: " << linked.message());
    }

    REQUIRE(folder.remove("User\\Schemes\\Mine.wsc").has_value());
    CHECK_FALSE(std::filesystem::is_symlink(link));
    CHECK(folder.read("Shared\\Mine.wsc") == BYTES);
}

TEST_CASE("a bounded read returns files up to its limit and refuses longer or missing ones", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Schemes\\Empty.wscx", {});
    write(temp, "User\\Schemes\\Small.wscx", BYTES);
    const std::vector<std::uint8_t> exact_chunk(4096, 7);
    std::vector<std::uint8_t> over_chunk = exact_chunk;
    over_chunk.push_back(8);
    write(temp, "User\\Schemes\\Exact.wscx", exact_chunk);
    write(temp, "User\\Schemes\\Over.wscx", over_chunk);

    CHECK(folder.read_bounded("User\\Schemes\\Missing.wscx", 10) ==
          std::unexpected(wh::filesystem::ReadError::MISSING));
    CHECK(folder.read_bounded("User\\Schemes", 10) == std::unexpected(wh::filesystem::ReadError::MISSING));
    CHECK(folder.read_bounded("User\\Schemes\\Empty.wscx", 0) == std::vector<std::uint8_t>{});
    CHECK(folder.read_bounded("User\\Schemes\\Small.wscx", 0) == std::unexpected(wh::filesystem::ReadError::TOO_LARGE));
    CHECK(folder.read_bounded("User\\Schemes\\Small.wscx", 3) == BYTES);
    CHECK(folder.read_bounded("User\\Schemes\\Small.wscx", 10) == BYTES);
    CHECK(folder.read_bounded("User\\Schemes\\Exact.wscx", 4096) == exact_chunk);
    CHECK(folder.read_bounded("User\\Schemes\\Over.wscx", 4096) ==
          std::unexpected(wh::filesystem::ReadError::TOO_LARGE));
    CHECK(folder.read_bounded("User\\Schemes\\Over.wscx", 5) == std::unexpected(wh::filesystem::ReadError::TOO_LARGE));
}

TEST_CASE("same_file identifies identical paths, case aliases and links to the same file", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Schemes\\Mine.wsc", BYTES);
    write(temp, "User\\Schemes\\Other.wsc", OTHER_BYTES);

    CHECK_FALSE(folder.same_file("User\\Schemes\\Missing.wsc", "User\\Schemes\\Mine.wsc"));
    CHECK_FALSE(folder.same_file("User\\Schemes\\Mine.wsc", "User\\Schemes\\Missing.wscx"));
    CHECK(folder.same_file("User\\Schemes\\Mine.wsc", "user\\schemes\\MINE.WSC"));
    CHECK_FALSE(folder.same_file("User\\Schemes\\Mine.wsc", "User\\Schemes\\Other.wsc"));

    std::error_code linked;
    std::filesystem::create_hard_link(temp.root() / "User" / "Schemes" / "Mine.wsc",
                                      temp.root() / "User" / "Schemes" / "Mine.wscx", linked);
    REQUIRE_FALSE(linked);
    CHECK(folder.same_file("User\\Schemes\\Mine.wsc", "User\\Schemes\\Mine.wscx"));
}

namespace {

// A buffer that emits one byte before either raising a read failure or
// clearing eof without delivering more bytes.
struct FailingBuffer final : std::streambuf {
    bool delivered = false;
    bool throw_on_second = false;
    char current = 0;

protected:
    int_type underflow() override {
        if (!delivered) {
            delivered = true;
            current = 'x';
            setg(&current, &current, &current + 1);
            return traits_type::to_int_type(current);
        }

        if (throw_on_second) {
            throw std::ios_base::failure("read error");
        }

        return traits_type::eof();
    }
};

}  // namespace

TEST_CASE("a bounded stream read reports open and I/O failures instead of partial bytes", "[game folder]") {
    FailingBuffer bad_buffer;
    bad_buffer.throw_on_second = true;
    std::istream bad_stream(&bad_buffer);
    CHECK(wh::filesystem::read_bounded_stream(bad_stream, 10) ==
          std::unexpected(wh::filesystem::ReadError::UNREADABLE));

    FailingBuffer unopened_buffer;
    std::istream unopened(&unopened_buffer);
    unopened.setstate(std::ios::failbit);
    CHECK(wh::filesystem::read_bounded_stream(unopened, 10) == std::unexpected(wh::filesystem::ReadError::UNREADABLE));
}

TEST_CASE("matching_entries returns files and folders matching a name ignoring case", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    CHECK(folder.matching_entries("User\\Missing", "Mine.wscx").empty());
    write(temp, "User\\Schemes\\Mine.wsc", BYTES);
    CHECK(folder.matching_entries("User\\Schemes\\Mine.wsc", "Mine.wscx").empty());
    std::filesystem::create_directories(temp.root() / "User" / "Schemes" / "Mine.wscx");
#if defined(_WIN32)
    const std::wstring lone{L'S', L'k', wchar_t{0xD800}, L'.', L'w', L's', L'c', L'x'};
    std::ofstream(temp.root() / "User" / "Schemes" / std::filesystem::path(lone)) << "skip";
#else
    std::ofstream(temp.root() / "User" / "Schemes" / "Sk\xFCll.wscx") << "skip";
#endif
    CHECK(folder.matching_entries("user\\schemes", "MINE.WSCX") == std::vector<std::string>{"Mine.wscx"});
    CHECK(folder.matching_entries("user\\schemes", "Other.wscx").empty());
}

TEST_CASE("staging_aliases detects hard links to a target's staging path and ignores distinct paths", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Schemes\\Mine.wsc", BYTES);
    write(temp, "User\\Schemes\\Other.wsc", OTHER_BYTES);

    CHECK_FALSE(folder.staging_aliases("User\\..", "User\\Schemes\\Mine.wsc"));
    CHECK_FALSE(folder.staging_aliases("User\\Schemes\\Mine.wsc", "NoFolder\\Mine.wsc"));
    CHECK_FALSE(folder.staging_aliases("User\\Schemes\\Mine.wsc\\Inside.wsc", "User\\Schemes\\Mine.wsc"));
    CHECK_FALSE(folder.staging_aliases("Top.bin", "User\\Schemes\\Mine.wsc"));
    CHECK_FALSE(folder.staging_aliases("User\\Schemes\\Mine.wsc", "User\\Schemes\\Other.wsc"));

    std::error_code linked;
    std::filesystem::create_hard_link(temp.root() / "User" / "Schemes" / "Mine.wsc",
                                      temp.root() / "User" / "Schemes" / "Mine.wscx.new", linked);
    REQUIRE_FALSE(linked);
    CHECK(folder.staging_aliases("User\\Schemes\\Mine.wscx", "User\\Schemes\\Mine.wsc"));
}

TEST_CASE("staging_aliases follows symlinked targets and detects dangling staging links", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Schemes\\Mine.wsc", BYTES);
    write(temp, "Shared\\Rules.wscx", OTHER_BYTES);
    const std::filesystem::path schemes = temp.root() / "User" / "Schemes";
    const std::filesystem::path link = schemes / "Mine.wscx";
    std::error_code linked;
    std::filesystem::create_symlink(temp.root() / "Shared" / "Rules.wscx", link, linked);
    if (linked) {
        SKIP("no links can be made here: " << linked.message());
    }

    // Target symlink resolves to Shared/Rules.wscx, so its staging path is Shared/Rules.wscx.new.
    std::filesystem::create_symlink(schemes / "Mine.wsc", temp.root() / "Shared" / "Rules.wscx.new");
    CHECK(folder.staging_aliases("User\\Schemes\\Mine.wscx", "User\\Schemes\\Mine.wsc"));

    // A dangling staging link aimed at a not-yet-existing sibling is detected.
    std::filesystem::create_symlink(schemes / "Future.wsc", schemes / "Future.wscx.new");
    CHECK(folder.staging_aliases("User\\Schemes\\Future.wscx", "User\\Schemes\\Future.wsc"));

    std::filesystem::create_symlink("RelFuture.wsc", schemes / "RelFuture.wscx.new");
    CHECK(folder.staging_aliases("User\\Schemes\\RelFuture.wscx", "User\\Schemes\\RelFuture.wsc"));

    // A dangling target symlink cannot resolve its staging path.
    std::filesystem::create_symlink(temp.root() / "Shared" / "Gone.wscx", schemes / "Dangling.wscx");
    CHECK_FALSE(folder.staging_aliases("User\\Schemes\\Dangling.wscx", "User\\Schemes\\Mine.wsc"));

    // A symlink loop in the staging path cannot resolve, so fail closed.
    std::filesystem::create_symlink(schemes / "Loop.wscx.new", schemes / "Loop.wscx.new");
    CHECK(folder.staging_aliases("User\\Schemes\\Loop.wscx", "User\\Schemes\\Mine.wsc"));

    // A symlink destination refuses move_entry atomically with file_exists.
    std::filesystem::create_symlink(schemes / "Mine.wsc", schemes / "SymDest.wscx");
    const auto onto_link = folder.move_entry("User\\Schemes\\Mine.wsc", "User\\Schemes\\SymDest.wscx");
    REQUIRE_FALSE(onto_link.has_value());
    CHECK(onto_link.error() == std::errc::file_exists);
    CHECK(std::filesystem::is_symlink(schemes / "SymDest.wscx"));

    // A symlink to a directory is not an actual directory entry.
    std::filesystem::create_directories(temp.root() / "Shared" / "TargetDir");
    std::filesystem::create_directory_symlink(temp.root() / "Shared" / "TargetDir", schemes / "DirLink.wscx");
    CHECK(folder.has_folder("User\\Schemes\\DirLink.wscx"));
    CHECK_FALSE(folder.is_directory_entry("User\\Schemes\\DirLink.wscx"));
}

TEST_CASE("move_entry renames an entry without overwriting an existing destination", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Schemes\\Mine.wscx", BYTES);
    write(temp, "User\\Schemes\\Taken.wscx", OTHER_BYTES);

    const auto missing = folder.move_entry("User\\Schemes\\Missing.wscx", "User\\Schemes\\Backup.wscx");
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error() == std::errc::no_such_file_or_directory);

    const auto invalid = folder.move_entry("User\\Schemes\\Mine.wscx", "User\\..");
    REQUIRE_FALSE(invalid.has_value());
    CHECK(invalid.error() == std::errc::invalid_argument);

    const auto exists = folder.move_entry("User\\Schemes\\Mine.wscx", "User\\Schemes\\Taken.wscx");
    REQUIRE_FALSE(exists.has_value());
    CHECK(exists.error() == std::errc::file_exists);
    CHECK(folder.read("User\\Schemes\\Mine.wscx") == BYTES);
    CHECK(folder.read("User\\Schemes\\Taken.wscx") == OTHER_BYTES);

    std::filesystem::create_directories(temp.root() / "User" / "Schemes" / "TakenDir");
    const auto onto_dir = folder.move_entry("User\\Schemes\\Mine.wscx", "User\\Schemes\\TakenDir");
    REQUIRE_FALSE(onto_dir.has_value());
    CHECK(onto_dir.error() == std::errc::file_exists);
    CHECK(folder.read("User\\Schemes\\Mine.wscx") == BYTES);
    CHECK(folder.is_directory_entry("User\\Schemes\\TakenDir"));
    CHECK_FALSE(folder.is_directory_entry("User\\Schemes\\Mine.wscx"));
    CHECK_FALSE(folder.is_directory_entry("User\\Schemes\\Missing.wscx"));

    REQUIRE(folder.move_entry("user\\schemes\\MINE.WSCX", "User\\Schemes\\Mine.wscx.del").has_value());
    CHECK_FALSE(folder.read("User\\Schemes\\Mine.wscx"));
    CHECK(folder.read("User\\Schemes\\Mine.wscx.del") == BYTES);

#if defined(__linux__)
    const GameFolder proc("/proc/self");
    const auto held = proc.move_entry("comm", "comm.del");
    REQUIRE_FALSE(held.has_value());
    CHECK(held.error());
#elif defined(_WIN32)
    std::ifstream held(temp.root() / "User" / "Schemes" / "Mine.wscx.del", std::ios::binary);
    REQUIRE(held.is_open());
    const auto blocked = folder.move_entry("User\\Schemes\\Mine.wscx.del", "User\\Schemes\\Mine.wscx");
    REQUIRE_FALSE(blocked.has_value());
    CHECK(blocked.error());
    CHECK(folder.read("User\\Schemes\\Mine.wscx.del") == BYTES);
#endif
}

TEST_CASE("exact entry move and remove never fold the final entry name's case", "[game folder]") {
    const TempFolder temp("wh-filesystem-tests");
    const GameFolder folder(temp.root());
    write(temp, "User\\Schemes\\.wh-del-0.tmp", BYTES);

    CHECK(folder.remove_exact_entry("User\\..").error() == std::errc::invalid_argument);
    CHECK(folder.remove_exact_entry("User\\Schemes\\Missing.tmp").error() == std::errc::no_such_file_or_directory);
    CHECK(folder.move_exact_entry("User\\..", "User\\Schemes\\Out.wscx").error() == std::errc::invalid_argument);
    CHECK(folder.move_exact_entry("User\\Schemes\\.wh-del-0.tmp", "User\\..").error() == std::errc::invalid_argument);
    CHECK(folder.move_exact_entry("User\\Schemes\\Missing.tmp", "User\\Schemes\\Out.wscx").error() ==
          std::errc::no_such_file_or_directory);

    REQUIRE(folder.move_exact_entry("user\\schemes\\.wh-del-0.tmp", "User\\Schemes\\Restored.wscx").has_value());
    CHECK(folder.read("User\\Schemes\\Restored.wscx") == BYTES);
    REQUIRE(folder.remove_exact_entry("user\\schemes\\Restored.wscx").has_value());
    CHECK_FALSE(folder.read("User\\Schemes\\Restored.wscx"));

    const std::filesystem::path schemes = temp.root() / "User" / "Schemes";
    write(temp, "User\\Schemes\\.WH-DEL-0.TMP", OTHER_BYTES);
    std::error_code error;
    if (std::filesystem::exists(schemes / ".wh-del-0.tmp", error)) {
        SKIP("filesystem is case-insensitive");
    }

    CHECK(folder.remove_exact_entry("User\\Schemes\\.wh-del-0.tmp").error() == std::errc::no_such_file_or_directory);
    CHECK(folder.move_exact_entry("User\\Schemes\\.wh-del-0.tmp", "User\\Schemes\\Other.wscx").error() ==
          std::errc::no_such_file_or_directory);
    CHECK(std::filesystem::exists(schemes / ".WH-DEL-0.TMP"));
    CHECK_FALSE(std::filesystem::exists(schemes / "Other.wscx"));

    {
        std::ofstream exact(schemes / ".wh-del-0.tmp", std::ios::binary);
        for (const std::uint8_t byte : BYTES) {
            exact.put(static_cast<char>(byte));
        }
        REQUIRE(exact.good());
    }
    REQUIRE(folder.move_exact_entry("User\\Schemes\\.wh-del-0.tmp", "User\\Schemes\\Exact.wscx").has_value());
    CHECK(folder.read("User\\Schemes\\Exact.wscx") == BYTES);
    CHECK(folder.read("User\\Schemes\\.WH-DEL-0.TMP") == OTHER_BYTES);
    REQUIRE(folder.move_exact_entry("User\\Schemes\\Exact.wscx", "User\\Schemes\\.wh-del-0.tmp").has_value());
    REQUIRE(folder.remove_exact_entry("User\\Schemes\\.wh-del-0.tmp").has_value());
    CHECK_FALSE(std::filesystem::exists(schemes / ".wh-del-0.tmp"));
    CHECK(folder.read("User\\Schemes\\.WH-DEL-0.TMP") == OTHER_BYTES);
}
