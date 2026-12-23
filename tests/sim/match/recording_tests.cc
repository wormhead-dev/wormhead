// SPDX-License-Identifier: GPL-3.0-or-later
// The recorded matches' format (wh/sim/recording/recording.hh): format 4 with
// the match setup's checkpoints encodes and decodes to itself, every
// truncation of it is refused, and a format-3 file (the recordings'
// format before the match setup's captures) still decodes, with them empty.
// The cases that read a whole match read one the test records itself.
#include <wh/sim/recording/recording.hh>
#include <wh/sim/state/setup_fields.hh>

#include <support/datasets.hh>
#include <support/own_recording.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace wh::sim;

namespace {

std::vector<std::uint8_t> file_bytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> bytes;
    std::transform(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>(), std::back_inserter(bytes),
                   [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

// The dataset's recording of `match`.
std::vector<std::uint8_t> dataset_file(const std::string& match) {
    return file_bytes(wh::testing::recordings() / (match + ".wasim"));
}

// Long enough for the first turn's keys and its sync point.
constexpr std::size_t OWN_FRAMES = 700;

// A match the test sets up and records, written in the current format and
// read back.
recording::Recording own_match() {
    static const recording::Recording RECORDED = [] {
        const wh::testing::SyntheticMatch set_up;
        const recording::Recording played =
            wh::testing::recorded_turns(set_up.built->state, set_up.built->settings, set_up.start_checksum, OWN_FRAMES);
        auto decoded = recording::decode(recording::encode(played));
        REQUIRE(decoded.has_value());
        return std::move(decoded).value();
    }();
    return RECORDED;
}

Landscape small_landscape(std::uint8_t fill) {
    Landscape landscape;
    landscape.mask = {.width = 8, .height = 2, .stride = 4, .rows = std::vector<std::uint8_t>(8, fill)};
    landscape.clip_left = 1;
    landscape.clip_top = -2;
    landscape.clip_right = 3;
    landscape.clip_bottom = 4;
    landscape.indestructible = true;
    return landscape;
}

recording::Snapshot small_snapshot(std::uint8_t fill) {
    recording::Snapshot snapshot;
    snapshot.image = {.hashed = {1, 2, 3, fill}, .unhashed = {fill}, .simultaneous_turns = std::nullopt};
    snapshot.values = {{"crate count", 3}, {"placement random", -7}};
    snapshot.cache_entity = 2;
    snapshot.overlaps = {0, 1, 2};
    snapshot.team_count = 2;
    snapshot.landscape = small_landscape(fill);
    snapshot.spawn_keys.entries = {{.key = 0x00640032, .weight = 9}};
    return snapshot;
}

recording::Checkpoint small_checkpoint(std::uint8_t fill, bool with_landscape) {
    recording::Checkpoint checkpoint;
    checkpoint.regions = {{.name = std::string(recording::regions::FRAME_BLOCK), .bytes = {fill, 2}},
                          {.name = std::string(recording::regions::WEAPON_TABLE), .bytes = {}}};
    checkpoint.values = {{"handles", -1}, {"turn", 0x100000000}};

    if (with_landscape) {
        checkpoint.landscape = small_landscape(fill);
    }

    checkpoint.spawn_keys.entries = {{.key = 1, .weight = 2}, {.key = 3, .weight = -4}};
    return checkpoint;
}

// A recording with every format-4 field set, small enough to truncate at
// many places.
recording::Recording full_recording() {
    recording::Recording match;
    match.origin.name = "files-file-3309.WAgame";
    match.origin.sha256[0] = 0xAB;
    match.origin.sha256[31] = 0xCD;
    match.host = {
        .rubberworm_emulation = 0x0102030405060708, .px_bug_emulation = -3, .from_wormnet = true, .has_display = false};
    match.replay = recording::ReplaySource{.header_chunk = {9, 8, 7}, .container_format = 20, .map_block = {1}};
    recording::WorkerCheckpoint worker;
    worker.settings = std::vector<std::uint8_t>(16, 5);
    worker.scheme[401] = 6;
    worker.rolling_seed = 0x9B603D62;
    worker.land_sha256[3] = 7;
    match.worker = worker;
    // The blocks are short here: the codec does not check their sizes.
    match.launch_settings = std::vector<std::uint8_t>(16, 0x11);
    setup::LandFacts land;
    land.width = 1920;
    land.height = 696;
    land.border = 1;
    land.water_bottom_percent = 15;
    land.spawn_points = {{.x = 10, .y = -20}, {.x = 30, .y = 40}};
    land.collision = small_landscape(0x55).mask;
    match.land = land;
    match.before_finalize = small_checkpoint(0x21, true);
    match.before_tree = small_checkpoint(0x22, false);
    match.start_fingerprint = 0x12345678u;
    match.start_checksum = 0x12345678u;
    match.scheme = std::vector<std::uint8_t>(16, 0x33);
    match.setup_fields = std::vector<std::uint8_t>(16, 0x44);
    match.glyphs[5] = GlyphTiming{.speed = 1, .wraps = 2, .divisor = 3};
    match.shapes[2] = CollisionShape{.landscape = false, .hot_x = 4, .hot_y = 5, .mask = small_landscape(1).mask};
    match.landscape_cuts[3] =
        CollisionShape{.landscape = true, .hot_x = 6, .hot_y = 7, .mask = small_landscape(2).mask};
    match.target_images[4] = small_landscape(3).mask;
    match.arrow_images[31] = small_landscape(4).mask;
    match.weapons[3].name = 0x1234;
    match.initial = small_snapshot(0x66);
    // "cursor x" is a name nothing else in the file carries.
    match.digest_names = {"cursor x", "crate count"};
    recording::Step quiet;
    quiet.commands = {Command{.id = MessageId::FRAME, .payload = {0x5EED5EED, 7}, .size = 8},
                      Command{.id = MessageId::FRAME}};
    quiet.input = LocalInput{.team_replay_key = true,
                             .manager_replay_key = false,
                             .skip_key = true,
                             .queue_drained = false,
                             .display_ticks = 3,
                             .engine_frame_held = true};
    quiet.hashed = 1;
    quiet.unhashed = 2;
    quiet.landscape = 3;
    quiet.transient = 4;
    recording::Step synced = quiet;
    synced.before = small_snapshot(0x77);
    synced.input.manager_replay_key = true;
    synced.sync = recording::SyncPoint{.frame = 50, .hash = 0xCAFEF00D};
    synced.screen = recording::ScreenModes{.detail = 3, .tags_left_off = 2, .see_through = 1, .precise_clocks = 0};
    match.steps = {quiet, synced};
    return match;
}

}  // namespace

TEST_CASE("a recording with every format-4 field set decodes to itself", "[recording]") {
    const recording::Recording match = full_recording();
    const std::vector<std::uint8_t> bytes = recording::encode(match);
    const auto decoded = recording::decode(bytes);
    REQUIRE(decoded.has_value());
    CHECK(decoded.value() == match);
    CHECK(recording::encode(decoded.value()) == bytes);
}

TEST_CASE("a recording without the setup's checkpoints decodes to itself too", "[recording]") {
    recording::Recording match = full_recording();
    match.replay.reset();
    match.worker.reset();
    match.land.reset();
    match.before_finalize.reset();
    match.before_tree.reset();
    match.start_fingerprint.reset();
    match.start_checksum.reset();
    match.steps[1].sync.reset();
    const auto decoded = recording::decode(recording::encode(match));
    REQUIRE(decoded.has_value());
    CHECK(decoded.value() == match);
}

TEST_CASE("every truncation of a format-4 recording is refused", "[recording]") {
    const std::vector<std::uint8_t> bytes = recording::encode(full_recording());
    // Every length through the setup's fields, the glyphs and the shapes, then a
    // sample of the rest (each decode reads the whole file).
    constexpr std::size_t DENSE = 4096;

    for (std::size_t length = 0; length < bytes.size(); length += length < DENSE ? 1 : 61) {
        INFO(length);
        CHECK_FALSE(recording::decode(std::span(bytes).first(length)).has_value());
    }

    // Every length inside the last step.
    for (std::size_t length = bytes.size() - 64; length < bytes.size(); ++length) {
        CHECK_FALSE(recording::decode(std::span(bytes).first(length)).has_value());
    }

    std::vector<std::uint8_t> longer = bytes;
    longer.push_back(0);
    CHECK_FALSE(recording::decode(longer).has_value());
}

TEST_CASE("a mask whose rows do not hold its size is refused", "[recording]") {
    // The small landscape: 8 pixels wide, 2 rows of 4 bytes.
    for (const auto& [width, height, stride] :
         {std::tuple{-1, 2, 4U}, std::tuple{8, -1, 4U}, std::tuple{33, 2, 4U}, std::tuple{8, 3, 4U}}) {
        recording::Recording match = full_recording();
        CollisionMask& mask = match.target_images[4].value();
        mask.width = width;
        mask.height = height;
        mask.stride = stride;
        INFO(width << " x " << height << ", stride " << stride);
        CHECK_FALSE(recording::decode(recording::encode(match)).has_value());
    }
}

TEST_CASE("a command whose size or word count is past the payload's is refused", "[recording]") {
    for (const auto& [size, words] : {std::pair{-1, 2}, std::pair{0x409, 2}, std::pair{8, 0x103}}) {
        recording::Recording match = full_recording();
        Command& command = match.steps[0].commands[0];
        command.size = size;
        command.payload.assign(static_cast<std::size_t>(words), 1);
        INFO(size << " bytes, " << words << " words");
        CHECK_FALSE(recording::decode(recording::encode(match)).has_value());
    }

    // The payload's own size and every one of its words are read.
    recording::Recording match = full_recording();
    match.steps[0].commands[0].size = 0x408;
    match.steps[0].commands[0].payload.assign(0x102, 1);
    CHECK(recording::decode(recording::encode(match)).has_value());
}

TEST_CASE("a recording cut inside a list's first entry is refused", "[recording]") {
    // The digest names, and a step's commands with the first one's words:
    // the cut leaves the rest of each list unread.
    const std::vector<std::uint8_t> bytes = recording::encode(full_recording());
    const std::array<std::uint8_t, 8> name = {'c', 'u', 'r', 's', 'o', 'r', ' ', 'x'};
    const std::array<std::uint8_t, 4> word = {0xED, 0x5E, 0xED, 0x5E};

    for (const std::span<const std::uint8_t> marker :
         {std::span<const std::uint8_t>(name), std::span<const std::uint8_t>(word)}) {
        const auto found = std::ranges::search(bytes, marker);
        REQUIRE_FALSE(found.empty());
        const auto start = static_cast<std::size_t>(std::distance(bytes.begin(), found.begin()));
        for (std::size_t length = start; length < start + marker.size(); ++length) {
            INFO(length);
            CHECK_FALSE(recording::decode(std::span(bytes).first(length)).has_value());
        }
    }
}

TEST_CASE("only formats 3 to 8 are read", "[recording]") {
    std::vector<std::uint8_t> bytes = recording::encode(full_recording());

    for (const std::uint8_t version : {std::uint8_t{2}, std::uint8_t{9}}) {
        bytes[recording::MAGIC.size()] = version;
        CHECK_FALSE(recording::decode(bytes).has_value());
    }

    bytes[0] = 'X';
    CHECK_FALSE(recording::decode(bytes).has_value());
}

namespace {

void write_snapshot_3(recording::Writer& out, const recording::Snapshot& snapshot) {
    out.block(snapshot.image.hashed);
    out.block(snapshot.image.unhashed);
    recording::write_values(out, snapshot.values);
    out.s32(snapshot.cache_entity);
    out.block(snapshot.overlaps);
    out.u32(snapshot.team_count);
    recording::write_landscape(out, snapshot.landscape);
}

// `match` in format 3, as recordings were written before format 4: no
// setup's fields, no spawn keys in the snapshots and no sync points.
std::vector<std::uint8_t> encode_format_3(const recording::Recording& match) {
    recording::Writer out;
    out.fixed(recording::MAGIC);
    out.u32(3);
    out.block(match.scheme);
    out.block(match.setup_fields);

    for (const auto& glyph : match.glyphs) {
        out.u8(glyph.has_value() ? 1 : 0);

        if (glyph) {
            out.s32(glyph->speed);
            out.s32(glyph->wraps);
            out.s32(glyph->divisor);
        }
    }

    for (const auto& shape : match.shapes) {
        out.u8(shape.has_value() ? 1 : 0);

        if (shape) {
            out.u8(shape->landscape ? 1 : 0);
            out.s32(shape->hot_x);
            out.s32(shape->hot_y);
            recording::write_mask(out, shape->mask);
        }
    }

    for (const WeaponDef& weapon : match.weapons) {
        out.block(std::bit_cast<std::array<std::uint8_t, sizeof(WeaponDef)>>(weapon));
    }

    write_snapshot_3(out, match.initial);
    out.u32(static_cast<std::uint32_t>(match.digest_names.size()));

    for (const std::string& name : match.digest_names) {
        out.text(name);
    }

    out.u32(static_cast<std::uint32_t>(match.steps.size()));

    for (const recording::Step& step : match.steps) {
        out.u8(step.before.has_value() ? 1 : 0);

        if (step.before) {
            write_snapshot_3(out, *step.before);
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

        out.u8(recording::input_flags(step.input));
        out.u64(step.hashed);
        out.u64(step.unhashed);
        out.u64(step.landscape);
        out.u64(step.transient);
    }

    return out.take();
}

// The test's own match as a format-3 file has it: without the fields
// format 3 did not have, its steps' display ticks among them, and with the placement generator left out of the
// snapshot's values (format 3 did not name it).
recording::Recording own_as_format_3() {
    recording::Recording slope = own_match();
    slope.origin = {};
    slope.host = {};
    slope.replay.reset();
    slope.worker.reset();
    slope.launch_settings.clear();
    slope.land.reset();
    slope.before_finalize.reset();
    slope.before_tree.reset();
    slope.start_fingerprint.reset();
    slope.start_checksum.reset();
    slope.landscape_cuts = {};
    slope.target_images = ImageMasks(TARGET_IMAGE_COUNT);
    slope.arrow_images = ImageMasks(ARROW_IMAGE_COUNT);
    slope.initial.spawn_keys = {};
    std::erase_if(slope.initial.values, [](const NamedValue& value) { return value.first == "placement random"; });
    std::erase(slope.digest_names, "placement random");

    for (recording::Step& step : slope.steps) {
        step.sync.reset();
        // Format 3 kept no display ticks.
        step.input.display_ticks = 0;

        if (step.before) {
            step.before->spawn_keys = {};
        }
    }

    return slope;
}

}  // namespace

TEST_CASE("a format-3 recording decodes with the setup's fields empty", "[recording]") {
    const recording::Recording expected = own_as_format_3();
    const auto match = recording::decode(encode_format_3(expected));
    REQUIRE(match.has_value());
    const recording::Recording& slope = match.value();
    CHECK(slope == expected);
    CHECK(slope.origin == recording::RecordingOrigin{});
    CHECK(slope.host == setup::HostSwitches{});
    CHECK_FALSE(slope.replay.has_value());
    CHECK_FALSE(slope.worker.has_value());
    CHECK(slope.launch_settings.empty());
    CHECK_FALSE(slope.land.has_value());
    CHECK_FALSE(slope.before_finalize.has_value());
    CHECK_FALSE(slope.before_tree.has_value());
    CHECK_FALSE(slope.start_fingerprint.has_value());
    CHECK_FALSE(slope.start_checksum.has_value());
    CHECK(slope.initial.spawn_keys == SpawnKeys{});
    REQUIRE_FALSE(slope.steps.empty());
    CHECK(std::ranges::none_of(slope.steps, [](const recording::Step& step) { return step.sync.has_value(); }));
    CHECK(slope.scheme.size() == SCHEME_SIZE);

    // Written again it is the current format, and reads back the same.
    const std::vector<std::uint8_t> rewritten = recording::encode(slope);
    CHECK(rewritten[recording::MAGIC.size()] == recording::FORMAT_VERSION);
    const auto again = recording::decode(rewritten);
    REQUIRE(again.has_value());
    CHECK(again.value() == slope);

    // Truncated, it is refused.
    const std::vector<std::uint8_t> bytes = encode_format_3(expected);
    CHECK_FALSE(recording::decode(std::span(bytes).first(bytes.size() - 1)).has_value());
}

TEST_CASE("a recording before format 8 has no screen modes", "[recording]") {
    // The dataset's slope is format 7: its steps leave the modes to the
    // reader, which starts them as WA.exe does.
    const std::vector<std::uint8_t> bytes = dataset_file("slope");
    REQUIRE(bytes.size() > recording::MAGIC.size());
    CHECK(bytes[recording::MAGIC.size()] == 7);
    const auto slope = recording::decode(bytes);
    REQUIRE(slope.has_value());
    REQUIRE_FALSE(slope.value().steps.empty());
    CHECK(
        std::ranges::none_of(slope.value().steps, [](const recording::Step& step) { return step.screen.has_value(); }));
}

TEST_CASE("the target and arrow images reach the match the recording starts", "[recording]") {
    recording::Recording slope = own_match();
    slope.target_images[4] = small_landscape(3).mask;
    slope.arrow_images[7] = small_landscape(5).mask;
    const auto again = recording::decode(recording::encode(slope));
    REQUIRE(again.has_value());
    const auto state = recording::starting_state(again.value());
    REQUIRE(state.has_value());
    CHECK(state.value().setup.target_images == slope.target_images);
    CHECK(state.value().setup.arrow_images == slope.arrow_images);

    // Any other count of either is refused.
    recording::Recording fewer_arrows = slope;
    fewer_arrows.arrow_images.pop_back();
    CHECK_FALSE(recording::decode(recording::encode(fewer_arrows)).has_value());
    slope.target_images.pop_back();
    CHECK_FALSE(recording::decode(recording::encode(slope)).has_value());
}

TEST_CASE("a format-3 snapshot takes the placement generator from the setup's fields", "[recording]") {
    const auto match = recording::decode(encode_format_3(own_as_format_3()));
    REQUIRE(match.has_value());
    const recording::Recording& slope = match.value();
    CHECK(std::ranges::none_of(slope.initial.values,
                               [](const NamedValue& value) { return value.first == "placement random"; }));
    const auto state = recording::starting_state(slope);
    REQUIRE(state.has_value());
    CHECK(state.value().transient.placement_random == recording::placement_random_of(slope));
    // Read by hand, little-endian, from the layout's place for it: this checks
    // that place, which placement_random_of reads by name.
    std::uint32_t expected = 0;

    for (std::size_t index = 0; index < 4; ++index) {
        const std::size_t at = offsetof(SetupFields, placement_random) + index;
        expected |= static_cast<std::uint32_t>(slope.setup_fields[at]) << (8 * index);
    }

    CHECK(state.value().transient.placement_random.state() == expected);
    CHECK(state.value().spawn_keys == SpawnKeys{});

    // A snapshot that names it keeps its own value, and its spawn keys.
    recording::Snapshot named = slope.initial;
    named.values.emplace_back("placement random", 0x1234);
    named.spawn_keys.entries = {{.key = 5, .weight = 6}};
    const auto taken = recording::state_of(slope, named);
    REQUIRE(taken.has_value());
    CHECK(taken.value().transient.placement_random == wh::math::Lcg(0x1234));
    CHECK(taken.value().spawn_keys == named.spawn_keys);
}

TEST_CASE("the camera's set box is not judged; the rest of the transient state is", "[recording]") {
    CHECK_FALSE(recording::judged_transient("camera set box"));
    CHECK_FALSE(recording::judged_transient("camera set box used"));
    CHECK(recording::judged_transient("camera focus"));
    CHECK(recording::judged_transient("crate count"));
}

TEST_CASE("a snapshot the match cannot start from is refused", "[recording]") {
    const recording::Recording slope = own_match();
    REQUIRE(recording::state_of(slope, slope.initial).has_value());
    recording::Recording short_scheme = slope;
    short_scheme.scheme.pop_back();
    CHECK_FALSE(recording::state_of(short_scheme, slope.initial).has_value());
    recording::Recording short_fields = slope;
    short_fields.setup_fields.pop_back();
    CHECK_FALSE(recording::state_of(short_fields, slope.initial).has_value());
    recording::Snapshot no_image = slope.initial;
    no_image.image = {};
    CHECK_FALSE(recording::state_of(slope, no_image).has_value());
    recording::Snapshot unknown = slope.initial;
    unknown.values.emplace_back("no such value", 1);
    CHECK_FALSE(recording::state_of(slope, unknown).has_value());
}

TEST_CASE("a snapshot that names the cursor keeps it; one that does not starts it in the map's middle", "[recording]") {
    const recording::Recording slope = own_match();
    recording::Snapshot unnamed = slope.initial;
    std::erase_if(unnamed.values,
                  [](const NamedValue& value) { return value.first == "cursor x" || value.first == "cursor y"; });
    const auto middle = recording::state_of(slope, unnamed);
    REQUIRE(middle.has_value());
    CHECK(middle.value().transient.cursor.x.raw() == middle.value().setup.map_width * 0x8000);
    CHECK(middle.value().transient.cursor.y.raw() == middle.value().setup.map_height * 0x8000);
    recording::Snapshot named = unnamed;
    named.values.emplace_back("cursor x", 0x30000);
    named.values.emplace_back("cursor y", 0x50000);
    const auto kept = recording::state_of(slope, named);
    REQUIRE(kept.has_value());
    CHECK(kept.value().transient.cursor.x.raw() == 0x30000);
    CHECK(kept.value().transient.cursor.y.raw() == 0x50000);
}

TEST_CASE("a digest name the transient state lacks still moves the digest", "[recording]") {
    const auto state = recording::starting_state(own_match());
    REQUIRE(state.has_value());
    const TransientImage image = transient_of(state.value());
    const std::vector<std::string> known = {"crate count"};
    const std::vector<std::string> with_unknown = {"crate count", "no such value"};
    CHECK(recording::transient_digest(image, with_unknown) == recording::transient_digest(image, with_unknown));
    CHECK(recording::transient_digest(image, with_unknown) != recording::transient_digest(image, known));
}
