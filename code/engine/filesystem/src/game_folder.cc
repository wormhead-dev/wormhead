// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/filesystem/game_folder.hh>

#include <read_stream.hh>

#include <wh/ids/ascii.hh>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#if defined(__linux__)
#include <linux/fs.h>
#include <sys/syscall.h>
#endif
#endif

#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace wh::filesystem {

namespace {

constexpr char8_t LAST_ASCII = 0x7F;
constexpr std::size_t READ_CHUNK_SIZE = 4096;

using NameOf = std::optional<std::string> (*)(const std::filesystem::path&);

// Every entry of `directory`, through `visit` until it returns true. A
// folder that does not list, or stops listing, ends the walk.
void walk(const std::filesystem::path& directory,
          const std::function<bool(const std::filesystem::directory_entry&)>& visit) {
    std::error_code error;
    for (std::filesystem::directory_iterator entry(directory, error), end; !error && entry != end;
         entry.increment(error)) {
        if (visit(*entry)) {
            return;
        }
    }
}

// The entry of `directory` whose name, as `name_of` reads it, is `name` in
// any case.
std::optional<std::filesystem::path> entry_named(const std::filesystem::path& directory, std::string_view name,
                                                 NameOf name_of) {
    std::optional<std::filesystem::path> found;
    walk(directory, [&](const std::filesystem::directory_entry& entry) {
        const std::optional<std::string> entry_name = name_of(entry.path());
        if (entry_name && ids::equal_ignoring_case(*entry_name, name)) {
            found = entry.path();
        }

        return found.has_value();
    });
    return found;
}

#if !defined(_WIN32)
// UTF-8's lead bytes, by how many bytes their character takes, and the bytes
// that carry on a character.
constexpr std::uint8_t ONE_BYTE_END = 0x80;
constexpr std::uint8_t TWO_BYTES_FIRST = 0xC2;
constexpr std::uint8_t TWO_BYTES_LAST = 0xDF;
constexpr std::uint8_t THREE_BYTES_LAST = 0xEF;
constexpr std::uint8_t FOUR_BYTES_LAST = 0xF4;
constexpr std::uint8_t CARRY_MASK = 0xC0;
constexpr std::uint8_t CARRY = 0x80;

// A lead byte whose next byte has a narrower range than any carry byte, so
// that no character is written longer than it needs, none is a UTF-16
// surrogate and none is past U+10FFFF.
struct NarrowNext {
    std::uint8_t lead;
    std::uint8_t first;
    std::uint8_t last;
};

constexpr std::array<NarrowNext, 4> NARROW_NEXTS = {{
    {.lead = 0xE0, .first = 0xA0, .last = 0xBF},
    {.lead = 0xED, .first = 0x80, .last = 0x9F},
    {.lead = 0xF0, .first = 0x90, .last = 0xBF},
    {.lead = 0xF4, .first = 0x80, .last = 0x8F},
}};

// How many bytes the character `lead` starts takes, or none for a byte
// that starts none.
std::optional<std::size_t> utf8_length(std::uint8_t lead) {
    if (lead < ONE_BYTE_END) {
        return 1;
    }

    if (lead < TWO_BYTES_FIRST) {
        return std::nullopt;
    }

    if (lead <= TWO_BYTES_LAST) {
        return 2;
    }

    if (lead <= THREE_BYTES_LAST) {
        return 3;
    }

    return lead <= FOUR_BYTES_LAST ? std::optional<std::size_t>(4) : std::nullopt;
}

// Whether `text` is UTF-8: each lead byte with as many bytes carrying its
// character on as it says, the first of them in its lead's range.
bool is_utf8(std::string_view text) {
    for (std::size_t at = 0; at < text.size();) {
        const auto lead = static_cast<std::uint8_t>(text[at]);
        const auto length = utf8_length(lead);
        if (!length || text.size() - at < *length) {
            return false;
        }

        const std::string_view rest = text.substr(at + 1, *length - 1);
        if (!std::ranges::all_of(rest,
                                 [](char unit) { return (static_cast<std::uint8_t>(unit) & CARRY_MASK) == CARRY; })) {
            return false;
        }

        const auto narrow = std::ranges::find(NARROW_NEXTS, lead, &NarrowNext::lead);
        if (narrow != NARROW_NEXTS.end()) {
            const auto next = static_cast<std::uint8_t>(rest.front());
            if (next < narrow->first || next > narrow->last) {
                return false;
            }
        }

        at += *length;
    }

    return true;
}
#endif

// Reading and listing match names in the system's narrow encoding, as
// WA.exe's narrow paths do; write() keeps to ASCII names, save() takes
// narrow ones. A name the narrow
// encoding cannot hold is none: WA.exe's narrow listing sees '?' in it, so
// it never matches a path.
std::optional<std::string> narrow_entry_name(const std::filesystem::path& path) {
#if defined(_WIN32)
    try {
        return path.filename().string();
    } catch (const std::system_error&) {
        return std::nullopt;
    }
#else
    std::string name = path.filename().string();
    return is_utf8(name) ? std::optional<std::string>(std::move(name)) : std::nullopt;
#endif
}

// The error the system left in errno, as an error code.
std::error_code last_error() { return {errno, std::generic_category()}; }

// A file opened by its descriptor, as the system's own calls take it: the
// C++ streams can't send a file's bytes on to the disk.
#if defined(_WIN32)
int open_new(const std::filesystem::path& path) {
    int file = -1;
    return _wsopen_s(&file, path.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _SH_DENYNO,
                     _S_IREAD | _S_IWRITE) == 0
               ? file
               : -1;
}

std::int64_t write_some(int file, std::span<const std::uint8_t> bytes) {
    const auto count = static_cast<unsigned>(std::min<std::size_t>(bytes.size(), INT_MAX));
    return _write(file, bytes.data(), count);
}

int flush_to_disk(int file) { return _commit(file); }

int close_file(int file) { return _close(file); }

bool rename_no_replace(const std::filesystem::path& source, const std::filesystem::path& target, MoveTarget mode) {
    (void)mode;
    // _wrename (from <io.h>) refuses to replace an existing destination and
    // sets errno to EEXIST for both files and directories.
    return ::_wrename(source.c_str(), target.c_str()) == 0;
}
#else
// Read and write for everyone, less the user's umask, as a new file takes.
constexpr mode_t NEW_FILE_MODE = 0666;

// Made, or emptied, to write.
int open_new(const std::filesystem::path& path) { return ::creat(path.c_str(), NEW_FILE_MODE); }

// A signal doesn't cut a write to a file on the disk short, so none is
// tried again.
std::int64_t write_some(int file, std::span<const std::uint8_t> bytes) {
    return ::write(file, bytes.data(), bytes.size());
}

int flush_to_disk(int file) { return ::fsync(file); }

int close_file(int file) { return ::close(file); }

bool link_and_unlink_no_replace(const std::filesystem::path& source, const std::filesystem::path& target) {
    // linkat with flags 0 never follows a symlink at source, matching renameat2.
    if (::linkat(AT_FDCWD, source.c_str(), AT_FDCWD, target.c_str(), 0) != 0) {
        return false;
    }

    if (::unlink(source.c_str()) != 0) {
        const int failed = errno;
        ::unlink(target.c_str());
        errno = failed;
        return false;
    }

    return true;
}

bool reserve_and_rename(const std::filesystem::path& source, const std::filesystem::path& target) {
    constexpr mode_t BACKUP_MODE = 0600;
    const int reserved = ::open(target.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, BACKUP_MODE);
    if (reserved < 0) {
        return false;
    }

    struct stat placeholder{};
    const bool has_placeholder = ::fstat(reserved, &placeholder) == 0;
    if (::close(reserved) != 0) {
        const int failed = errno;
        ::unlink(target.c_str());
        errno = failed;
        return false;
    }

    struct stat original{};
    const bool has_original = ::lstat(source.c_str(), &original) == 0;
    std::error_code error;
    std::filesystem::rename(source, target, error);
    if (error) {
        // Distinguish a rename that completed before reporting an error from
        // one that left our placeholder behind, without touching unrelated files.
        struct stat current{};
        const bool has_current = ::lstat(target.c_str(), &current) == 0;
        const auto matches = [&current](const struct stat& entry) {
            return current.st_dev == entry.st_dev && current.st_ino == entry.st_ino;
        };
        if (has_current && has_original && matches(original)) {
            return true;
        }

        if (has_current && has_placeholder && matches(placeholder)) {
            ::unlink(target.c_str());
        }

        errno = error.value();
        return false;
    }

    return true;
}

bool rename_no_replace(const std::filesystem::path& source, const std::filesystem::path& target, MoveTarget mode) {
#if defined(__linux__)
    if (::syscall(SYS_renameat2, AT_FDCWD, source.c_str(), AT_FDCWD, target.c_str(), RENAME_NOREPLACE) == 0) {
        return true;
    }

    if (errno == EINVAL || errno == ENOSYS) {
        return mode == MoveTarget::PRIVATE ? reserve_and_rename(source, target)
                                           : link_and_unlink_no_replace(source, target);
    }

    return false;
#else
    return mode == MoveTarget::PRIVATE ? reserve_and_rename(source, target)
                                       : link_and_unlink_no_replace(source, target);
#endif
}
#endif

// Whether all of `bytes` went to `file`.
bool write_all(int file, std::span<const std::uint8_t> bytes) {
    while (!bytes.empty()) {
        // A write leaves errno as it was unless it fails: one that writes
        // nothing and says nothing tells why as a failure of the disk.
        errno = EIO;
        const std::int64_t written = write_some(file, bytes);
        if (written <= 0) {
            return false;
        }

        bytes = bytes.subspan(static_cast<std::size_t>(written));
    }

    return true;
}

// `bytes` as the whole of a new file at `path`, on the disk. A file it
// can't finish goes.
std::expected<void, std::error_code> write_through(const std::filesystem::path& path,
                                                   std::span<const std::uint8_t> bytes) {
    const int file = open_new(path);
    if (file < 0) {
        return std::unexpected(last_error());
    }

    // Each step runs whatever the one before did, in order, and the first
    // to fail tells why.
    const auto outcome = [](bool done) { return done ? std::error_code() : last_error(); };
    const std::array<std::error_code, 3> outcomes{outcome(write_all(file, bytes)), outcome(flush_to_disk(file) == 0),
                                                  outcome(close_file(file) == 0)};
    const auto failed =
        std::ranges::find_if(outcomes, [](const std::error_code& error) { return static_cast<bool>(error); });
    if (failed != outcomes.end()) {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        return std::unexpected(*failed);
    }

    return {};
}

// `bytes` written whole beside `file`, as its name and ".new", then renamed
// over it: the file is the old one or the new one, never a part. Nothing of
// its own stays when it can't finish.
std::expected<void, std::error_code> swap_in(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    std::filesystem::path saving = file;
    saving += ".new";
    if (auto written = write_through(saving, bytes); !written) {
        return written;
    }

    std::error_code error;
    std::filesystem::rename(saving, file, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(saving, ignored);
        return std::unexpected(error);
    }

    return {};
}

// A component a path may take inside the folder: not empty, "." or "..",
// and no ':', which would name a drive on Windows (no Windows name holds
// one).
bool plain_component(std::string_view part) {
    return !part.empty() && part != "." && part != ".." && !part.contains(':');
}

bool existing_component(std::string_view part) {
#if defined(_WIN32)
    return plain_component(part);
#else
    return !part.empty() && part != "." && part != "..";
#endif
}

}  // namespace

std::optional<std::string> ascii_file_name(const std::filesystem::path& path) {
    const std::u8string units = path.filename().u8string();
    if (std::ranges::any_of(units, [](char8_t unit) { return unit > LAST_ASCII; })) {
        return std::nullopt;
    }

    std::string name;
    std::ranges::transform(units, std::back_inserter(name), [](char8_t unit) { return static_cast<char>(unit); });
    return name;
}

std::optional<std::string> utf8_file_name(std::string_view name) {
#if defined(_WIN32)
    try {
        const std::u8string units = std::filesystem::path(name).u8string();
        std::string text;
        std::ranges::transform(units, std::back_inserter(text), [](char8_t unit) { return static_cast<char>(unit); });
        return text;
    } catch (const std::system_error&) {
        return std::nullopt;
    }
#else
    return is_utf8(name) ? std::optional<std::string>(name) : std::nullopt;
#endif
}

std::optional<std::string> narrow_file_name(std::string_view name) {
#if defined(_WIN32)
    try {
        std::u8string units;
        std::ranges::transform(name, std::back_inserter(units),
                               [](char letter) { return static_cast<char8_t>(letter); });
        // MSVC's library refuses a character the code page lacks rather
        // than put '?' or one like it in its place, so a name it gives back
        // is the whole name.
        return std::filesystem::path(units).string();
    } catch (const std::system_error&) {
        return std::nullopt;
    }
#else
    return is_utf8(name) ? std::optional<std::string>(name) : std::nullopt;
#endif
}

std::optional<std::filesystem::path> GameFolder::find(std::string_view relative) const {
    std::filesystem::path path = root_;
    std::size_t start = 0;

    for (;;) {
        const std::size_t end = relative.find_first_of("\\/", start);
        const std::string_view name = relative.substr(start, end == std::string_view::npos ? end : end - start);
        if (!name.empty()) {
            const auto next = entry_named(path, name, narrow_entry_name);
            if (!next) {
                return std::nullopt;
            }

            path = *next;
        }

        if (end == std::string_view::npos) {
            return path;
        }

        start = end + 1;
    }
}

std::optional<std::vector<std::uint8_t>> GameFolder::read(std::string_view relative) const {
    const auto path = find(relative);
    std::error_code error;
    if (!path || !std::filesystem::is_regular_file(*path, error)) {
        return std::nullopt;
    }

    // A file that does not open reads as no bytes, which no reader takes.
    std::ifstream in(*path, std::ios::binary | std::ios::ate);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(std::max<std::streamoff>(in.tellg(), 0)));
    in.seekg(0);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): a stream reads bytes as characters
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<std::size_t>(in.gcount()));
    return bytes;
}

std::expected<std::vector<std::uint8_t>, ReadError> read_bounded_stream(std::istream& in, std::size_t most_bytes) {
    if (!in) {
        return std::unexpected(ReadError::UNREADABLE);
    }

    std::vector<std::uint8_t> bytes;
    std::array<char, READ_CHUNK_SIZE> chunk{};
    for (;;) {
        const std::size_t room = most_bytes - bytes.size();
        const std::size_t wanted = room < chunk.size() ? room + 1 : chunk.size();
        in.read(chunk.data(), static_cast<std::streamsize>(wanted));
        const auto got = static_cast<std::size_t>(in.gcount());
        if (got == 0) {
            break;
        }

        if (got > room) {
            return std::unexpected(ReadError::TOO_LARGE);
        }

        std::ranges::transform(std::span(chunk).first(got), std::back_inserter(bytes),
                               [](char unit) { return static_cast<std::uint8_t>(unit); });
    }

    if (in.bad()) {
        return std::unexpected(ReadError::UNREADABLE);
    }

    return bytes;
}

std::expected<std::vector<std::uint8_t>, ReadError> GameFolder::read_bounded(std::string_view relative,
                                                                             std::size_t most_bytes) const {
    const auto path = find(relative);
    std::error_code error;
    if (!path || !std::filesystem::is_regular_file(*path, error)) {
        return std::unexpected(ReadError::MISSING);
    }

    std::ifstream in(*path, std::ios::binary);
    return read_bounded_stream(in, most_bytes);
}

bool GameFolder::same_file(std::string_view first, std::string_view second) const {
    const auto first_path = find(first);
    const auto second_path = find(second);
    if (!first_path || !second_path) {
        return false;
    }

    std::error_code error;
    return std::filesystem::equivalent(*first_path, *second_path, error);
}

std::optional<std::filesystem::path> GameFolder::exact_path(std::string_view relative, bool allow_colon) const {
    const std::size_t split = relative.find_last_of("\\/");
    const std::string_view name = split == std::string_view::npos ? relative : relative.substr(split + 1);
    if (allow_colon ? !existing_component(name) : !plain_component(name)) {
        return std::nullopt;
    }

    const std::filesystem::path parent =
        split == std::string_view::npos ? root_ : find(relative.substr(0, split)).value_or(std::filesystem::path());
    std::error_code error;
    if (parent.empty() || !std::filesystem::is_directory(parent, error)) {
        return std::nullopt;
    }

    return parent / std::filesystem::path(std::string(name));
}

std::optional<std::filesystem::path> GameFolder::planned_path(std::string_view relative) const {
    if (const auto at = find(relative)) {
        return at;
    }

    return exact_path(relative, false);
}

bool GameFolder::staging_aliases(std::string_view target, std::string_view other) const {
    const auto target_path = planned_path(target);
    const auto other_path = planned_path(other);
    if (!target_path || !other_path) {
        return false;
    }

    std::error_code error;
    std::filesystem::path staging = *target_path;
    if (std::filesystem::is_symlink(*target_path, error)) {
        staging = std::filesystem::canonical(*target_path, error);
        if (error) {
            return false;
        }
    }

    staging += ".new";
    if (std::filesystem::equivalent(staging, *other_path, error)) {
        return true;
    }

    constexpr int MAX_LINK_HOPS = 16;
    for (int hop = 0; hop < MAX_LINK_HOPS; ++hop) {
        std::error_code link_error;
        if (!std::filesystem::is_symlink(staging, link_error)) {
            std::error_code staging_error;
            std::error_code other_error;
            const std::filesystem::path canonical_staging = std::filesystem::weakly_canonical(staging, staging_error);
            const std::filesystem::path canonical_other = std::filesystem::weakly_canonical(*other_path, other_error);
            return !canonical_staging.empty() && canonical_staging == canonical_other;
        }

        const std::filesystem::path linked = std::filesystem::read_symlink(staging, link_error);
        staging = linked.is_absolute() ? linked : staging.parent_path() / linked;
    }

    // Fail closed when a symlink chain or loop does not resolve within MAX_LINK_HOPS.
    return true;
}

std::vector<std::string> GameFolder::matching_entries(std::string_view relative, std::string_view name) const {
    std::vector<std::string> matches;
    const auto folder = find(relative);
    std::error_code error;
    if (!folder || !std::filesystem::is_directory(*folder, error)) {
        return matches;
    }

    walk(*folder, [&](const std::filesystem::directory_entry& entry) {
        const auto entry_name = narrow_entry_name(entry.path());
        if (entry_name && ids::equal_ignoring_case(*entry_name, name)) {
            matches.push_back(*entry_name);
        }

        return false;
    });

    std::ranges::sort(matches, ids::less_ignoring_case);
    return matches;
}

bool GameFolder::has_folder(std::string_view relative) const {
    const auto path = find(relative);
    std::error_code error;
    return path && std::filesystem::is_directory(*path, error);
}

bool GameFolder::is_directory_entry(std::string_view relative) const {
    const auto path = find(relative);
    std::error_code error;
    return path && std::filesystem::is_directory(std::filesystem::symlink_status(*path, error));
}

std::optional<std::filesystem::path> GameFolder::path_of(std::string_view relative, bool make_folders) const {
    std::vector<std::string_view> parts;

    for (std::size_t start = 0;;) {
        const std::size_t end = relative.find_first_of("\\/", start);
        parts.push_back(relative.substr(start, end == std::string_view::npos ? end : end - start));
        if (end == std::string_view::npos) {
            break;
        }

        start = end + 1;
    }

    std::filesystem::path at = root_;

    for (std::size_t index = 0; index < parts.size(); ++index) {
        const std::string_view part = parts[index];
        if (!plain_component(part)) {
            return std::nullopt;
        }

        if (const auto found = entry_named(at, part, ascii_file_name)) {
            at = *found;
        } else {
            std::u8string units;
            std::ranges::transform(part, std::back_inserter(units),
                                   [](char letter) { return static_cast<char8_t>(letter); });
            at /= std::filesystem::path(units);
        }

        if (index + 1 < parts.size()) {
            std::error_code error;

            if (make_folders) {
                std::filesystem::create_directories(at, error);
            }

            if (!std::filesystem::is_directory(at, error)) {
                return std::nullopt;
            }
        }
    }

    return at;
}

bool GameFolder::write(std::string_view relative, std::span<const std::uint8_t> bytes) const {
    const auto at = path_of(relative, true);
    if (!at) {
        return false;
    }

    std::ofstream out(*at, std::ios::binary | std::ios::trunc);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): a stream writes bytes as characters
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
    return !out.fail();
}

std::expected<void, std::error_code> GameFolder::replace(std::string_view relative,
                                                         std::span<const std::uint8_t> bytes) const {
    const auto at = find(relative);
    if (!at) {
        return std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory));
    }

    std::error_code error;
    const std::filesystem::path file =
        std::filesystem::is_symlink(*at, error) ? std::filesystem::canonical(*at, error) : *at;
    if (error) {
        return std::unexpected(error);
    }

    return swap_in(file, bytes);
}

std::expected<void, std::error_code> GameFolder::save(std::string_view relative,
                                                      std::span<const std::uint8_t> bytes) const {
    if (find(relative)) {
        return replace(relative, bytes);
    }

    const std::size_t split = relative.find_last_of("\\/");
    const std::string_view name = split == std::string_view::npos ? relative : relative.substr(split + 1);
    if (!plain_component(name)) {
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    std::filesystem::path file = root_;
    if (split != std::string_view::npos) {
        const auto folder = path_of(relative.substr(0, split), true);
        std::error_code error;
        if (folder) {
            std::filesystem::create_directories(*folder, error);
        }

        if (!folder || !std::filesystem::is_directory(*folder, error)) {
            return std::unexpected(error ? error : std::make_error_code(std::errc::not_a_directory));
        }

        file = *folder;
    }

    // The name as the narrow listing gives it back, in the code page on
    // Windows.
    file /= std::filesystem::path(std::string(name));
    return swap_in(file, bytes);
}

namespace {

std::expected<void, std::error_code> remove_status(const std::filesystem::path& at,
                                                   std::filesystem::file_status status) {
    if (std::filesystem::is_directory(status)) {
        return std::unexpected(std::make_error_code(std::errc::is_a_directory));
    }

    // A file another program took away first is gone all the same.
    std::error_code error;
    std::filesystem::remove(at, error);
    return error ? std::expected<void, std::error_code>(std::unexpected(error))
                 : std::expected<void, std::error_code>();
}

}  // namespace

std::expected<void, std::error_code> GameFolder::remove(std::string_view relative) const {
    const auto at = find(relative);
    if (!at) {
        return std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory));
    }

    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::symlink_status(*at, error);
    if (error && error != std::errc::no_such_file_or_directory) {
        return std::unexpected(error);
    }

    return remove_status(*at, status);
}

std::expected<void, std::error_code> GameFolder::remove_exact_entry(std::string_view relative) const {
    const auto at = exact_path(relative, true);
    if (!at) {
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::symlink_status(*at, error);
    if (error) {
        return std::unexpected(error);
    }

    if (!std::filesystem::exists(status)) {
        return std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory));
    }

    return remove_status(*at, status);
}

std::expected<void, std::error_code> GameFolder::move_entry(std::string_view from, std::string_view to) const {
    const auto source = find(from);
    if (!source) {
        return std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory));
    }

    const auto target = planned_path(to);
    if (!target) {
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    if (!rename_no_replace(*source, *target, MoveTarget::SHARED)) {
        return std::unexpected(last_error());
    }

    return {};
}

std::expected<void, std::error_code> GameFolder::move_exact_entry(std::string_view from, std::string_view to,
                                                                  MoveTarget mode) const {
    const auto source = exact_path(from, true);
    const auto target = exact_path(to, true);
    if (!source || !target) {
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    if (!rename_no_replace(*source, *target, mode)) {
        return std::unexpected(last_error());
    }

    return {};
}

std::vector<std::string> GameFolder::entries(std::string_view relative, EntryKind kind) const {
    std::vector<std::string> names;
    const auto folder = path_of(relative, false);
    std::error_code error;
    if (!folder || !std::filesystem::is_directory(*folder, error)) {
        return names;
    }

    walk(*folder, [&](const std::filesystem::directory_entry& entry) {
        const auto name = narrow_entry_name(entry.path());
        const bool listed = kind == EntryKind::FOLDERS ? entry.is_directory(error) : entry.is_regular_file(error);
        if (name && listed) {
            names.push_back(*name);
        }

        return false;
    });

    std::ranges::sort(names, ids::less_ignoring_case);
    return names;
}

}  // namespace wh::filesystem
