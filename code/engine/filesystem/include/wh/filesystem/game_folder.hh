// SPDX-License-Identifier: GPL-3.0-or-later
// wh::filesystem::GameFolder -- the game's folder by WA.exe's relative paths
// ("DATA\Gfx\Gfx.dir"), matched case-insensitively on every system, as
// Windows matches them. Everything the project reads from the game's folder
// or writes into it (the scheme and team editors too) goes through it.
#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace wh::filesystem {

enum class EntryKind : std::uint8_t {
    FILES,
    FOLDERS,
};

enum class ReadError : std::uint8_t {
    MISSING,
    UNREADABLE,
    TOO_LARGE,
};

enum class MoveTarget : std::uint8_t {
    SHARED,   // destination may be created concurrently; POSIX fallback uses linkat + unlink
    PRIVATE,  // destination is a freshly reserved private slot; POSIX fallback uses O_EXCL + rename
};

// A name on disk as WA.exe's narrow names hold it: ASCII only, none for
// another (a name the system's narrow encoding need not keep).
[[nodiscard]] std::optional<std::string> ascii_file_name(const std::filesystem::path& path);

// `name`, in the system's narrow encoding as GameFolder::entries lists it,
// in UTF-8. None for bytes that encoding doesn't give: on Windows, ones its
// code page doesn't take, elsewhere, where it is UTF-8, ones that aren't.
[[nodiscard]] std::optional<std::string> utf8_file_name(std::string_view name);

// `name`, in UTF-8, in the system's narrow encoding, as GameFolder::entries
// lists names and save() takes them. None for a character that encoding
// can't hold, and for bytes that aren't UTF-8.
[[nodiscard]] std::optional<std::string> narrow_file_name(std::string_view name);

class GameFolder {
public:
    explicit GameFolder(std::filesystem::path root) : root_(std::move(root)) {}

    // The file at `relative` (components split at '\' or '/'), or nothing
    // when no file matches.
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> read(std::string_view relative) const;

    // The file at `relative`, up to `most_bytes` bytes, without reading past
    // `most_bytes + 1` bytes or allocating from the file's full size.
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, ReadError> read_bounded(std::string_view relative,
                                                                                   std::size_t most_bytes) const;

    // Whether `first` and `second` match existing entries that refer to the
    // same file or folder on disk (including through links or case aliases).
    [[nodiscard]] bool same_file(std::string_view first, std::string_view second) const;

    // Whether `target`'s staging file (its resolved path plus ".new", matching
    // replace() and save()) aliases `other`, including through links or when
    // either path does not yet exist.
    [[nodiscard]] bool staging_aliases(std::string_view target, std::string_view other) const;

    // Every entry name in `relative` (files, folders and links, including
    // dangling links) matching `name` ignoring case, in the system's narrow
    // encoding and in order ignoring case; empty when `relative` is not a
    // folder.
    [[nodiscard]] std::vector<std::string> matching_entries(std::string_view relative, std::string_view name) const;

    [[nodiscard]] bool has_folder(std::string_view relative) const;

    // Whether `relative` matches an actual folder (not a symbolic link to one).
    [[nodiscard]] bool is_directory_entry(std::string_view relative) const;

    // Where `relative` (components split at '\' or '/') is or would be:
    // each component the entry of that name in any case when there is one,
    // else the name as given. With `make_folders` the folders before the
    // last component are made when they are missing. None for a folder that
    // is not one, and for an empty, ".", ".." or drive component, so the
    // path never leaves the folder.
    [[nodiscard]] std::optional<std::filesystem::path> path_of(std::string_view relative, bool make_folders) const;

    // `bytes` written as the whole file at `relative`, replacing it, its
    // folders made; whether it was.
    [[nodiscard]] bool write(std::string_view relative, std::span<const std::uint8_t> bytes) const;

    // `bytes` in place of the file at `relative`, whole or not at all:
    // written beside it with ".new" after its name, on the disk and not
    // only in the system's cache, then renamed over it. The file at a link
    // is replaced, and the link kept. Why not, with nothing left beside it:
    // std::errc::no_such_file_or_directory with no file to replace.
    [[nodiscard]] std::expected<void, std::error_code> replace(std::string_view relative,
                                                               std::span<const std::uint8_t> bytes) const;

    // `bytes` as the whole file at `relative`, whole or not at all: in place
    // of the file there, as replace() does, or else as a new file written
    // beside it with ".new" after its name, on the disk, then renamed to
    // it. Its folders are made, and its last component is a name in the
    // system's narrow encoding (narrow_file_name). Why not, with nothing
    // left beside it.
    [[nodiscard]] std::expected<void, std::error_code> save(std::string_view relative,
                                                            std::span<const std::uint8_t> bytes) const;

    // The file at `relative`, by its path in any case, taken away; a link
    // goes, and not the file it links to. Why not: no file there is
    // std::errc::no_such_file_or_directory, and a folder
    // std::errc::is_a_directory, which stays.
    [[nodiscard]] std::expected<void, std::error_code> remove(std::string_view relative) const;

    // The file at `relative`, matching its parent folder ignoring case and its
    // final entry name exactly; never follows a link at the final entry.
    [[nodiscard]] std::expected<void, std::error_code> remove_exact_entry(std::string_view relative) const;

    // Moves the existing entry at `from` to `to` without following a link at
    // `from` or replacing an existing entry at `to`.
    [[nodiscard]] std::expected<void, std::error_code> move_entry(std::string_view from, std::string_view to) const;

    // Moves `from` to `to` matching each final entry name exactly (its parent
    // folder matched ignoring case), without following links or replacing `to`.
    [[nodiscard]] std::expected<void, std::error_code> move_exact_entry(std::string_view from, std::string_view to,
                                                                        MoveTarget mode = MoveTarget::SHARED) const;

    // The names of the files or folders in the folder at `relative`, as
    // WA.exe's narrow listing sees them and read() matches them: in the
    // system's narrow encoding, leaving out a name it can't hold. In order
    // ignoring case; none when it is not a folder.
    [[nodiscard]] std::vector<std::string> entries(std::string_view relative, EntryKind kind) const;

    [[nodiscard]] const std::filesystem::path& root() const { return root_; }

private:
    [[nodiscard]] std::optional<std::filesystem::path> find(std::string_view relative) const;
    [[nodiscard]] std::optional<std::filesystem::path> exact_path(std::string_view relative, bool allow_colon) const;
    [[nodiscard]] std::optional<std::filesystem::path> planned_path(std::string_view relative) const;

    std::filesystem::path root_;
};

}  // namespace wh::filesystem
