// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/state/state_stream.hh>

#include <match/object_random.hh>
#include <turn/immediate_shots.hh>

#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/checksum/sync_stream.hh>
#include <wh/sim/checksum/sync_stream_reader.hh>

#include <array>
#include <cassert>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace wh::sim {

namespace {

using Node = ObjectTree<Kind>::Node;

// The fixed bytes of the stream's framing.
constexpr std::uint8_t HEADER_MARKER = 1;  // between an object's two copies of its kind tag
constexpr std::uint8_t DATA_MARKER = 2;    // after an object's children
constexpr std::uint8_t ENTITY_MARKER = 3;  // before an entity's base block
constexpr std::uint8_t WORLD_MARKER = '!'; // after the team region, unaligned
constexpr std::uint8_t ANIMATION_TAG = 0x20;
constexpr std::uint8_t END_OF_CHILDREN = 0;

// Limits a stream from WA.exe never reaches; a stream past them is malformed.
constexpr std::size_t MAX_LIST_INDEX = 0x10000;
constexpr std::int32_t MAX_ARC_STEPS = 0x200 / 8;  // the arc buffer's size
constexpr int MAX_DEPTH = 8;                        // WA.exe's tree is four levels deep

// The registry keeps its first `capacity` entries: 1024 from logic version
// 60, 256 before.
std::size_t stream_handle_capacity(const Settings& settings) {
    return settings.rules().big_handle_registry() ? HANDLE_SLOTS : SMALL_REGISTRY_SLOTS;
}

std::vector<std::uint8_t> to_vector(std::span<const std::uint8_t> bytes) { return {bytes.begin(), bytes.end()}; }

// A run of dwords copied with one memcpy, as WA.exe copies an array.
void write_dwords(SyncStream& stream, std::span<const std::uint32_t> values) {
    std::vector<std::uint8_t> bytes;
    bytes.reserve(values.size() * 4);

    for (const std::uint32_t value : values) {
        for (std::size_t shift = 0; shift < 32; shift += 8) {
            bytes.push_back(static_cast<std::uint8_t>(value >> shift));
        }
    }

    stream.block(bytes);
}

void read_dwords(SyncStreamReader& reader, std::span<std::uint32_t> values) {
    const auto bytes = reader.block(values.size() * 4);
    for (std::size_t index = 0; index * 4 < bytes.size(); ++index) {
        std::uint32_t value = 0;

        for (std::size_t byte = 0; byte < 4; ++byte) {
            value |= static_cast<std::uint32_t>(bytes[index * 4 + byte]) << (8 * byte);
        }

        values[index] = value;
    }
}

// The parts of a block an older layout writes, by the logic version.

// A worm's: whole from 392, all but its last dword from 93, its last two
// from 52, three from 30, eight before.
std::span<const ByteRange> worm_block_parts(const Settings& settings) {
    static constexpr std::array WHOLE{ByteRange{0, sizeof(WormBlock)}};
    static constexpr std::array FROM_93{ByteRange{0, 0x244}};
    static constexpr std::array FROM_52{ByteRange{0, 0x240}};
    static constexpr std::array FROM_30{ByteRange{0, 0x23C}};
    static constexpr std::array BEFORE_30{ByteRange{0, 0x228}};
    const Rules rules = settings.rules();
    if (rules.whole_worm_block()) {
        return WHOLE;
    }

    if (rules.worm_block_all_but_one()) {
        return FROM_93;
    }

    if (rules.worm_block_all_but_two()) {
        return FROM_52;
    }

    return rules.worm_block_all_but_three() ? std::span<const ByteRange>(FROM_30)
                                            : std::span<const ByteRange>(BEFORE_30);
}

// A block an older layout writes without its last dword.
template <typename Block>
std::span<const ByteRange> whole_or_older(bool whole) {
    static constexpr std::array WHOLE{ByteRange{0, sizeof(Block)}};
    static constexpr std::array OLDER{ByteRange{0, sizeof(Block) - 4}};
    return whole ? std::span<const ByteRange>(WHOLE) : std::span<const ByteRange>(OLDER);
}

// A projectile's: whole from logic version 30, without its last two dwords
// (720 bytes) before.
std::span<const ByteRange> projectile_block_parts(const Settings& settings) {
    static constexpr std::array WHOLE{ByteRange{0, sizeof(ProjectileBlock)}};
    static constexpr std::array BEFORE_30{ByteRange{0, 0x2D0}};
    return settings.rules().whole_projectile_block() ? std::span<const ByteRange>(WHOLE)
                                                     : std::span<const ByteRange>(BEFORE_30);
}

// A mine's from 30, an oil drum's and a fire's from 41, a gas cloud's
// from 52: each without its last dword before.
std::span<const ByteRange> mine_block_parts(const Settings& settings) {
    return whole_or_older<MineBlock>(settings.rules().whole_mine_block());
}

std::span<const ByteRange> oil_drum_block_parts(const Settings& settings) {
    return whole_or_older<OilDrumBlock>(settings.rules().whole_oil_drum_block());
}

std::span<const ByteRange> fire_block_parts(const Settings& settings) {
    return whole_or_older<FireBlock>(settings.rules().whole_fire_block());
}

std::span<const ByteRange> gas_cloud_block_parts(const Settings& settings) {
    return whole_or_older<GasCloudBlock>(settings.rules().whole_gas_cloud_block());
}

// The random block: whole from 101; before, without the dword at.
std::span<const ByteRange> random_block_parts(const Settings& settings) {
    static constexpr std::array WHOLE{ByteRange{0, sizeof(RandomBlock)}};
    static constexpr std::array OLD{ByteRange{0, 0xFD8}, ByteRange{0xFDC, 0x40}};
    return settings.rules().whole_random_and_frame_blocks() ? std::span<const ByteRange>(WHOLE)
                                                            : std::span<const ByteRange>(OLD);
}

// The manager's frame block: whole from 101; before, without the dword at.
std::span<const ByteRange> manager_frame_parts(const Settings& settings) {
    static constexpr std::array WHOLE{ByteRange{0, sizeof(ManagerFrameBlock)}};
    static constexpr std::array OLD{ByteRange{0, 0x48}, ByteRange{0x4C, 0x14}};
    return settings.rules().whole_random_and_frame_blocks() ? std::span<const ByteRange>(WHOLE)
                                                            : std::span<const ByteRange>(OLD);
}

// A team's block: whole from 77; before, its first 0x50 bytes.
std::span<const ByteRange> team_block_parts(const Settings& settings) {
    static constexpr std::array WHOLE{ByteRange{0, sizeof(TeamBlock)}};
    static constexpr std::array OLD{ByteRange{0, 0x50}};
    return settings.rules().whole_team_block() ? std::span<const ByteRange>(WHOLE) : std::span<const ByteRange>(OLD);
}

// A crate's block: its first 0x14 bytes and its contents' first 0x154; from
// 80 the contents' other 0x240; from 41 the team that set it off.
std::span<const ByteRange> crate_block_parts(const Settings& settings) {
    static constexpr std::array WHOLE{ByteRange{0, sizeof(CrateBlock)}};
    static constexpr std::array FROM_41{ByteRange{0, 0x168}, ByteRange{0x3A8, 4}};
    static constexpr std::array BEFORE_41{ByteRange{0, 0x168}};
    const Rules rules = settings.rules();
    if (rules.whole_crate_block()) {
        return WHOLE;
    }

    return rules.crate_block_names_trigger_team() ? std::span<const ByteRange>(FROM_41)
                                                  : std::span<const ByteRange>(BEFORE_41);
}

// The weapon-drop flags after the team region.
bool has_weapon_drop_flags(const Settings& settings) {
    return settings.rules().weapon_drop_flags_streamed() && !settings.weapon_drop_flags_hidden;
}

// An entity's index in a world list as the stream holds it: -1 when absent.
std::uint32_t saved_index(const SlotList& list, ObjectId id) {
    const auto index = list.index_of(id);
    return index ? static_cast<std::uint32_t>(*index) : 0xFFFFFFFFu;
}

class Writer {
public:
    Writer(const MatchState& state, StateLayout* layout) : state_(state), layout_(layout) {}

    StateImage run() {
        write_match_data();
        hashed_.byte(WORLD_MARKER);
        object_ = "world";
        note(true, 4, sizeof(WorldWater), "world water");
        write_block(hashed_, state_.world.water);
        note(false, 4, sizeof(WorldSettling), "world settling");
        write_block(unhashed_, state_.world.settling);
        write_object(state_.objects.root());
        object_ = "match";

        if (state_.settings.rules().frame_time_scale_streamed()) {
            note(true, 4, 4, "frame-time scale");
            hashed_.dword(static_cast<std::uint32_t>(state_.frame_time_scale));
        }

        if (state_.tracked) {
            note(false, 4, TRACKED_PAIR_COUNT * 8, "tracked objects");

            for (const TrackedPair& pair : *state_.tracked) {
                unhashed_.word(pair.first_worm);
                unhashed_.word(pair.second_worm);
                unhashed_.dword(pair.value);
            }
        }

        return {.hashed = to_vector(hashed_.bytes()),
                .unhashed = to_vector(unhashed_.bytes()),
                .simultaneous_turns = state_.simultaneous_turns,
                .immediate_shots = snapshot_immediate_shots(state_),
                .round_gate = state_.round_gate,
                .scheduled_rises = state_.scheduled_rises,
                .object_random = snapshot_object_random(state_)};
    }

private:
    // Records where the next value of `size` bytes, aligned to `boundary`,
    // lands in its record.
    void note(bool hashed, std::size_t boundary, std::size_t size, std::string_view what) {
        if (layout_ == nullptr) {
            return;
        }

        const std::size_t at = ((hashed ? hashed_ : unhashed_).bytes().size() + boundary - 1) / boundary * boundary;
        layout_->push_back(
            {.offset = at, .size = size, .hashed = hashed, .what = std::string(what), .object = object_});
    }

    void write_match_data() {
        const MatchData& data = state_.data;
        object_ = "match";
        note(true, 4, sizeof(FrameBlock), "frame block");
        write_block(hashed_, data.frame);
        const std::size_t capacity = data.handles.capacity;
        assert(capacity <= HANDLE_SLOTS);
        note(true, 4, std::size_t{3} * 4 * capacity + 8, "handle registry");
        write_dwords(hashed_, std::span(data.handles.free_slots).first(capacity));
        hashed_.dword(data.handles.free_slot_count);
        write_dwords(hashed_, std::span(data.handles.slot_to_handle).first(capacity));
        hashed_.dword(data.handles.next_handle);
        write_dwords(hashed_, std::span(data.handles.handle_to_slot).first(capacity));
        note(true, 4, sizeof(RandomBlock), "random block");
        write_block_parts(hashed_, data.random, random_block_parts(state_.settings));
        note(true, 4, sizeof(TeamRegion), "team region");
        write_block(hashed_, data.teams);

        if (has_weapon_drop_flags(state_.settings)) {
            note(true, 4, sizeof(data.alliance_turns), "weapon drop flags");
            write_block(hashed_, data.alliance_turns);
        }
    }

    void write_object(ObjectId id) {
        const Node& node = state_.objects.at(id);
        std::visit([&](const auto& kind) { write_kind(node, kind); }, node.kind);
    }

    // The object's name in reports: its kind and, for teams and worms, which.
    static std::string name_of(const Manager&) { return "manager"; }

    static std::string name_of(const EventListener& listener) {
        return std::format("listener {:#x}", listener.keys.second);
    }

    static std::string name_of(const Team& team) { return std::format("team {}", team.block.team); }

    static std::string name_of(const Worm& worm) { return std::format("worm {}.{}", worm.block.team, worm.block.slot); }

    static std::string name_of(const LandscapeEntity&) { return "landscape"; }

    static std::string name_of(const Gravestone& gravestone) {
        return std::format("gravestone of team {}", gravestone.block.team);
    }

    static std::string name_of(const Decor&) { return "decor"; }

    static std::string name_of(const DragonBall& ball) {
        return std::format("Dragon Ball of team {}", ball.block.launch.team);
    }

    static std::string name_of(const AirStrike& strike) {
        return std::format("strike of team {}", strike.block.launch.team);
    }

    static std::string name_of(const GasCloud& cloud) { return std::format("gas cloud of team {}", cloud.block.team); }

    static std::string name_of(const Fire& fire) { return std::format("fire of team {}", fire.block.launch.team); }

    static std::string name_of(const Crate& crate) {
        return std::format("crate of kind {}", std::to_underlying(crate.block.contents.kind));
    }

    static std::string name_of(const Mine& mine) { return std::format("mine of team {}", mine.block.launch.team); }

    static std::string name_of(const OilDrum&) { return "oil drum"; }

    static std::string name_of(const StrikeWorm& worm) {
        return std::format("strike worm {}.{}", worm.block.team, worm.block.slot);
    }

    static std::string name_of(const TimedCharge& charge) {
        return std::format("timed charge of team {}", charge.block.launch.team);
    }

    static std::string name_of(const Arrow& arrow) { return std::format("arrow of team {}", arrow.block.launch.team); }

    static std::string name_of(const Projectile& projectile) {
        return std::format("projectile of team {}", projectile.block.launch.team);
    }

    // The object's header and its children's blocks.
    template <typename T>
    void write_header_and_children(const Node& node, const T& kind) {
        hashed_.byte(std::to_underlying(T::KIND_TAG));
        hashed_.byte(HEADER_MARKER);
        hashed_.byte(std::to_underlying(T::KIND_TAG));
        hashed_.byte(kind.keys.second);
        hashed_.byte(kind.keys.first);

        for (std::size_t index = 0; index < node.children.size(); ++index) {
            if (const ObjectId child = node.children[index]; child != NO_OBJECT) {
                write_object(child);
            }
        }

        hashed_.byte(END_OF_CHILDREN);
        object_ = name_of(kind);
    }

    // The object's writer.
    void write_entity_base(ObjectId id, const EntityBase& entity) {
        hashed_.byte(DATA_MARKER);
        hashed_.byte(ENTITY_MARKER);
        note(true, 4, sizeof(EntityBlock), "entity block");
        write_block(hashed_, entity.block);
        assert(std::to_underlying(entity.block.layer) < WORLD_LAYER_COUNT);
        note(true, 4, 8, "world list indices");
        hashed_.dword(saved_index(state_.world.layers[std::to_underlying(entity.block.layer)], id));
        hashed_.dword(saved_index(state_.world.entities, id));

        if (entity.block.projectile_physics != 0) {
            note(true, 4, entity.arc.size() * sizeof(ArcStep), "planned arc");
            assert(entity.arc.size() == static_cast<std::size_t>(entity.block.arc_steps));
            std::vector<std::uint8_t> bytes;

            for (const ArcStep& step : entity.arc) {
                const auto image = std::bit_cast<std::array<std::uint8_t, sizeof(ArcStep)>>(step);
                bytes.insert(bytes.end(), image.begin(), image.end());
            }

            hashed_.block(bytes);
        }
    }

    void write_kind(const Node& node, const Manager& manager) {
        write_header_and_children(node, manager);
        hashed_.byte(DATA_MARKER);
        hashed_.byte(std::to_underlying(KindTag::MANAGER_FRAME));
        note(true, 4, sizeof(ManagerFrameBlock), "manager frame block");
        write_block_parts(hashed_, manager.frame, manager_frame_parts(state_.settings));
        hashed_.byte(std::to_underlying(Manager::KIND_TAG));
        note(true, 4, sizeof(ManagerTurnBlock), "manager turn block");
        write_block(hashed_, manager.turn);
    }

    void write_kind(const Node& node, const EventListener& listener) {
        write_header_and_children(node, listener);
        hashed_.byte(DATA_MARKER);
        hashed_.byte(std::to_underlying(EventListener::KIND_TAG));
        note(true, 4, listener.passes.size(), "listener passes");
        write_block(hashed_, listener.passes);
    }

    void write_kind(const Node& node, const Team& team) {
        write_header_and_children(node, team);
        hashed_.byte(DATA_MARKER);
        hashed_.byte(std::to_underlying(Team::KIND_TAG));
        note(true, 4, sizeof(TeamBlock), "team block");
        write_block_parts(hashed_, team.block, team_block_parts(state_.settings));
        note(false, 4, sizeof(TeamUnhashed), "team unhashed");

        // Six separate dwords, in this order.
        for (const std::int32_t value : {team.unhashed.cursor_way, team.unhashed.target_handle, team.unhashed.mark_x,
                                         team.unhashed.mark_y, team.unhashed.marked, team.unhashed.mark_kept}) {
            unhashed_.dword(static_cast<std::uint32_t>(value));
        }
    }

    void write_kind(const Node& node, const Worm& worm) {
        write_header_and_children(node, worm);
        write_entity_base(node.id, worm.entity);
        hashed_.byte(std::to_underlying(Worm::KIND_TAG));
        note(true, 4, sizeof(WormBlock), "worm block");
        write_block_parts(hashed_, worm.block, worm_block_parts(state_.settings));
        hashed_.byte(ANIMATION_TAG);
        note(true, 4, sizeof(AnimationBlock), "worm animation");
        write_block(hashed_, worm.animation);
        note(false, 4, sizeof(WormUnhashed), "worm unhashed");
        write_block(unhashed_, worm.unhashed);
    }

    void write_kind(const Node& node, const LandscapeEntity& landscape) {
        write_header_and_children(node, landscape);
        write_entity_base(node.id, landscape.entity);
        hashed_.byte(std::to_underlying(LandscapeEntity::KIND_TAG));
        note(true, 4, sizeof(LandscapeBlock), "landscape block");
        write_block(hashed_, landscape.block);
    }

    void write_kind(const Node& node, const Gravestone& gravestone) {
        write_header_and_children(node, gravestone);
        write_entity_base(node.id, gravestone.entity);
        hashed_.byte(std::to_underlying(Gravestone::KIND_TAG));
        note(true, 4, sizeof(GravestoneBlock), "gravestone block");
        write_block(hashed_, gravestone.block);
    }

    void write_kind(const Node& node, const Projectile& projectile) {
        write_header_and_children(node, projectile);
        write_entity_base(node.id, projectile.entity);
        hashed_.byte(std::to_underlying(Projectile::KIND_TAG));
        note(true, 4, sizeof(ProjectileBlock), "projectile block");
        write_block_parts(hashed_, projectile.block, projectile_block_parts(state_.settings));
    }

    // The object's serializer: its first 0x14 bytes, the contents'
    // first 0x154, from logic version 80 their other 0x240, from 41 the
    // team that set it off.
    void write_kind(const Node& node, const Crate& crate) {
        write_header_and_children(node, crate);
        write_entity_base(node.id, crate.entity);
        hashed_.byte(std::to_underlying(Crate::KIND_TAG));
        note(true, 4, sizeof(CrateBlock), "crate block");
        write_block_parts(hashed_, crate.block, crate_block_parts(state_.settings));
    }

    // The object's serializer: 0x98 bytes from logic version 30, 0x94
    // before.
    void write_kind(const Node& node, const Mine& mine) {
        write_header_and_children(node, mine);
        write_entity_base(node.id, mine.entity);
        hashed_.byte(std::to_underlying(Mine::KIND_TAG));
        note(true, 4, sizeof(MineBlock), "mine block");
        write_block_parts(hashed_, mine.block, mine_block_parts(state_.settings));
    }

    // The strike worm's serializer: 0x54 bytes, then its body's animation as
    // the worm's. WA.exe's reader has no case for its tag, so neither has
    // this one's.
    void write_kind(const Node& node, const StrikeWorm& worm) {
        write_header_and_children(node, worm);
        write_entity_base(node.id, worm.entity);
        hashed_.byte(std::to_underlying(StrikeWorm::KIND_TAG));
        note(true, 4, sizeof(StrikeWormBlock), "strike worm block");
        write_block(hashed_, worm.block);
        hashed_.byte(ANIMATION_TAG);
        note(true, 4, sizeof(AnimationBlock), "strike worm animation");
        write_block(hashed_, worm.animation);
    }

    // The timed charge's serializer: 0x60 bytes from logic version -1 (always).
    void write_kind(const Node& node, const TimedCharge& charge) {
        write_header_and_children(node, charge);
        write_entity_base(node.id, charge.entity);
        hashed_.byte(std::to_underlying(TimedCharge::KIND_TAG));
        note(true, 4, sizeof(TimedChargeBlock), "timed charge block");
        write_block(hashed_, charge.block);
    }

    // The object's serializer: 0x18 bytes from logic version 41, 0x14
    // before.
    void write_kind(const Node& node, const OilDrum& drum) {
        write_header_and_children(node, drum);
        write_entity_base(node.id, drum.entity);
        hashed_.byte(std::to_underlying(OilDrum::KIND_TAG));
        note(true, 4, sizeof(OilDrumBlock), "oil drum block");
        write_block_parts(hashed_, drum.block, oil_drum_block_parts(state_.settings));
    }

    // The object's serializer: 0x4C bytes.
    void write_kind(const Node& node, const Arrow& arrow) {
        write_header_and_children(node, arrow);
        write_entity_base(node.id, arrow.entity);
        hashed_.byte(std::to_underlying(Arrow::KIND_TAG));
        note(true, 4, sizeof(ArrowBlock), "arrow block");
        write_block(hashed_, arrow.block);
    }

    // A fire's serializer: 0x78 bytes from logic version 41, 0x74 before.
    void write_kind(const Node& node, const Fire& fire) {
        write_header_and_children(node, fire);
        hashed_.byte(DATA_MARKER);
        hashed_.byte(std::to_underlying(Fire::KIND_TAG));
        note(true, 4, sizeof(FireBlock), "fire block");
        write_block_parts(hashed_, fire.block, fire_block_parts(state_.settings));
    }

    // The scatter effect's serializer: 0x38 bytes from logic version 52, 0x34
    // before.
    void write_kind(const Node& node, const GasCloud& cloud) {
        write_header_and_children(node, cloud);
        hashed_.byte(DATA_MARKER);
        hashed_.byte(std::to_underlying(GasCloud::KIND_TAG));
        note(true, 4, sizeof(GasCloudBlock), "gas cloud block");
        write_block_parts(hashed_, cloud.block, gas_cloud_block_parts(state_.settings));
    }

    // The cluster drop's serializer: 0x1D4 bytes from logic version
    // -1.
    void write_kind(const Node& node, const AirStrike& strike) {
        write_header_and_children(node, strike);
        hashed_.byte(DATA_MARKER);
        hashed_.byte(std::to_underlying(AirStrike::KIND_TAG));
        note(true, 4, sizeof(AirStrikeBlock), "strike block");
        write_block(hashed_, strike.block);
    }

    // The Dragon Ball's serializer: 0x54 bytes from logic version
    // -1.
    void write_kind(const Node& node, const DragonBall& ball) {
        write_header_and_children(node, ball);
        hashed_.byte(DATA_MARKER);
        hashed_.byte(std::to_underlying(DragonBall::KIND_TAG));
        note(true, 4, sizeof(DragonBallBlock), "Dragon Ball block");
        write_block(hashed_, ball.block);
    }

    void write_kind(const Node& node, const Decor& decor) {
        write_header_and_children(node, decor);
        hashed_.byte(DATA_MARKER);
        hashed_.byte(std::to_underlying(Decor::KIND_TAG));
        note(true, 4, sizeof(DecorBlock), "decor block");
        write_block(hashed_, decor.block);
    }

    const MatchState& state_;
    StateLayout* layout_;
    std::string object_;
    SyncStream hashed_;
    SyncStream unhashed_;
};

class Reader {
public:
    Reader(const StateImage& image, const Settings& settings) : hashed_(image.hashed), unhashed_(image.unhashed) {
        state_.settings = settings;
        state_.immediate_shots = image.immediate_shots;
        state_.round_gate = image.round_gate;
        state_.scheduled_rises = image.scheduled_rises;
        object_random_ = image.object_random;
    }

    std::expected<MatchState, StateLoadError> run() {
        if (!state_.settings.rules().current_stream_layouts()) {
            return std::unexpected(StateLoadError{.error = StateError::UNSUPPORTED_VERSION});
        }

        read_match_data();
        expect(WORLD_MARKER);
        state_.world.water = read_block<WorldWater>(hashed_);
        state_.world.settling = read_block<WorldSettling>(unhashed_);

        if (expect(std::to_underlying(Manager::KIND_TAG))) {
            const StreamKeys keys = read_header_rest(Manager::KIND_TAG);
            const ObjectId root = state_.objects.add_root(Manager{});
            read_children(root, 0);
            auto& manager = state_.objects.get<Manager>(root);
            manager.keys = keys;
            read_data(root, manager);
        }

        if (state_.settings.rules().frame_time_scale_streamed()) {
            state_.frame_time_scale = static_cast<std::int32_t>(hashed_.dword());
        }

        if (state_.settings.tracked_objects) {
            std::array<TrackedPair, TRACKED_PAIR_COUNT> pairs{};
            for (TrackedPair& pair : pairs) {
                pair.first_worm = unhashed_.word();
                pair.second_worm = unhashed_.word();
                pair.value = unhashed_.dword();
            }

            state_.tracked = pairs;
        }

        if (!error_ && (hashed_.failed() || unhashed_.failed())) {
            fail(StateError::TRUNCATED);
        }

        if (!error_ && !(hashed_.at_end() && unhashed_.at_end())) {
            fail(StateError::TRAILING_BYTES);
        }

        if (error_) {
            return std::unexpected(*error_);
        }

        restore_object_random(state_, object_random_);
        return std::move(state_);
    }

private:
    void fail(StateError error, KindTag kind_tag = {}) {
        if (!error_) {
            error_ = StateLoadError{.error = error, .position = hashed_.position(), .kind_tag = kind_tag};
        }
    }

    // Reads a byte that must have `value`.
    bool expect(std::uint8_t value) {
        const std::uint8_t byte = hashed_.byte();

        if (hashed_.failed()) {
            fail(StateError::TRUNCATED);
        } else if (byte != value) {
            fail(StateError::BAD_MARKER);
        }

        return !error_;
    }

    void read_match_data() {
        MatchData& data = state_.data;
        data.frame = read_block<FrameBlock>(hashed_);
        const std::size_t capacity = stream_handle_capacity(state_.settings);
        data.handles.capacity = static_cast<std::uint32_t>(capacity);
        read_dwords(hashed_, std::span(data.handles.free_slots).first(capacity));
        data.handles.free_slot_count = hashed_.dword();
        read_dwords(hashed_, std::span(data.handles.slot_to_handle).first(capacity));
        data.handles.next_handle = hashed_.dword();
        read_dwords(hashed_, std::span(data.handles.handle_to_slot).first(capacity));
        read_block_parts(hashed_, data.random, random_block_parts(state_.settings));
        data.teams = read_block<TeamRegion>(hashed_);

        if (has_weapon_drop_flags(state_.settings)) {
            data.alliance_turns = read_block<std::array<std::int32_t, 6>>(hashed_);
        }
    }

    // The header after the kind tag that chose the kind: 1, the tag again,
    // the second key, the first key.
    StreamKeys read_header_rest(KindTag kind_tag) {
        expect(HEADER_MARKER);
        expect(std::to_underlying(kind_tag));
        StreamKeys keys;
        keys.second = hashed_.byte();
        keys.first = hashed_.byte();
        return keys;
    }

    void read_children(ObjectId owner, int depth) {
        while (!error_) {
            const std::uint8_t tag = hashed_.byte();

            if (hashed_.failed()) {
                fail(StateError::TRUNCATED);
                return;
            }

            if (tag == END_OF_CHILDREN) {
                return;
            }

            const auto kind = static_cast<KindTag>(tag);
            if (depth + 1 > MAX_DEPTH) {
                fail(StateError::TOO_DEEP, kind);
                return;
            }

            read_object(owner, kind, depth + 1);
        }
    }

    void read_object(ObjectId owner, KindTag tag, int depth) {
        switch (tag) {
        case EventListener::KIND_TAG:
            read_kind<EventListener>(owner, depth);
            return;
        case Team::KIND_TAG:
            read_kind<Team>(owner, depth);
            return;
        case Worm::KIND_TAG:
            read_kind<Worm>(owner, depth);
            return;
        case LandscapeEntity::KIND_TAG:
            read_kind<LandscapeEntity>(owner, depth);
            return;
        case Decor::KIND_TAG:
            read_kind<Decor>(owner, depth);
            return;
        case Gravestone::KIND_TAG:
            read_kind<Gravestone>(owner, depth);
            return;
        case Projectile::KIND_TAG:
            read_kind<Projectile>(owner, depth);
            return;
        case Crate::KIND_TAG:
            read_kind<Crate>(owner, depth);
            return;
        case Mine::KIND_TAG:
            read_kind<Mine>(owner, depth);
            return;
        case TimedCharge::KIND_TAG:
            read_kind<TimedCharge>(owner, depth);
            return;
        case OilDrum::KIND_TAG:
            read_kind<OilDrum>(owner, depth);
            return;
        case Fire::KIND_TAG:
            read_kind<Fire>(owner, depth);
            return;
        case Arrow::KIND_TAG:
            read_kind<Arrow>(owner, depth);
            return;
        case GasCloud::KIND_TAG:
            read_kind<GasCloud>(owner, depth);
            return;
        case AirStrike::KIND_TAG:
            read_kind<AirStrike>(owner, depth);
            return;
        case DragonBall::KIND_TAG:
            read_kind<DragonBall>(owner, depth);
            return;
        default:
            fail(StateError::UNSUPPORTED_KIND, tag);
            return;
        }
    }

    // The object is in the tree before its children, as in WA.exe's reload;
    // its data follows them.
    template <typename T>
    void read_kind(ObjectId owner, int depth) {
        const StreamKeys keys = read_header_rest(T::KIND_TAG);
        const ObjectId id = state_.objects.add(owner, T{});
        read_children(id, depth);
        T& kind = state_.objects.get<T>(id);
        kind.keys = keys;
        read_data(id, kind);
    }

    // Puts the entity back at its saved index, or at the end for
    // -1.
    void place(SlotList& list, std::uint32_t saved, ObjectId id) {
        if (static_cast<std::int32_t>(saved) < 0) {
            list.append(id);
        } else if (saved >= MAX_LIST_INDEX) {
            fail(StateError::BAD_INDEX);
        } else {
            list.place_at(saved, id);
        }
    }

    void read_entity_base(ObjectId id, EntityBase& entity) {
        expect(DATA_MARKER);
        expect(ENTITY_MARKER);
        entity.block = read_block<EntityBlock>(hashed_);
        const std::uint32_t layer_index = hashed_.dword();
        const std::uint32_t entities_index = hashed_.dword();

        if (entity.block.projectile_physics != 0) {
            if (entity.block.arc_steps < 0 || entity.block.arc_steps > MAX_ARC_STEPS) {
                fail(StateError::BAD_ARC);
                return;
            }

            entity.arc.resize(static_cast<std::size_t>(entity.block.arc_steps));

            for (ArcStep& step : entity.arc) {
                step = read_block<ArcStep>(hashed_);
            }
        }

        if (std::to_underlying(entity.block.layer) >= WORLD_LAYER_COUNT) {
            fail(StateError::BAD_LAYER);
            return;
        }

        place(state_.world.entities, entities_index, id);
        place(state_.world.layers[std::to_underlying(entity.block.layer)], layer_index, id);
    }

    void read_data(ObjectId, Manager& manager) {
        expect(DATA_MARKER);
        expect(std::to_underlying(KindTag::MANAGER_FRAME));
        read_block_parts(hashed_, manager.frame, manager_frame_parts(state_.settings));
        expect(std::to_underlying(Manager::KIND_TAG));
        manager.turn = read_block<ManagerTurnBlock>(hashed_);
    }

    void read_data(ObjectId, EventListener& listener) {
        expect(DATA_MARKER);
        expect(std::to_underlying(EventListener::KIND_TAG));
        listener.passes = read_block<std::array<std::uint8_t, 0x64>>(hashed_);
    }

    void read_data(ObjectId, Team& team) {
        expect(DATA_MARKER);
        expect(std::to_underlying(Team::KIND_TAG));
        read_block_parts(hashed_, team.block, team_block_parts(state_.settings));

        for (std::int32_t* value : {&team.unhashed.cursor_way, &team.unhashed.target_handle, &team.unhashed.mark_x,
                                    &team.unhashed.mark_y, &team.unhashed.marked, &team.unhashed.mark_kept}) {
            *value = static_cast<std::int32_t>(unhashed_.dword());
        }
    }

    void read_data(ObjectId id, Worm& worm) {
        read_entity_base(id, worm.entity);
        expect(std::to_underlying(Worm::KIND_TAG));
        read_block_parts(hashed_, worm.block, worm_block_parts(state_.settings));
        expect(ANIMATION_TAG);
        worm.animation = read_block<AnimationBlock>(hashed_);
        worm.unhashed = read_block<WormUnhashed>(unhashed_);
    }

    void read_data(ObjectId id, LandscapeEntity& landscape) {
        read_entity_base(id, landscape.entity);
        expect(std::to_underlying(LandscapeEntity::KIND_TAG));
        landscape.block = read_block<LandscapeBlock>(hashed_);
    }

    void read_data(ObjectId id, Gravestone& gravestone) {
        read_entity_base(id, gravestone.entity);
        expect(std::to_underlying(Gravestone::KIND_TAG));
        gravestone.block = read_block<GravestoneBlock>(hashed_);
    }

    void read_data(ObjectId id, Projectile& projectile) {
        read_entity_base(id, projectile.entity);
        expect(std::to_underlying(Projectile::KIND_TAG));
        read_block_parts(hashed_, projectile.block, projectile_block_parts(state_.settings));
    }

    void read_data(ObjectId id, Crate& crate) {
        read_entity_base(id, crate.entity);
        expect(std::to_underlying(Crate::KIND_TAG));
        read_block_parts(hashed_, crate.block, crate_block_parts(state_.settings));
    }

    void read_data(ObjectId id, Mine& mine) {
        read_entity_base(id, mine.entity);
        expect(std::to_underlying(Mine::KIND_TAG));
        read_block_parts(hashed_, mine.block, mine_block_parts(state_.settings));
    }

    // The timed charge's read.
    void read_data(ObjectId id, TimedCharge& charge) {
        read_entity_base(id, charge.entity);
        expect(std::to_underlying(TimedCharge::KIND_TAG));
        charge.block = read_block<TimedChargeBlock>(hashed_);
    }

    void read_data(ObjectId id, OilDrum& drum) {
        read_entity_base(id, drum.entity);
        expect(std::to_underlying(OilDrum::KIND_TAG));
        read_block_parts(hashed_, drum.block, oil_drum_block_parts(state_.settings));
    }

    void read_data(ObjectId id, Arrow& arrow) {
        read_entity_base(id, arrow.entity);
        expect(std::to_underlying(Arrow::KIND_TAG));
        arrow.block = read_block<ArrowBlock>(hashed_);
    }

    void read_data(ObjectId, Fire& fire) {
        expect(DATA_MARKER);
        expect(std::to_underlying(Fire::KIND_TAG));
        read_block_parts(hashed_, fire.block, fire_block_parts(state_.settings));
    }

    void read_data(ObjectId, GasCloud& cloud) {
        expect(DATA_MARKER);
        expect(std::to_underlying(GasCloud::KIND_TAG));
        read_block_parts(hashed_, cloud.block, gas_cloud_block_parts(state_.settings));
    }

    void read_data(ObjectId, AirStrike& strike) {
        expect(DATA_MARKER);
        expect(std::to_underlying(AirStrike::KIND_TAG));
        strike.block = read_block<AirStrikeBlock>(hashed_);
    }

    void read_data(ObjectId, DragonBall& ball) {
        expect(DATA_MARKER);
        expect(std::to_underlying(DragonBall::KIND_TAG));
        ball.block = read_block<DragonBallBlock>(hashed_);
    }

    void read_data(ObjectId, Decor& decor) {
        expect(DATA_MARKER);
        expect(std::to_underlying(Decor::KIND_TAG));
        decor.block = read_block<DecorBlock>(hashed_);
    }

    SyncStreamReader hashed_;
    SyncStreamReader unhashed_;
    ObjectRandom object_random_;
    MatchState state_{};
    std::optional<StateLoadError> error_;
};

}  // namespace

StateImage write_state(const MatchState& state, StateLayout* layout) { return Writer(state, layout).run(); }

std::expected<MatchState, StateLoadError> read_state(const StateImage& image, const Settings& settings) {
    return Reader(image, settings).run();
}

}  // namespace wh::sim
