// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for the team producers (MatchInput::produce). The input's
// first bytes set up a match of two teams, the first this machine's: the
// logic and weapon rules versions, the scheme's switches, the team's turn
// fields, its weapon and traits, the worm's state and records, the settings'
// alliance count (up to 15) and whether the match plays back. The rest is a
// run of operations, an opcode byte and its operand: a key down or up, the
// pointer's motion (small, or of any size) or a button, what the match tells
// (the turn's start and end, a worm freed, the cursor taken, put down or
// placed), a change to the team or the worm, and a produce. Invariants:
// every command is one a team's input makes, for this machine's team, with
// its id's payload; another machine's team makes none; two inputs fed alike
// produce alike.
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/engine/chat_line.hh>
#include <wh/controls/profile/wa_bindings.hh>
#include <wh/sim/state/manager.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace sim = wh::sim;
using namespace wh::controls;

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    std::uint8_t byte() { return at_ < bytes_.size() ? bytes_[at_++] : 0; }

    std::int32_t word() {
        std::uint32_t value = 0;

        for (int index = 0; index < 4; ++index) {
            value = (value << 8U) | byte();
        }

        return static_cast<std::int32_t>(value);
    }

    [[nodiscard]] bool done() const { return at_ + 1 >= bytes_.size(); }

private:
    std::span<const std::uint8_t> bytes_;
    std::size_t at_ = 0;
};

// The keys the producers read in the WA profile, and two others.
constexpr std::array KEYS{Key::LEFT,
                          Key::RIGHT,
                          Key::UP,
                          Key::DOWN,
                          Key::RETURN,
                          Key::SPACE,
                          Key::TAB,
                          Key::T,
                          Key::BACKSPACE,
                          Key::LEFT_SHIFT,
                          Key::DIGIT_0,
                          Key::DIGIT_1,
                          Key::DIGIT_5,
                          Key::DIGIT_9,
                          Key::MINUS,
                          Key::EQUALS,
                          Key::F1,
                          Key::F2,
                          Key::F3,
                          Key::F5,
                          Key::END,
                          Key::GRAVE,
                          Key::KP_ENTER,
                          Key::A,
                          Key::ESCAPE,
                          Key::PAGE_DOWN,
                          Key::PAGE_UP,
                          Key::INSERT,
                          Key::DELETE_FORWARD,
                          Key::HOME,
                          Key::M,
                          Key::S,
                          Key::R,
                          Key::SCROLL_LOCK,
                          Key::LEFT_CTRL,
                          Key::LEFT_ALT};
constexpr std::array VERSIONS{-3, -2, -1, 0, 28, 29, 30, 31, 384, 385, 468, 469, 482, 483, 486, 487, 500};
constexpr std::array STATES{sim::WormState::IDLE,       sim::WormState::WALKING,        sim::WormState::AIMING,
                            sim::WormState::CHARGING,   sim::WormState::KNOCKED,        sim::WormState::JET_PACK,
                            sim::WormState::NINJA_ROPE, sim::WormState::BUNGEE,         sim::WormState::PARACHUTE,
                            sim::WormState::FALLING,    sim::WormState::AWAITING_SPAWN, sim::WormState::IDLE_BLOCKED};
constexpr std::array WEAPONS{sim::Weapon::NONE,       sim::Weapon::BAZOOKA, sim::Weapon::GRENADE,
                             sim::Weapon::AIR_STRIKE, sim::Weapon::GIRDER,  sim::Weapon::BRIDGEKIT,
                             sim::Weapon::TELEPORT,   sim::Weapon::SKIP_GO, sim::Weapon::SELECT_WORM};

// Bit `index` of a byte, as a field's 0 or 1.
std::int32_t bit(std::uint8_t byte, unsigned index) { return static_cast<std::int32_t>((byte >> index) & 1U); }

template <typename T, std::size_t N>
T pick(const std::array<T, N>& from, std::uint8_t byte) {
    return from[byte % N];
}

bool input_command(sim::MessageId id) {
    switch (id) {
    case sim::MessageId::AIM_POSITION:
    case sim::MessageId::SET_TARGET_HANDLE:
    case sim::MessageId::SET_CURSOR_WAY:
    case sim::MessageId::ARM_POSITION_LOCK:
    case sim::MessageId::WALK_LEFT:
    case sim::MessageId::WALK_RIGHT:
    case sim::MessageId::AIM_UP:
    case sim::MessageId::AIM_DOWN:
    case sim::MessageId::JUMP:
    case sim::MessageId::BACKFLIP:
    case sim::MessageId::FIRE:
    case sim::MessageId::FIRE_RELEASED:
    case sim::MessageId::DETONATE:
    case sim::MessageId::STEER_LEFT:
    case sim::MessageId::STEER_RIGHT:
    case sim::MessageId::SET_FUSE:
    case sim::MessageId::SET_COUNT:
    case sim::MessageId::SET_BOUNCE:
    case sim::MessageId::SET_TARGET:
    case sim::MessageId::SELECT_WEAPON:
    case sim::MessageId::NEXT_WORM:
    case sim::MessageId::LOCK_FACING:
        return true;
    default:
        return false;
    }
}

sim::MatchState make_match(Reader& reader) {
    sim::MatchState state{};
    state.setup.has_display = (reader.byte() & 1U) == 0;
    state.settings.logic_version = pick(VERSIONS, reader.byte());
    state.setup.weapon_rules_version = pick(VERSIONS, reader.byte());
    const std::uint8_t switches = reader.byte();
    state.settings.long_fuses = (switches & 1U) != 0;
    state.settings.super_weapons = (switches & 2U) != 0 ? sim::SuperWeapons::ON : sim::SuperWeapons::OFF;
    state.settings.retreat_on_timeout = (switches & 4U) != 0;
    state.setup.has_border = (switches & 8U) != 0;
    state.settings.walk_pause = static_cast<std::int8_t>((switches >> 4U) & 1U);
    state.settings.emulation_bucket = static_cast<std::int8_t>(((switches >> 5U) & 1U) * 27);
    state.setup.control_rules = static_cast<std::uint8_t>((switches >> 6U) & 1U);
    state.data.frame.worm_select = (switches >> 7U) & 1U;
    state.setup.map_left = wh::math::Fixed::from_raw(reader.word());
    state.setup.map_right = wh::math::Fixed::from_raw(reader.word());
    state.data.frame.water_level = reader.word();
    // The same byte's other bits: the settings' alliances, past the six
    // stocks too, and whether the match is a recording played back.
    const std::uint8_t spawn = reader.byte();
    state.data.teams.worm_awaiting_spawn = spawn & 1U;
    state.settings.alliance_count = static_cast<std::uint8_t>((spawn >> 1U) & 15U);
    state.settings.plays_recording = (spawn & 0x20U) != 0;
    const sim::ObjectId root = state.objects.add_root(sim::Manager{});
    state.data.teams.team_count = 2;

    for (std::int32_t number = 1; number <= 2; ++number) {
        sim::Team team{};
        team.keys = {.first = static_cast<std::uint8_t>(number),
                     .second = static_cast<std::uint8_t>(std::to_underlying(sim::RegistryKind::TEAM))};
        team.block.team = number;
        team.block.player = number - 1;
        team.block.worm = 1 + static_cast<std::int32_t>(reader.byte() % 10);
        const std::uint8_t fields = reader.byte();
        team.block.has_turn = bit(fields, 0);
        team.block.worm_done = bit(fields, 1);
        team.block.busy = bit(fields, 2);
        team.block.walking_shots = bit(fields, 3);
        team.block.detonators_out = bit(fields, 4);
        team.block.ammo_owed = bit(fields, 5);
        team.block.weapon_choice_open = bit(fields, 6);
        team.block.weapon = pick(WEAPONS, reader.byte());
        const std::uint8_t traits = reader.byte();
        team.transient.weapon_traits = {.shows_fuse = bit(traits, 0),
                                        .shows_bounce = bit(traits, 1),
                                        .aims_at_point = bit(traits, 2),
                                        .aims_with_direction = bit(traits, 3),
                                        .aims_at_target = bit(traits, 4),
                                        .uses_cursor = bit(traits, 5)};
        team.unhashed.target_handle = static_cast<std::int8_t>(reader.byte());
        team.unhashed.cursor_way = static_cast<std::int8_t>(reader.byte());
        const sim::ObjectId team_id = state.objects.add(root, team);
        sim::Worm worm{};
        worm.keys = {.first = static_cast<std::uint8_t>(16 * number + 1),
                     .second = static_cast<std::uint8_t>(std::to_underlying(sim::RegistryKind::WORM))};
        const sim::WormState state_now = pick(STATES, reader.byte());
        worm.entity.block.state = std::to_underlying(state_now);
        worm.block.rope_used = bit(reader.byte(), 0);
        worm.block.shots = static_cast<std::int32_t>(reader.byte() % 3);
        worm.block.shot_limit = static_cast<std::int32_t>(reader.byte() % 3);
        static_cast<void>(state.objects.add(team_id, worm));
        sim::TeamRecord& record = state.data.teams.teams[static_cast<std::size_t>(number - 1)];
        record.worm_count = 1 + static_cast<std::int32_t>(reader.byte() % 2);
        record.worms[0].health = 100;
        record.worms[1].health = static_cast<std::int32_t>(reader.byte() % 2);
        record.worms[0].control_state = state_now;
        record.worms[0].turn_running = reader.byte() & 1U;
    }

    sim::AllianceInventory& stock = state.data.teams.inventories[0];

    for (const sim::Weapon weapon : WEAPONS) {
        const auto kind = static_cast<std::size_t>(std::to_underlying(weapon));
        const std::uint8_t entry = reader.byte();
        stock.counts[kind] = static_cast<std::int32_t>(entry & 3U);
        stock.flags[kind] = bit(entry, 2);
        state.setup.weapons[kind].hotkey_group = static_cast<std::int32_t>((entry >> 3U) % 3);
    }

    return state;
}

sim::Team& team_of(sim::MatchState& state, std::int32_t number) {
    for (auto& node : state.objects) {
        if (auto* team = std::get_if<sim::Team>(&node.kind); team != nullptr && team->block.team == number) {
            return *team;
        }
    }

    std::terminate();
}

sim::MatchEvent event_of(Reader& reader, std::uint8_t operand) {
    const std::int32_t team = 1 + bit(operand, 3);

    switch (operand % 6) {
    case 0:
        return sim::TurnStarts{.team = team};
    case 1:
        return sim::WormFree{.team = team};
    case 2:
        return sim::TurnEnds{.team = team};
    case 3:
        return sim::CursorTaken{
            .team = team, .x = reader.word(), .y = reader.word(), .awaiting_spawn = (operand & 0x10U) != 0};
    case 4:
        return sim::CursorReleased{.team = team};
    default:
        return sim::CursorPlaced{
            .team = team, .x = reader.word(), .y = reader.word(), .place_when_ready = (operand & 0x10U) != 0};
    }
}

// Every byte from a space on drawn, four pixels each, on a 200-pixel line.
class Host final : public ChatHost {
public:
    [[nodiscard]] bool has_glyph(std::uint8_t character) const override { return character >= ' '; }

    [[nodiscard]] std::int32_t width(std::string_view text) const override {
        return static_cast<std::int32_t>(text.size()) * 4;
    }

    [[nodiscard]] std::int32_t line_width() const override { return 200; }

    [[nodiscard]] std::u32string clipboard() const override { return U"pasted /msg x\nnot"; }
};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Reader reader(std::span(data, size));
    sim::MatchState state = make_match(reader);
    std::array<Devices, 2> devices;
    for (Devices& each : devices) {
        each.set_window({.shortcuts = false});
    }

    std::array<MatchInput, 2> inputs{MatchInput(ActionReader(EdgeModel::WA, wa_bindings())),
                                     MatchInput(ActionReader(EdgeModel::WA, wa_bindings()))};
    const Host host;
    for (MatchInput& input : inputs) {
        input.set_chat_host(&host);
        ChatLine& chat = input.chat();
        chat.peers[0] = {.name = "a"};
        chat.peers[1] = {.name = "b", .connected = false};
        chat.peer_count = 2;
        chat.targets = {0, 1, ChatLine::FIRST_GROUP, -1, 5, -1, -1, -1, -1, -1, -1, -1};
        chat.groups = 1;
    }

    const auto apply = [&](const InputEvent& event) {
        for (Devices& each : devices) {
            static_cast<void>(each.apply(event));
        }
    };

    while (!reader.done()) {
        const std::uint8_t opcode = reader.byte();
        const std::uint8_t operand = reader.byte();
        switch (opcode % 10) {
        case 0:
            apply(KeyEvent{.key = pick(KEYS, operand), .down = (operand & 0x80U) != 0});
            break;
        case 1:
            // A small motion, or with the operand's top bit one of any size.
            if ((operand & 0x80U) != 0) {
                apply(PointerMotion{.dx = reader.word(), .dy = reader.word()});
            } else {
                apply(PointerMotion{.dx = static_cast<std::int32_t>(operand) - 0x40,
                                    .dy = static_cast<std::int8_t>(reader.byte())});
            }

            break;
        case 2:
            apply(PointerButtonEvent{.button = static_cast<MouseButton>(operand % 3), .down = (operand & 0x80U) != 0});
            break;
        case 3: {
            const sim::MatchEvent event = event_of(reader, operand);

            for (MatchInput& input : inputs) {
                input.on_event(event);
            }

            break;
        }
        case 4:
            team_of(state, 1).block.worm_done ^= 1;
            break;
        case 5: {
            const sim::WormState state_now = pick(STATES, operand);
            state.data.teams.teams[0].worms[0].control_state = state_now;

            for (auto& node : state.objects) {
                if (auto* worm = std::get_if<sim::Worm>(&node.kind)) {
                    worm->entity.block.state = std::to_underlying(state_now);
                }
            }

            break;
        }
        case 6:
            team_of(state, 1).block.weapon = pick(WEAPONS, operand);
            break;
        case 7: {
            // A displayed frame, the engine's state from the operand and one
            // more byte; both machines ask the same of their front ends.
            const std::uint8_t more = reader.byte();
            const EngineFrame engine{.elapsed = operand,
                                     .step_state = (operand & 0x80U) != 0 ? 0 : -1,
                                     .plays_back = (more & 1U) != 0,
                                     .records = (more & 2U) != 0,
                                     .online = (more & 4U) != 0,
                                     .replay_again = (more & 8U) != 0,
                                     .pan_threshold = static_cast<std::int32_t>((more >> 4U) & 3U),
                                     .camera_rest = static_cast<std::int32_t>(more >> 6U) - 1};

            for (std::size_t i = 0; i < inputs.size(); ++i) {
                inputs[i].frame(state, devices[i], engine);
            }

            require(inputs[0].take_local_actions() == inputs[1].take_local_actions());
            require(inputs[0].chat().open == inputs[1].chat().open);
            require(inputs[0].chat().text == inputs[1].chat().text);
            require(inputs[0].chat().text.size() <= ChatLine::CAPACITY);
            require(inputs[0].chat().cursor <= inputs[0].chat().text.size());
            require(inputs[0].chat().first_shown <= inputs[0].chat().cursor);
            const std::vector<sim::Command> chat = inputs[0].take_chat();
            require(chat == inputs[1].take_chat());

            for (const sim::Command& message : chat) {
                require(message.id == sim::MessageId::CHAT && message.size == 296);
            }

            break;
        }
        case 8: {
            // A character, from ASCII to past the BMP.
            const std::uint32_t high = reader.byte();
            const auto code_point = static_cast<char32_t>(operand | (high << 8U) | ((operand & 1U) << 16U));
            apply(TextEvent{.code_point = code_point});
            break;
        }
        default: {
            const std::vector<sim::Command> first = inputs[0].produce(state, devices[0]);
            const std::vector<sim::Command> second = inputs[1].produce(state, devices[1]);
            require(first == second);

            for (const sim::Command& command : first) {
                require(input_command(command.id));
                require(command.size == static_cast<std::int32_t>(command.payload.size() * 4));
                // Every command names this machine's team first.
                require(!command.payload.empty() && command.payload[0] == 1);
            }

            break;
        }
        }
    }

    return 0;
}
