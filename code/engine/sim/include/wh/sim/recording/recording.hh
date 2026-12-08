// SPDX-License-Identifier: GPL-3.0-or-later
// A match WA.exe played, recorded inside WA.exe as it played it: what wh-sim
// needs to start the match where the recording starts, and step by step the
// commands and digests of WA.exe's state after the step.
// tests/match/recorded_matches_tests.cc plays every recording through wh-sim
// from its first step and checks each digest. The scheme and the setup's
// plain fields travel as WA.exe's bytes, so a recording stays usable when
// wh-sim reads more of them; the transient state travels by name, and the
// digests cover the names the recording had. Format 4 adds where the match
// came from and WA.exe's state at the match setup's capture points
// (docs/design/setup.md, 2.2 and 6.2): S0 the replay worker's result, S1 the
// settings block the construction starts from with the land, S2 and S3 two
// checkpoints of named regions and values, S4 the state before the first
// step (`initial`, as in format 3) with the spawn keys, and S5 the start
// checksum; and per step the sync point. decode still reads format 3, with
// all of these empty. Format 5 adds the landscape's cut shapes, format 6 the
// pictures the simulation lands as landscape: the cursor's target images
// (the girders) and the aim arrows (the Longbow's). Format 7 adds per step
// the display's ticks since the step before (message PRESENTATION),
// which wh-sim delivers itself; a step's snapshot is then taken at the first
// of them, before message PRESENTATION. Before format 7 the snapshot is taken at the
// step and holds what the ticks did, so those steps take none. Format 8 adds
// per step WA.exe's screen modes as its frame after the step drew with them
// (ScreenModes): this machine's keys change them outside the match's state,
// so a recording that leaves them out is drawn with the player's own.
// wh-sim's tests read it, and the recorder inside WA.exe writes it.
#pragma once

#include <wh/sim/match.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/setup/host_switches.hh>
#include <wh/sim/setup/land_facts.hh>
#include <wh/sim/state/landscape.hh>
#include <wh/sim/state/match_setup.hh>
#include <wh/sim/state/scheme.hh>
#include <wh/sim/state/setup_fields.hh>
#include <wh/sim/state/spawn_keys.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/transient_image.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::sim::recording {

inline constexpr std::array<std::uint8_t, 8> MAGIC{'W', 'A', 'S', 'I', 'M', 'R', 'E', 'C'};
inline constexpr std::uint32_t FORMAT_VERSION = 8;
// The oldest format decode reads.
inline constexpr std::uint32_t OLDEST_FORMAT_VERSION = 3;

// The names of a checkpoint's regions (docs/design/setup.md, 6.2).
namespace regions {
inline constexpr std::string_view SETTINGS = "settings";
inline constexpr std::string_view SETUP_FIELDS = "setup fields";
inline constexpr std::string_view FRAME_BLOCK = "frame block";
inline constexpr std::string_view HANDLES = "handles";
inline constexpr std::string_view RANDOM_BLOCK = "random block";
inline constexpr std::string_view TEAM_REGION = "team region";
inline constexpr std::string_view WEAPON_SPAWN_FLAGS = "weapon spawn flags";
inline constexpr std::string_view ALLIANCE_TURNS = "alliance turns";
inline constexpr std::string_view WORLD_WIND = "world wind";
inline constexpr std::string_view WORLD_SETTLE = "world settle";
inline constexpr std::string_view LIVE_BLOCK = "live block";
inline constexpr std::string_view WEAPON_TABLE = "weapon table";
}  // namespace regions

// WA.exe's state outside wh-sim's reach: the stream, the transient state by
// name, the landscape and (format 4) the spawn keys.
struct Snapshot {
    StateImage image;
    std::vector<NamedValue> values;  // describe() of the transient image
    std::int32_t cache_entity = -1;
    std::vector<std::uint8_t> overlaps;
    std::uint32_t team_count = 0;
    Landscape landscape;
    SpawnKeys spawn_keys;

    friend bool operator==(const Snapshot&, const Snapshot&) = default;
};

// A sync point WA.exe passed after a step: its frame and the checksum it
// sent.
struct SyncPoint {
    std::uint32_t frame = 0;
    std::uint32_t hash = 0;

    friend bool operator==(const SyncPoint&, const SyncPoint&) = default;
};

// The screen's modes, which Insert, Delete, Alt+Delete and Shift+Alt+Delete
// step: the detail level, how many of the worms' tags are left off, the
// tags drawn see-through and the precise clocks.
// Nothing in the match's state reads them; only the drawing does.
struct ScreenModes {
    std::int32_t detail = 0;
    std::int32_t tags_left_off = 0;
    std::int32_t see_through = 0;
    std::int32_t precise_clocks = 0;

    friend bool operator==(const ScreenModes&, const ScreenModes&) = default;
};

struct Step {
    // What WA.exe changed between the previous step and this one, outside
    // the engine step (its input, its drawing, its instant replay's reload):
    // wh-sim takes the match over from it before the step.
    std::optional<Snapshot> before;
    std::vector<Command> commands;
    // The keys WA.exe took during the step, its queue at the sync point, and
    // its display's ticks since the step before (format 7; before it none,
    // and what they did comes in `before`).
    LocalInput input{.display_ticks = 0};
    // WA.exe's state after the step.
    std::uint64_t hashed = 0;
    std::uint64_t unhashed = 0;
    std::uint64_t landscape = 0;
    std::uint64_t transient = 0;
    std::optional<SyncPoint> sync;
    // The screen's modes the frame after the step drew with (format 8).
    // None before format 8: the reader keeps WA.exe's start values (the
    // detail level and tags of the match's options, one tag left off).
    std::optional<ScreenModes> screen;

    friend bool operator==(const Step&, const Step&) = default;
};

// The parity case's name, or the replay's file name with its SHA-256.
struct RecordingOrigin {
    std::string name;
    std::array<std::uint8_t, 32> sha256{};

    friend bool operator==(const RecordingOrigin&, const RecordingOrigin&) = default;
};

struct NamedBytes {
    std::string name;
    std::vector<std::uint8_t> bytes;

    friend bool operator==(const NamedBytes&, const NamedBytes&) = default;
};

// WA.exe's state at a capture point inside the construction (S2, S3): named
// regions of memory (regions:: above), named values, the landscape and the
// spawn keys.
struct Checkpoint {
    std::vector<NamedBytes> regions;
    std::vector<NamedValue> values;
    std::optional<Landscape> landscape;
    SpawnKeys spawn_keys;

    friend bool operator==(const Checkpoint&, const Checkpoint&) = default;
};

// The replay a match was set up from: its header chunk, its container
// format and its map block, as the file has them.
struct ReplaySource {
    std::vector<std::uint8_t> header_chunk;
    std::uint16_t container_format = 0;
    std::vector<std::uint8_t> map_block;

    friend bool operator==(const ReplaySource&, const ReplaySource&) = default;
};

// S0: what the recording's reader leaves: the settings block, the active
// scheme, the rolling seed and data\land.dat's SHA-256.
struct WorkerCheckpoint {
    std::vector<std::uint8_t> settings;
    std::array<std::uint8_t, 402> scheme{};
    std::uint32_t rolling_seed = 0;
    std::array<std::uint8_t, 32> land_sha256{};

    friend bool operator==(const WorkerCheckpoint&, const WorkerCheckpoint&) = default;
};

struct Recording {
    RecordingOrigin origin;
    setup::HostSwitches host;
    std::optional<ReplaySource> replay;
    std::optional<WorkerCheckpoint> worker;  // S0
    std::vector<std::uint8_t> launch_settings;  // S1: the settings block (SCHEME_SIZE bytes)
    std::optional<setup::LandFacts> land;       // S1: land.dat as WA.exe read it
    std::optional<Checkpoint> before_finalize;  // S2
    std::optional<Checkpoint> before_tree;      // S3
    std::optional<std::uint32_t> start_fingerprint;  // S4
    std::optional<std::uint32_t> start_checksum;  // S5: the replay's command 9

    std::vector<std::uint8_t> scheme;        // SCHEME_SIZE bytes: the settings block after setup
    std::vector<std::uint8_t> setup_fields;  // sizeof(SetupFields) bytes
    std::array<std::optional<GlyphTiming>, GLYPH_COUNT> glyphs{};
    std::array<std::optional<CollisionShape>, SHAPE_COUNT> shapes{};
    // The shapes explosions cut the landscape with (format 5 on).
    std::array<std::optional<CollisionShape>, LANDSCAPE_CUT_COUNT> landscape_cuts{};
    // The cursor's target images, and the aim arrows (format 6 on).
    ImageMasks target_images = ImageMasks(TARGET_IMAGE_COUNT);
    ImageMasks arrow_images = ImageMasks(ARROW_IMAGE_COUNT);
    std::array<WeaponDef, WEAPON_COUNT> weapons{};
    // Before the first step.
    Snapshot initial;
    // The transient names every step's digest covers.
    std::vector<std::string> digest_names;
    std::vector<Step> steps;

    friend bool operator==(const Recording&, const Recording&) = default;
};

// FNV-1a over bytes, 64-bit.
inline std::uint64_t digest(std::span<const std::uint8_t> bytes, std::uint64_t hash = 0xCBF29CE484222325ull) {
    for (const std::uint8_t byte : bytes) {
        hash ^= byte;
        hash *= 0x100000001B3ull;
    }

    return hash;
}

inline std::uint64_t digest_value(std::uint64_t hash, std::int64_t value) {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, 8>>(value);
    return digest(bytes, hash);
}

inline std::uint64_t landscape_digest(const Landscape& landscape) {
    std::uint64_t hash = digest(landscape.mask.rows);

    for (const std::int64_t value :
         {std::int64_t{landscape.mask.width}, std::int64_t{landscape.mask.height},
          static_cast<std::int64_t>(landscape.mask.stride), std::int64_t{landscape.clip_left},
          std::int64_t{landscape.clip_top}, std::int64_t{landscape.clip_right}, std::int64_t{landscape.clip_bottom},
          std::int64_t{landscape.indestructible}}) {
        hash = digest_value(hash, value);
    }

    return hash;
}

// The named values among `names`, then the cache entity and the broad-phase
// flags. A name the image does not have counts as a value no field holds.
// Whether a transient value is WA.exe's match state to judge wh-sim by. The
// camera's set box is not: the placement cursor that sets it is the
// frontend's, and the box is not in the checksum. A recording leaves it out of
// the names its digests cover.
inline bool judged_transient(std::string_view name) { return !name.starts_with("camera set box"); }

inline std::uint64_t transient_digest(const TransientImage& image, std::span<const std::string> names) {
    std::map<std::string, std::int64_t, std::less<>> values;

    for (const auto& [name, value] : describe(image)) {
        values.emplace(name, value);
    }

    std::uint64_t hash = 0xCBF29CE484222325ull;

    for (const std::string& name : names) {
        const auto found = values.find(name);
        hash = digest_value(hash, found == values.end() ? std::int64_t{0x7EADBEEF00000000} : found->second);
    }

    hash = digest_value(hash, image.cache_entity);
    return digest(image.overlaps, hash);
}

// A step's local input as one byte of flags.
inline std::uint8_t input_flags(const LocalInput& input) {
    return static_cast<std::uint8_t>((input.team_replay_key ? 1 : 0) | (input.manager_replay_key ? 2 : 0) |
                                     (input.skip_key ? 4 : 0) | (input.queue_drained ? 8 : 0) |
                                     (input.engine_frame_held ? 16 : 0));
}

inline LocalInput input_of(std::uint8_t flags) {
    return {.team_replay_key = (flags & 1) != 0,
            .manager_replay_key = (flags & 2) != 0,
            .skip_key = (flags & 4) != 0,
            .queue_drained = (flags & 8) != 0,
            .display_ticks = 0,
            .engine_frame_held = (flags & 16) != 0};
}

// The bytes: little-endian, lengths before their contents.
class Writer {
public:
    void u8(std::uint8_t value) { bytes_.push_back(value); }

    void u16(std::uint16_t value) {
        u8(static_cast<std::uint8_t>(value));
        u8(static_cast<std::uint8_t>(value >> 8));
    }

    void u32(std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) {
            u8(static_cast<std::uint8_t>(value >> shift));
        }
    }

    void s32(std::int32_t value) { u32(static_cast<std::uint32_t>(value)); }

    void u64(std::uint64_t value) {
        u32(static_cast<std::uint32_t>(value));
        u32(static_cast<std::uint32_t>(value >> 32));
    }

    void block(std::span<const std::uint8_t> values) {
        u32(static_cast<std::uint32_t>(values.size()));
        fixed(values);
    }

    // Bytes whose count the format fixes, without a length.
    void fixed(std::span<const std::uint8_t> values) { bytes_.insert(bytes_.end(), values.begin(), values.end()); }

    void text(const std::string& value) {
        u32(static_cast<std::uint32_t>(value.size()));

        for (const char character : value) {
            u8(static_cast<std::uint8_t>(character));
        }
    }

    [[nodiscard]] std::vector<std::uint8_t> take() { return std::move(bytes_); }

private:
    std::vector<std::uint8_t> bytes_;
};

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] bool failed() const { return failed_; }

    // Refuses the file for what was read, not for its length.
    void fail() { failed_ = true; }

    std::uint8_t u8() {
        if (position_ >= bytes_.size()) {
            failed_ = true;
            return 0;
        }

        return bytes_[position_++];
    }

    std::uint16_t u16() {
        const std::uint8_t low = u8();
        return static_cast<std::uint16_t>(low | (u8() << 8));
    }

    std::uint32_t u32() {
        std::uint32_t value = 0;

        for (int shift = 0; shift < 32; shift += 8) {
            value |= static_cast<std::uint32_t>(u8()) << shift;
        }

        return value;
    }

    std::int32_t s32() { return static_cast<std::int32_t>(u32()); }

    std::uint64_t u64() {
        const std::uint64_t low = u32();
        return low | static_cast<std::uint64_t>(u32()) << 32;
    }

    std::vector<std::uint8_t> block() { return bytes(u32()); }

    template <std::size_t N>
    std::array<std::uint8_t, N> fixed() {
        std::array<std::uint8_t, N> values{};
        // N bytes, or none when the reader fails.
        std::ranges::copy(bytes(N), values.begin());
        return values;
    }

    std::string text() {
        std::string text;

        for (const std::uint8_t value : block()) {
            text.push_back(static_cast<char>(value));
        }

        return text;
    }

    [[nodiscard]] bool at_end() const { return position_ == bytes_.size(); }

private:
    // The next `size` bytes, or none when fewer are left (the reader is failed
    // then).
    std::vector<std::uint8_t> bytes(std::size_t size) {
        if (failed_ || size > bytes_.size() - position_) {
            failed_ = true;
            return {};
        }

        std::vector<std::uint8_t> values(bytes_.begin() + static_cast<std::ptrdiff_t>(position_),
                                         bytes_.begin() + static_cast<std::ptrdiff_t>(position_ + size));
        position_ += size;
        return values;
    }

    std::span<const std::uint8_t> bytes_;
    std::size_t position_ = 0;
    bool failed_ = false;
};

inline void write_mask(Writer& out, const CollisionMask& mask) {
    out.s32(mask.width);
    out.s32(mask.height);
    out.u32(static_cast<std::uint32_t>(mask.stride));
    out.block(mask.rows);
}

inline CollisionMask read_mask(Reader& in) {
    CollisionMask mask;
    mask.width = in.s32();
    mask.height = in.s32();
    mask.stride = in.u32();
    mask.rows = in.block();

    // A mask's rows hold its height and each row its width: the collision
    // lookups index the rows unchecked.
    const auto stride = static_cast<std::uint64_t>(mask.stride);
    if (mask.width < 0 || mask.height < 0 || static_cast<std::uint64_t>(mask.width) > stride * 8 ||
        stride * static_cast<std::uint64_t>(mask.height) > mask.rows.size()) {
        in.fail();
    }

    return mask;
}

// A table of pictures: its count, then each one present or not.
inline void write_images(Writer& out, const ImageMasks& images) {
    out.u32(static_cast<std::uint32_t>(images.size()));

    for (const auto& image : images) {
        out.u8(image.has_value() ? 1 : 0);

        if (image) {
            write_mask(out, *image);
        }
    }
}

// Into `images`, which must have the count the file gives.
inline bool read_images(Reader& in, ImageMasks& images) {
    if (in.u32() != images.size()) {
        return false;
    }

    for (auto& image : images) {
        if (in.u8() != 0) {
            image = read_mask(in);
        }
    }

    return true;
}

inline void write_shape(Writer& out, const std::optional<CollisionShape>& shape) {
    out.u8(shape.has_value() ? 1 : 0);

    if (!shape) {
        return;
    }

    out.u8(shape->landscape ? 1 : 0);
    out.s32(shape->hot_x);
    out.s32(shape->hot_y);
    write_mask(out, shape->mask);
}

inline std::optional<CollisionShape> read_shape(Reader& in) {
    if (in.u8() == 0) {
        return std::nullopt;
    }

    CollisionShape shape;
    shape.landscape = in.u8() != 0;
    shape.hot_x = in.s32();
    shape.hot_y = in.s32();
    shape.mask = read_mask(in);
    return shape;
}

inline void write_landscape(Writer& out, const Landscape& landscape) {
    write_mask(out, landscape.mask);

    for (const std::int32_t value :
         {landscape.clip_left, landscape.clip_top, landscape.clip_right, landscape.clip_bottom}) {
        out.s32(value);
    }

    out.u8(landscape.indestructible ? 1 : 0);
}

inline Landscape read_landscape(Reader& in) {
    Landscape landscape;
    landscape.mask = read_mask(in);
    landscape.clip_left = in.s32();
    landscape.clip_top = in.s32();
    landscape.clip_right = in.s32();
    landscape.clip_bottom = in.s32();
    landscape.indestructible = in.u8() != 0;
    return landscape;
}

inline void write_spawn_keys(Writer& out, const SpawnKeys& keys) {
    out.u32(static_cast<std::uint32_t>(keys.entries.size()));

    for (const SpawnKey& key : keys.entries) {
        out.s32(key.key);
        out.s32(key.weight);
    }
}

inline SpawnKeys read_spawn_keys(Reader& in) {
    SpawnKeys keys;
    const std::uint32_t count = in.u32();
    for (std::uint32_t index = 0; index < count && !in.failed(); ++index) {
        const std::int32_t key = in.s32();
        keys.entries.push_back({.key = key, .weight = in.s32()});
    }

    return keys;
}

inline void write_values(Writer& out, const std::vector<NamedValue>& values) {
    out.u32(static_cast<std::uint32_t>(values.size()));

    for (const auto& [name, value] : values) {
        out.text(name);
        out.u64(static_cast<std::uint64_t>(value));
    }
}

inline std::vector<NamedValue> read_values(Reader& in) {
    std::vector<NamedValue> values;
    const std::uint32_t count = in.u32();
    for (std::uint32_t index = 0; index < count && !in.failed(); ++index) {
        std::string name = in.text();
        const auto value = static_cast<std::int64_t>(in.u64());
        values.emplace_back(std::move(name), value);
    }

    return values;
}

inline void write_snapshot(Writer& out, const Snapshot& snapshot) {
    out.block(snapshot.image.hashed);
    out.block(snapshot.image.unhashed);
    write_values(out, snapshot.values);
    out.s32(snapshot.cache_entity);
    out.block(snapshot.overlaps);
    out.u32(snapshot.team_count);
    write_landscape(out, snapshot.landscape);
    write_spawn_keys(out, snapshot.spawn_keys);
}

inline Snapshot read_snapshot(Reader& in, std::uint32_t version) {
    Snapshot snapshot;
    snapshot.image.hashed = in.block();
    snapshot.image.unhashed = in.block();
    snapshot.values = read_values(in);
    snapshot.cache_entity = in.s32();
    snapshot.overlaps = in.block();
    snapshot.team_count = in.u32();
    snapshot.landscape = read_landscape(in);

    if (version >= 4) {
        snapshot.spawn_keys = read_spawn_keys(in);
    }

    return snapshot;
}

inline void write_checkpoint(Writer& out, const Checkpoint& checkpoint) {
    out.u32(static_cast<std::uint32_t>(checkpoint.regions.size()));

    for (const NamedBytes& region : checkpoint.regions) {
        out.text(region.name);
        out.block(region.bytes);
    }

    write_values(out, checkpoint.values);
    out.u8(checkpoint.landscape.has_value() ? 1 : 0);

    if (checkpoint.landscape) {
        write_landscape(out, *checkpoint.landscape);
    }

    write_spawn_keys(out, checkpoint.spawn_keys);
}

inline Checkpoint read_checkpoint(Reader& in) {
    Checkpoint checkpoint;
    const std::uint32_t count = in.u32();
    for (std::uint32_t index = 0; index < count && !in.failed(); ++index) {
        std::string name = in.text();
        checkpoint.regions.push_back({.name = std::move(name), .bytes = in.block()});
    }

    checkpoint.values = read_values(in);

    if (in.u8() != 0) {
        checkpoint.landscape = read_landscape(in);
    }

    checkpoint.spawn_keys = read_spawn_keys(in);
    return checkpoint;
}

inline void write_land(Writer& out, const setup::LandFacts& land) {
    out.s32(land.width);
    out.s32(land.height);
    out.u32(land.border);
    out.u32(land.water_bottom_percent);
    out.u32(static_cast<std::uint32_t>(land.spawn_points.size()));

    for (const auto& point : land.spawn_points) {
        out.s32(point.x);
        out.s32(point.y);
    }

    write_mask(out, land.collision);
}

inline setup::LandFacts read_land(Reader& in) {
    setup::LandFacts land;
    land.width = in.s32();
    land.height = in.s32();
    land.border = in.u32();
    land.water_bottom_percent = in.u32();
    const std::uint32_t count = in.u32();
    for (std::uint32_t index = 0; index < count && !in.failed(); ++index) {
        const std::int32_t x = in.s32();
        land.spawn_points.push_back({.x = x, .y = in.s32()});
    }

    land.collision = read_mask(in);
    return land;
}

inline void write_optional_u32(Writer& out, const std::optional<std::uint32_t>& value) {
    out.u8(value.has_value() ? 1 : 0);

    if (value) {
        out.u32(*value);
    }
}

inline std::optional<std::uint32_t> read_optional_u32(Reader& in) {
    if (in.u8() == 0) {
        return std::nullopt;
    }

    return in.u32();
}

// The format-4 fields before the format-3 body.
inline void write_setup(Writer& out, const Recording& recording) {
    out.text(recording.origin.name);
    out.fixed(recording.origin.sha256);
    out.u64(recording.host.rubberworm_emulation);
    out.s32(recording.host.px_bug_emulation);
    out.u8(recording.host.from_wormnet ? 1 : 0);
    out.u8(recording.host.has_display ? 1 : 0);
    out.u8(recording.replay.has_value() ? 1 : 0);

    if (recording.replay) {
        out.block(recording.replay->header_chunk);
        out.u16(recording.replay->container_format);
        out.block(recording.replay->map_block);
    }

    out.u8(recording.worker.has_value() ? 1 : 0);

    if (recording.worker) {
        out.block(recording.worker->settings);
        out.fixed(recording.worker->scheme);
        out.u32(recording.worker->rolling_seed);
        out.fixed(recording.worker->land_sha256);
    }

    out.block(recording.launch_settings);
    out.u8(recording.land.has_value() ? 1 : 0);

    if (recording.land) {
        write_land(out, *recording.land);
    }

    for (const auto* checkpoint : {&recording.before_finalize, &recording.before_tree}) {
        out.u8(checkpoint->has_value() ? 1 : 0);

        if (*checkpoint) {
            write_checkpoint(out, **checkpoint);
        }
    }

    write_optional_u32(out, recording.start_fingerprint);
    write_optional_u32(out, recording.start_checksum);
}

inline void read_setup(Reader& in, Recording& recording) {
    recording.origin.name = in.text();
    recording.origin.sha256 = in.fixed<32>();
    recording.host.rubberworm_emulation = in.u64();
    recording.host.px_bug_emulation = in.s32();
    recording.host.from_wormnet = in.u8() != 0;
    recording.host.has_display = in.u8() != 0;

    if (in.u8() != 0) {
        ReplaySource replay;
        replay.header_chunk = in.block();
        replay.container_format = in.u16();
        replay.map_block = in.block();
        recording.replay = std::move(replay);
    }

    if (in.u8() != 0) {
        WorkerCheckpoint worker;
        worker.settings = in.block();
        worker.scheme = in.fixed<402>();
        worker.rolling_seed = in.u32();
        worker.land_sha256 = in.fixed<32>();
        recording.worker = std::move(worker);
    }

    recording.launch_settings = in.block();

    if (in.u8() != 0) {
        recording.land = read_land(in);
    }

    for (auto* checkpoint : {&recording.before_finalize, &recording.before_tree}) {
        if (in.u8() != 0) {
            *checkpoint = read_checkpoint(in);
        }
    }

    recording.start_fingerprint = read_optional_u32(in);
    recording.start_checksum = read_optional_u32(in);
}

inline std::vector<std::uint8_t> encode(const Recording& recording) {
    Writer out;

    for (const std::uint8_t byte : MAGIC) {
        out.u8(byte);
    }

    out.u32(FORMAT_VERSION);
    write_setup(out, recording);
    out.block(recording.scheme);
    out.block(recording.setup_fields);

    for (const auto& glyph : recording.glyphs) {
        out.u8(glyph.has_value() ? 1 : 0);

        if (glyph) {
            out.s32(glyph->speed);
            out.s32(glyph->wraps);
            out.s32(glyph->divisor);
        }
    }

    for (const auto& shape : recording.shapes) {
        write_shape(out, shape);
    }

    for (const auto& shape : recording.landscape_cuts) {
        write_shape(out, shape);
    }

    write_images(out, recording.target_images);
    write_images(out, recording.arrow_images);

    for (const WeaponDef& weapon : recording.weapons) {
        out.block(std::bit_cast<std::array<std::uint8_t, sizeof(WeaponDef)>>(weapon));
    }

    write_snapshot(out, recording.initial);
    out.u32(static_cast<std::uint32_t>(recording.digest_names.size()));

    for (const std::string& name : recording.digest_names) {
        out.text(name);
    }

    out.u32(static_cast<std::uint32_t>(recording.steps.size()));

    for (const Step& step : recording.steps) {
        out.u8(step.before.has_value() ? 1 : 0);

        if (step.before) {
            write_snapshot(out, *step.before);
        }

        out.u32(static_cast<std::uint32_t>(step.commands.size()));

        for (const Command& command : step.commands) {
            out.s32(static_cast<std::int32_t>(command.id));
            out.s32(command.size);
            out.u32(static_cast<std::uint32_t>(command.payload.size()));

            for (const std::int32_t word : command.payload) {
                out.s32(word);
            }
        }

        out.u8(input_flags(step.input));
        out.s32(step.input.display_ticks);
        out.u64(step.hashed);
        out.u64(step.unhashed);
        out.u64(step.landscape);
        out.u64(step.transient);
        out.u8(step.sync.has_value() ? 1 : 0);

        if (step.sync.has_value()) {
            const SyncPoint& sync = step.sync.value();
            out.u32(sync.frame);
            out.u32(sync.hash);
        }

        out.u8(step.screen.has_value() ? 1 : 0);

        if (step.screen.has_value()) {
            const ScreenModes& screen = step.screen.value();
            out.s32(screen.detail);
            out.s32(screen.tags_left_off);
            out.s32(screen.see_through);
            out.s32(screen.precise_clocks);
        }
    }

    return out.take();
}

inline std::optional<Recording> decode(std::span<const std::uint8_t> bytes) {
    Reader in(bytes);

    for (const std::uint8_t byte : MAGIC) {
        if (in.u8() != byte) {
            return std::nullopt;
        }
    }

    const std::uint32_t version = in.u32();
    if (version < OLDEST_FORMAT_VERSION || version > FORMAT_VERSION) {
        return std::nullopt;
    }

    Recording recording;

    if (version >= 4) {
        read_setup(in, recording);
    }

    recording.scheme = in.block();
    recording.setup_fields = in.block();

    for (auto& glyph : recording.glyphs) {
        if (in.u8() == 0) {
            continue;
        }

        GlyphTiming timing;
        timing.speed = in.s32();
        timing.wraps = in.s32();
        timing.divisor = in.s32();
        glyph = timing;
    }

    for (auto& shape : recording.shapes) {
        shape = read_shape(in);
    }

    if (version >= 5) {
        for (auto& shape : recording.landscape_cuts) {
            shape = read_shape(in);
        }
    }

    if (version >= 6 && !(read_images(in, recording.target_images) && read_images(in, recording.arrow_images))) {
        return std::nullopt;
    }

    for (WeaponDef& weapon : recording.weapons) {
        const std::vector<std::uint8_t> raw = in.block();
        if (raw.size() != sizeof(WeaponDef)) {
            return std::nullopt;
        }

        std::memcpy(&weapon, raw.data(), sizeof(WeaponDef));
    }

    recording.initial = read_snapshot(in, version);
    const std::uint32_t names = in.u32();
    for (std::uint32_t index = 0; index < names && !in.failed(); ++index) {
        recording.digest_names.push_back(in.text());
    }

    const std::uint32_t steps = in.u32();
    for (std::uint32_t index = 0; index < steps && !in.failed(); ++index) {
        Step step;

        if (in.u8() != 0) {
            step.before = read_snapshot(in, version);
        }

        const std::uint32_t commands = in.u32();
        for (std::uint32_t command_index = 0; command_index < commands && !in.failed(); ++command_index) {
            Command command;
            command.id = static_cast<MessageId>(in.s32());
            command.size = in.s32();
            // The replay log takes the size and the words on trust
            // (log_command), so a file past the payload's is refused.
            if (command.size < 0 || command.size > PAYLOAD_SIZE) {
                in.fail();
            }

            const std::uint32_t words = in.u32();
            if (words > static_cast<std::uint32_t>(PAYLOAD_SIZE) / sizeof(std::int32_t)) {
                in.fail();
            }

            for (std::uint32_t word = 0; word < words && !in.failed(); ++word) {
                command.payload.push_back(in.s32());
            }

            step.commands.push_back(std::move(command));
        }

        step.input = input_of(in.u8());

        if (version >= 7) {
            step.input.display_ticks = in.s32();
        }

        step.hashed = in.u64();
        step.unhashed = in.u64();
        step.landscape = in.u64();
        step.transient = in.u64();

        if (version >= 4 && in.u8() != 0) {
            const std::uint32_t frame = in.u32();
            step.sync = SyncPoint{.frame = frame, .hash = in.u32()};
        }

        if (version >= 8 && in.u8() != 0) {
            ScreenModes screen;
            screen.detail = in.s32();
            screen.tags_left_off = in.s32();
            screen.see_through = in.s32();
            screen.precise_clocks = in.s32();
            step.screen = screen;
        }

        recording.steps.push_back(std::move(step));
    }

    if (in.failed() || !in.at_end()) {
        return std::nullopt;
    }

    return recording;
}

// The placement generator a format-3 snapshot leaves out: its value before
// the first step, in the recording's setup fields.
inline math::Lcg placement_random_of(const Recording& recording) {
    return math::Lcg(setup_fields_of(recording.setup_fields).placement_random);
}

// The match state of a snapshot, with the recording's settings and setup.
inline std::optional<MatchState> state_of(const Recording& recording, const Snapshot& snapshot) {
    if (recording.scheme.size() < SCHEME_SIZE || recording.setup_fields.size() < sizeof(SetupFields)) {
        return std::nullopt;
    }

    const Settings settings = settings_from_scheme(recording.scheme);
    auto state = read_state(snapshot.image, settings);
    if (!state) {
        return std::nullopt;
    }

    read_setup_fields(state->setup, recording.setup_fields);
    state->setup.glyphs = recording.glyphs;
    state->setup.shapes = recording.shapes;
    state->setup.landscape_cuts = recording.landscape_cuts;
    state->setup.target_images = recording.target_images;
    state->setup.arrow_images = recording.arrow_images;
    state->setup.weapons = recording.weapons;
    state->landscape = snapshot.landscape;
    state->spawn_keys = snapshot.spawn_keys;
    TransientImage image = transient_of(*state);
    image.teams.resize(snapshot.team_count);

    if (!assign(image, snapshot.values).empty()) {
        return std::nullopt;
    }

    const bool names_placement_random =
        std::ranges::any_of(snapshot.values, [](const NamedValue& value) { return value.first == "placement random"; });
    if (!names_placement_random) {
        image.fields.placement_random = placement_random_of(recording);
    }

    // Recordings made before the recorder read the cursor: where the match's
    // start puts it, the map's middle.
    const bool names_cursor =
        std::ranges::any_of(snapshot.values, [](const NamedValue& value) { return value.first == "cursor x"; });
    if (!names_cursor) {
        const auto middle = [](std::int32_t pixels) {
            return math::Fixed::from_raw(static_cast<std::int32_t>(static_cast<std::uint32_t>(pixels) << 16U) / 2);
        };
        image.fields.cursor = {.x = middle(state->setup.map_width), .y = middle(state->setup.map_height)};
    }

    image.cache_entity = snapshot.cache_entity;
    image.overlaps = snapshot.overlaps;
    apply_transient(*state, image);
    return std::move(*state);
}

// The match state the recording starts from.
inline std::optional<MatchState> starting_state(const Recording& recording) {
    return state_of(recording, recording.initial);
}

}  // namespace wh::sim::recording
