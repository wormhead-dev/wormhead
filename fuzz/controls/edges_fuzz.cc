// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for the devices and the edge models. The input is a run of
// operations, each an opcode byte and its operands: an event of any kind (a
// button or axis now and then past the ones the devices know), a change of
// the window, a query of any action in any mode under either model, a
// read-back of the keyboard, a slot let go, the pointer read, consumed or
// committed. Both models read the same devices with WA.exe's bindings.
// Invariants: a latch is only ever on a slot that is down; a FIRST_TRIGGER
// action answers PRESSED_ONCE no more times in a row than it has triggers;
// the text ring hands back at most its capacity; the pointer reports only
// buttons that are down and were armed, and a commit leaves no motion.
#include <wh/controls/actions/action_reader.hh>
#include <wh/controls/devices/pointer.hh>
#include <wh/controls/profile/wa_bindings.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>

namespace {

using namespace wh::controls;

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

class Input {
public:
    explicit Input(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] bool empty() const { return bytes_.empty(); }

    std::uint8_t byte() {
        if (bytes_.empty()) {
            return 0;
        }

        const std::uint8_t value = bytes_.front();
        bytes_ = bytes_.subspan(1);
        return value;
    }

    std::int16_t half() {
        const auto high = static_cast<std::uint16_t>(byte() << 8U);
        return static_cast<std::int16_t>(high | byte());
    }

    std::int32_t word() {
        std::uint32_t value = 0;

        for (int index = 0; index < 4; ++index) {
            value = (value << 8U) | byte();
        }

        return static_cast<std::int32_t>(value);
    }

private:
    std::span<const std::uint8_t> bytes_;
};

// One of an enum's `count` values, now and then a value past them all, as a
// front end's mapping might hand the devices.
template <typename Enum>
Enum some(Input& input, std::size_t count) {
    constexpr std::uint8_t STRAY = 0xF0;
    const std::uint8_t value = input.byte();
    return static_cast<Enum>(value >= STRAY ? value : value % count);
}

InputEvent event(Input& input) {
    const std::uint8_t kind = input.byte();
    switch (kind % 9) {
    case 0:
        return KeyEvent{.key = static_cast<Key>(input.byte()), .down = (input.byte() & 1U) != 0};
    case 1:
        return LockEvent{.key = static_cast<Key>(input.byte()), .on = (input.byte() & 1U) != 0};
    case 2:
        return TextEvent{.code_point = static_cast<char32_t>(input.word())};
    case 3:
        return PointerMotion{.dx = input.word(), .dy = input.word()};
    case 4:
        return PointerButtonEvent{.button = some<MouseButton>(input, MOUSE_BUTTON_COUNT),
                                  .down = (input.byte() & 1U) != 0};
    case 5:
        return WheelEvent{.x = input.word(), .y = input.word()};
    case 6:
        return GamepadButtonEvent{.gamepad = input.byte(),
                                  .button = some<GamepadButton>(input, GAMEPAD_BUTTON_COUNT),
                                  .down = (input.byte() & 1U) != 0};
    case 7:
        return GamepadAxisEvent{
            .gamepad = input.byte(), .axis = some<GamepadAxis>(input, GAMEPAD_AXIS_COUNT), .value = input.half()};
    default:
        return GamepadEvent{.gamepad = input.byte(), .connected = (input.byte() & 1U) != 0};
    }
}

void check_latches(const Devices& devices) {
    for (std::size_t key = 0; key < KEY_COUNT; ++key) {
        const Control control = static_cast<Key>(key);
        require(devices.latch(control) == Latch::NONE || devices.slot_down(control));
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Input input({data, size});
    Devices devices;
    static const BindingSet BINDINGS = wa_bindings(0);
    ActionReader wa(EdgeModel::WA, BINDINGS);
    ActionReader per_action(EdgeModel::PER_ACTION, BINDINGS);
    Pointer pointer;
    std::size_t texts = 0;
    std::size_t streak = 0;
    Action streak_action = Action::FIRE;

    while (!input.empty()) {
        const std::uint8_t opcode = input.byte();
        if (opcode % 8 != 2) {
            streak = 0;
        }

        switch (opcode % 8) {
        case 0:
            static_cast<void>(devices.apply(event(input)));
            break;
        case 1: {
            const std::uint8_t flags = input.byte();
            devices.set_window({.captured = (flags & 1U) != 0,
                                .ends_on_input = (flags & 2U) != 0,
                                .cursor_grab_allowed = (flags & 4U) != 0,
                                .shortcuts = (flags & 8U) != 0});
            break;
        }
        case 2: {
            const auto action = static_cast<Action>(input.byte() % ACTION_COUNT);
            const auto mode = static_cast<Query>(static_cast<std::int32_t>(input.byte() % 4) - 1);
            ActionReader& reader = (input.byte() & 1U) != 0 ? wa : per_action;
            const bool answer = reader.query(devices, action, mode);
            if (mode == Query::PRESSED_ONCE && rule_of(action) == ActionRule::FIRST_TRIGGER && &reader == &per_action) {
                streak = answer && action == streak_action ? streak + 1 : (answer ? 1 : 0);
                streak_action = action;
                require(streak <= BINDINGS.triggers(action).size());
            }

            check_latches(devices);
            break;
        }
        case 3:
            devices.resync_keyboard();
            break;
        case 4:
            devices.release_slot(static_cast<Key>(input.byte()));
            break;
        case 5: {
            const PointerButtons armed = pointer.armed();
            const PointerReading reading = pointer.read(devices);

            for (std::size_t index = 0; index < POINTER_BUTTON_COUNT; ++index) {
                const auto button = static_cast<PointerButton>(1U << index);
                require(!reading.buttons.has(button) || (armed.has(button) && pointer.held(devices, button)));
            }

            break;
        }
        case 6:
            if ((input.byte() & 1U) != 0) {
                Pointer::commit(devices);
                require(devices.motion() == PointerMotion{});
            } else {
                pointer.consume(devices, PointerButtons::from_bits(input.byte()));
            }

            break;
        default:
            while (devices.next_character()) {
                ++texts;
            }

            require(texts <= Devices::TEXT_CAPACITY);
            texts = 0;
            break;
        }
    }

    check_latches(devices);
    return 0;
}
