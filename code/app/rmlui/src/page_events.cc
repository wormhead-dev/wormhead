// SPDX-License-Identifier: GPL-3.0-or-later
#include <page_events.hh>

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/ID.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/Types.h>
#include <RmlUi/Core/Variant.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::rmlui {

namespace {

constexpr const char* ACTION = "action";
constexpr const char* SOUND = "sound";
constexpr const char* FOCUS_SHOWS = "focus-shows";
constexpr const char* BLUR_SHOWS = "blur-shows";
constexpr const char* FOCUS_LIGHTS = "focus-lights";
constexpr const char* LIT = "lit";
constexpr const char* ON_STEPPER = "on-stepper";
constexpr const char* ON_ACTION_HINT = "on-action-hint";
constexpr const char* ACTION_HINT = "action-hint";
constexpr const char* ACTION_HINT_ID = "action-hint-id";
constexpr const char* ACTION_HINT_TARGET_SELECTOR = "[action-hint-target]";
constexpr const char* ACTION_HINT_LABEL_SELECTOR = "[action-hint-label]";
constexpr const char* STEP_LEFT = "step-left";
constexpr const char* STEP_RIGHT = "step-right";
// The elements, foot hints, that F5 or a gamepad's Y presses, F6 or X, and
// F7 or Menu.
constexpr const char* EXTRA = "extra";
constexpr const char* ALTERNATE = "alternate";
constexpr const char* MENU = "menu";
constexpr const char* EXTRA_SELECTOR = "[extra]";
constexpr const char* ALTERNATE_SELECTOR = "[alternate]";
constexpr const char* MENU_SELECTOR = "[menu]";
// A hint that a key presses in a field for text too.
constexpr const char* IN_FIELD = "in-field";
// What a right click on a control asks for, as X does with it lit, and a
// middle click.
constexpr const char* ALTERNATE_ACTION = "alternate-action";
constexpr const char* MIDDLE_ACTION = "middle-action";
// What a field for text sends its text with, on Enter, and whether it keeps
// the text then, as a name being saved does.
constexpr const char* SEND_ACTION = "send-action";
constexpr const char* SEND_KEEPS = "send-keeps";
// RmlUi's numbers for the button that focuses what it presses, the right
// one, the middle one, and none.
constexpr int LEFT_BUTTON = 0;
constexpr int RIGHT_BUTTON = 1;
constexpr int MIDDLE_BUTTON = 2;
constexpr int NO_BUTTON = -1;

// Whether the keys can focus the element: a control.
bool control(const Rml::Element& element) {
    return element.GetComputedValues().tab_index() == Rml::Style::TabIndex::Auto;
}

// The element itself or the nearest one around it that the keys can focus.
Rml::Element* focusable(Rml::Element* element) {
    for (; element != nullptr; element = element->GetParentNode()) {
        if (control(*element)) {
            return element;
        }
    }

    return nullptr;
}

// The foot hint a key presses, none for a key that presses none.
const char* hint_selector(int key) {
    switch (key) {
    case Rml::Input::KI_F5:
        return EXTRA_SELECTOR;
    case Rml::Input::KI_F6:
        return ALTERNATE_SELECTOR;
    case Rml::Input::KI_F7:
        return MENU_SELECTOR;
    default:
        return nullptr;
    }
}

// The input types RmlUi doesn't edit as text; any other type it does.
constexpr std::array<std::string_view, 5> NOT_TEXT_TYPES = {"radio", "checkbox", "range", "submit", "button"};

bool slider(const Rml::Element& element) {
    return element.GetTagName() == "input" && element.GetAttribute<Rml::String>("type", "") == "range";
}

// Whether the element is a slider or inside one, as its track and its bar
// are.
bool in_slider(const Rml::Element* element) {
    for (; element != nullptr; element = element->GetParentNode()) {
        if (slider(*element)) {
            return true;
        }
    }

    return false;
}

// The keys RmlUi turns into a click of the control with the focus.
bool presses(int key) {
    return key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER || key == Rml::Input::KI_SPACE;
}

bool arrow(int key) {
    return key == Rml::Input::KI_UP || key == Rml::Input::KI_DOWN || key == Rml::Input::KI_LEFT ||
           key == Rml::Input::KI_RIGHT;
}

// The text the element's `attribute` names, if it names one. An empty one,
// as a bound attribute can be, names none.
const Rml::String* text_of(const Rml::Element& element, const char* attribute) {
    const Rml::Variant* text = element.GetAttribute(attribute);
    if (text == nullptr || text->GetType() != Rml::Variant::STRING) {
        return nullptr;
    }

    const Rml::String& named = text->GetReference<Rml::String>();
    return named.empty() ? nullptr : &named;
}

bool steps(const Rml::Element& element) {
    return text_of(element, STEP_LEFT) != nullptr || text_of(element, STEP_RIGHT) != nullptr;
}

bool set_element_text(Rml::Element& target, const char* selector, const Rml::String& value) {
    Rml::Element* label = target.QuerySelector(selector);
    if (label == nullptr) {
        return false;
    }

    if (label->GetNumChildren() == 1) {
        if (auto* existing = dynamic_cast<Rml::ElementText*>(label->GetChild(0)); existing != nullptr) {
            if (existing->GetText() == value) {
                return false;
            }

            existing->SetText(value);
            return true;
        }
    }

    bool changed = label->HasChildNodes() || !value.empty();
    while (label->HasChildNodes()) {
        label->RemoveChild(label->GetFirstChild());
    }

    if (!value.empty()) {
        if (Rml::ElementDocument* document = label->GetOwnerDocument(); document != nullptr) {
            if (Rml::ElementPtr node = document->CreateTextNode(value)) {
                label->AppendChild(std::move(node));
            }
        }
    }

    return changed;
}

void set_target_id(Rml::Element& target, const Rml::String& id) {
    if (id.empty()) {
        target.RemoveAttribute("id");
    } else {
        target.SetId(id);
    }
}

}  // namespace

bool takes_text(const Rml::Element& element) {
    const Rml::String& tag = element.GetTagName();
    if (tag == "textarea") {
        return true;
    }

    if (tag != "input") {
        return false;
    }

    // An input with no type, or a type that isn't a string, is text.
    const Rml::Variant* type = element.GetAttribute("type");
    if (type == nullptr || type->GetType() != Rml::Variant::STRING) {
        return true;
    }

    return std::ranges::find(NOT_TEXT_TYPES, type->GetReference<Rml::String>()) == NOT_TEXT_TYPES.end();
}

void PageEvents::ProcessEvent(Rml::Event& event) {
    Rml::Element* target = event.GetTargetElement();
    switch (event.GetId()) {
    case Rml::EventId::Mouseover:
        point_at(*target);
        break;
    case Rml::EventId::Mouseout:
        leave(*target);
        break;
    case Rml::EventId::Keydown: {
        const int key = event.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN);
        // The hints are pressed on the way down (HintKeys).
        if (light_left(event) || step(*target, key)) {
            // Lighting it again, or the step, is all the key does: the
            // focus stays.
            event.StopPropagation();
        } else if (presses(key) && focusable(target) == target) {
            sound_press(*target);
        }

        break;
    }
    case Rml::EventId::Mousedown:
        // A field the press gave the focus has its caret where it was
        // pressed.
        if (caret_ && focusable(target) == caret_.get()) {
            caret_.reset();
        }

        if (const int button = event.GetParameter<int>("button", NO_BUTTON); button == LEFT_BUTTON) {
            press(*target);
            sound_press(*target);
        } else if (button == RIGHT_BUTTON) {
            button_click(*target, ALTERNATE_ACTION, true);
        } else if (button == MIDDLE_BUTTON) {
            button_click(*target, MIDDLE_ACTION, false);
            // RmlUi would start a scroll that follows the pointer; a press
            // that goes no further starts none.
            event.StopPropagation();
        }

        break;
    case Rml::EventId::Click:
        click(*target);
        break;
    case Rml::EventId::Change:
        slide(*target, event);
        type(*target, event);
        break;
    case Rml::EventId::Focus:
        ask_shows(*target, FOCUS_SHOWS);
        // The elements around the one that takes the focus hear it too, in
        // no order.
        if (const Rml::String* shows = text_of(*target, FOCUS_SHOWS); shows != nullptr) {
            shown_by_ = target->GetObserverPtr();
            focus_shown_ = *shows;
        }

        if (takes_text(*target)) {
            caret_ = target->GetObserverPtr();
        }

        break;
    case Rml::EventId::Blur:
        ask_shows(*target, BLUR_SHOWS);
        break;
    default:
        break;
    }
}

bool PageEvents::ask_changed_shows(Rml::Element* focused) {
    if (focused == nullptr) {
        return false;
    }

    // One that took the focus naming none asked for nothing then.
    if (focused != shown_by_.get()) {
        shown_by_ = focused->GetObserverPtr();
        focus_shown_.clear();
    }

    const Rml::String* shows = text_of(*focused, FOCUS_SHOWS);
    if (shows == nullptr || *shows == focus_shown_) {
        return false;
    }

    focus_shown_ = *shows;
    shows_.push_back(*shows);
    return true;
}

void PageEvents::ask_shows(const Rml::Element& element, const char* attribute) {
    if (const Rml::String* shows = text_of(element, attribute); shows != nullptr) {
        shows_.push_back(*shows);
    }
}

void PageEvents::point_at(Rml::Element& element) {
    // A text field takes the focus only when it's clicked: the focus there
    // turns text input on, which a pointer passing over it shouldn't.
    if (Rml::Element* over = focusable(&element); over != nullptr && !takes_text(*over)) {
        over->Focus();
    }
}

void PageEvents::leave(Rml::Element& element) {
    // Each element the mouse leaves hears it, so this is the mouse leaving
    // the focused element itself, not one inside it.
    Rml::Context* context = element.GetContext();
    if (context == nullptr || context->GetFocusElement() != &element || focusable(&element) != &element ||
        takes_text(element)) {
        return;
    }

    Rml::ElementDocument* page = element.GetOwnerDocument();
    if (page != nullptr && page->Focus()) {
        left_ = element.GetObserverPtr();
    }
}

bool PageEvents::light_left(const Rml::Event& key) {
    // Only while nothing on the page has the focus, as when the mouse left.
    Rml::Element* target = key.GetTargetElement();
    if (target == nullptr || target != target->GetOwnerDocument() ||
        !arrow(key.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN))) {
        return false;
    }

    Rml::Element* left = left_.get();
    return left != nullptr && left->GetOwnerDocument() == target && left->Focus(true);
}

void PageEvents::relight_left(Rml::Element& on) {
    // The press focused what it pressed, or something around it, which the
    // keys can't light.
    Rml::ElementDocument* page = on.GetOwnerDocument();
    Rml::Context* context = on.GetContext();
    Rml::Element* left = left_.get();
    if (page != nullptr && context != nullptr && focusable(context->GetFocusElement()) == nullptr && left != nullptr &&
        left->GetOwnerDocument() == page) {
        left->Focus(true);
    }
}

bool PageEvents::step(Rml::Element& element, int key) {
    if ((key != Rml::Input::KI_LEFT && key != Rml::Input::KI_RIGHT) || focusable(&element) != &element) {
        return false;
    }

    const Rml::String* left = text_of(element, STEP_LEFT);
    const Rml::String* right = text_of(element, STEP_RIGHT);
    // Only a stepper that can step at least one way keeps Left and Right; one
    // whose bound attributes are both empty leaves them to move the focus.
    if (left == nullptr && right == nullptr) {
        return false;
    }

    if (const Rml::String* named = key == Rml::Input::KI_LEFT ? left : right; named != nullptr) {
        actions_.push_back(*named);
        sounds_.push_back(ui::Sound::CLICK);
    }

    return true;
}

void PageEvents::light_around(Rml::Element* focused) {
    // From where the focus is, not from RmlUi's focus and blur: the focus
    // going from a part of a control up to the control blurs the part alone.
    std::vector<Rml::ObserverPtr<Rml::Element>> lit;
    for (Rml::Element* around = focused != nullptr ? focused->GetParentNode() : nullptr; around != nullptr;
         around = around->GetParentNode()) {
        if (around->HasAttribute(FOCUS_LIGHTS)) {
            around->SetClass(LIT, true);
            lit.push_back(around->GetObserverPtr());
        }
    }

    // An element freed since is no longer there to put out.
    for (const Rml::ObserverPtr<Rml::Element>& was : lit_) {
        Rml::Element* element = was.get();
        if (element != nullptr &&
            std::ranges::none_of(lit, [element](const auto& still) { return still.get() == element; })) {
            element->SetClass(LIT, false);
        }
    }

    lit_ = std::move(lit);
    static_cast<void>(light_stepper(focused));
    static_cast<void>(light_action_hint(focused));
}

bool PageEvents::light_stepper(Rml::Element* focused) {
    Rml::Element* page =
        focused != nullptr && focusable(focused) == focused && steps(*focused) ? focused->GetOwnerDocument() : nullptr;
    Rml::Element* was = stepper_page_.get();
    if (was == page) {
        return false;
    }

    if (was != nullptr) {
        was->SetClass(ON_STEPPER, false);
    }

    if (page != nullptr) {
        page->SetClass(ON_STEPPER, true);
        stepper_page_ = page->GetObserverPtr();
    } else {
        stepper_page_.reset();
    }

    return true;
}

bool PageEvents::light_action_hint(Rml::Element* focused) {
    Rml::Element* control = focused != nullptr && focusable(focused) == focused ? focused : nullptr;
    const Rml::String* hint = control != nullptr ? text_of(*control, ACTION_HINT) : nullptr;
    const bool has_accept_action =
        control != nullptr &&
        (takes_text(*control) ? text_of(*control, SEND_ACTION) != nullptr : text_of(*control, ACTION) != nullptr);
    const bool active = hint != nullptr && has_accept_action;
    Rml::ElementDocument* page = active ? control->GetOwnerDocument() : nullptr;
    const Rml::String* hint_id = active ? text_of(*control, ACTION_HINT_ID) : nullptr;

    Rml::Element* was = action_hint_page_.get();
    const bool page_changed = was != page;
    if (page_changed) {
        if (was != nullptr) {
            was->SetClass(ON_ACTION_HINT, false);
            if (Rml::Element* target = was->QuerySelector(ACTION_HINT_TARGET_SELECTOR); target != nullptr) {
                set_target_id(*target, action_hint_default_id_);
                static_cast<void>(set_element_text(*target, ACTION_HINT_LABEL_SELECTOR, ""));
            }
        }

        action_hint_target_.reset();
        action_hint_default_id_.clear();
    }

    bool target_changed = false;
    if (page != nullptr) {
        Rml::Element* target = page->QuerySelector(ACTION_HINT_TARGET_SELECTOR);
        if (page_changed) {
            page->SetClass(ON_ACTION_HINT, true);
            action_hint_page_ = page->GetObserverPtr();
        }

        if (target != action_hint_target_.get()) {
            action_hint_target_ = target != nullptr ? target->GetObserverPtr() : Rml::ObserverPtr<Rml::Element>{};
            action_hint_default_id_ = target != nullptr ? target->GetId() : Rml::String{};
        }

        if (target != nullptr) {
            const Rml::String& wanted_id = hint_id != nullptr ? *hint_id : action_hint_default_id_;
            if (target->GetId() != wanted_id) {
                set_target_id(*target, wanted_id);
                target_changed = true;
            }

            if (set_element_text(*target, ACTION_HINT_LABEL_SELECTOR, *hint)) {
                target_changed = true;
            }
        }
    } else {
        action_hint_page_.reset();
    }

    return page_changed || target_changed;
}

void PageEvents::press(Rml::Element& element) {
    // RmlUi has focused the element pressed, which inside a button is one
    // the keys can't press and the mouse leaving doesn't put out.
    Rml::Element* button = focusable(&element);
    Rml::Context* context = element.GetContext();
    if (button != nullptr && context != nullptr && context->GetFocusElement() != button) {
        button->Focus();
    }
}

void PageEvents::click(Rml::Element& element) {
    // A slider asks for its action as it moves, and a field for text as it
    // is typed in.
    const Rml::Element* control = focusable(&element);
    if (in_slider(&element) || (control != nullptr && takes_text(*control))) {
        return;
    }

    for (Rml::Element* around = &element; around != nullptr; around = around->GetParentNode()) {
        // What a page writes in an attribute is a string. An empty one, as
        // on a stepper's arrow at its end, asks for nothing.
        const Rml::Variant* action = around->GetAttribute(ACTION);
        if (action != nullptr && action->GetType() == Rml::Variant::STRING) {
            // A footer hint acts on the control lit last, as its key does,
            // though the pointer left it on the way.
            if (around->HasAttribute(EXTRA) || around->HasAttribute(ALTERNATE) || around->HasAttribute(MENU)) {
                relight_left(*around);
            }

            if (const Rml::String& named = action->GetReference<Rml::String>(); !named.empty()) {
                actions_.push_back(named);
            }

            return;
        }
    }
}

bool PageEvents::press_hint(const Rml::Element& element, int key) {
    const char* selector = hint_selector(key);
    return selector != nullptr && extra(element, selector);
}

bool PageEvents::extra(const Rml::Element& element, const char* selector) {
    Rml::ElementDocument* page = element.GetOwnerDocument();
    const Rml::Element* hint = page != nullptr ? page->QuerySelector(selector) : nullptr;
    // A hint hidden by its page's model is no action of the page's now, and
    // in a field for text only a hint marked for it is.
    if (hint == nullptr || !hint->IsVisible(true) || (takes_text(element) && !hint->HasAttribute(IN_FIELD))) {
        return false;
    }

    const Rml::Variant* action = hint->GetAttribute(ACTION);
    if (action == nullptr || action->GetType() != Rml::Variant::STRING || action->GetReference<Rml::String>().empty()) {
        return false;
    }

    actions_.push_back(action->GetReference<Rml::String>());
    if (!sound_named(*hint)) {
        sounds_.push_back(ui::Sound::CLICK);
    }

    return true;
}

void PageEvents::button_click(Rml::Element& element, const char* attribute, bool own_sound) {
    Rml::Element* control = focusable(&element);
    const Rml::Variant* action = control != nullptr ? control->GetAttribute(attribute) : nullptr;
    if (action == nullptr || action->GetType() != Rml::Variant::STRING) {
        return;
    }

    // The control names what it asks for itself, as a left click's action
    // does: the focus may have been on another control until now.
    press(element);
    if (const Rml::String& named = action->GetReference<Rml::String>(); !named.empty()) {
        actions_.push_back(named);
    }

    if (!own_sound || !sound_named(*control)) {
        sounds_.push_back(ui::Sound::CLICK);
    }
}

void PageEvents::type(Rml::Element& element, const Rml::Event& change) {
    // As the player types, not as the page's model sets its value. RmlUi
    // says a field changed on Enter too, with its text as it was.
    const bool enter = change.GetParameter<bool>("linebreak", false);
    const Rml::Variant* action = element.GetAttribute(enter ? SEND_ACTION : ACTION);
    auto* field = dynamic_cast<Rml::ElementFormControl*>(&element);
    if (!takes_text(element) || !in_input_ || field == nullptr || action == nullptr ||
        action->GetType() != Rml::Variant::STRING) {
        return;
    }

    const Rml::String text = field->GetValue();
    if (enter && text.empty()) {
        return;
    }

    actions_.push_back(std::format("{}:{}", action->GetReference<Rml::String>(), text));
    if (enter && !element.HasAttribute(SEND_KEEPS)) {
        field->SetValue({});
    }
}

void PageEvents::slide(const Rml::Element& element, const Rml::Event& change) {
    // A field for text changes too, with each key. RmlUi says a slider
    // changed at every step of a key or the mouse, a step past its end too,
    // with its `value` still the one before; and as its page's model sets
    // `value`, outside any event of the player's.
    if (!slider(element) || !in_input_) {
        return;
    }

    const auto value = std::lround(change.GetParameter<float>("value", 0.0F));
    const Rml::Variant* action = element.GetAttribute(ACTION);
    if (value == std::lround(element.GetAttribute<float>("value", 0.0F)) || action == nullptr ||
        action->GetType() != Rml::Variant::STRING) {
        return;
    }

    actions_.push_back(std::format("{}:{}", action->GetReference<Rml::String>(), value));
}

void PageEvents::sound_press(Rml::Element& element) {
    const Rml::Element* control = focusable(&element);
    if (control != nullptr && (takes_text(*control) || slider(*control))) {
        return;
    }

    if (!sound_named(element) && control != nullptr) {
        sounds_.push_back(ui::Sound::CLICK);
    }
}

bool PageEvents::sound_named(const Rml::Element& element) {
    for (const Rml::Element* around = &element; around != nullptr; around = around->GetParentNode()) {
        const Rml::Variant* named = around->GetAttribute(SOUND);
        if (named == nullptr || named->GetType() != Rml::Variant::STRING) {
            continue;
        }

        const Rml::String& name = named->GetReference<Rml::String>();
        if (const auto sound = ui::sound_named(name)) {
            sounds_.push_back(*sound);
        } else {
            spdlog::warn("a page names the sound {}, which is none", name);
        }

        return true;
    }

    return false;
}

void PageEvents::input_starts(Rml::Element* focused) {
    focused_ = focused != nullptr ? focused->GetObserverPtr() : Rml::ObserverPtr<Rml::Element>();
    sounds_before_ = sounds_.size();
    in_input_ = true;
}

void PageEvents::input_ends(const Rml::Element* now) {
    in_input_ = false;
    // An element freed since is no longer there to compare with.
    const Rml::Element* before = focused_.get();
    focused_ = Rml::ObserverPtr<Rml::Element>();
    // A press gives RmlUi's focus to any element, and the page itself has it
    // while nothing else has: neither is a control.
    if (now == nullptr || now == before || !control(*now) || takes_text(*now)) {
        return;
    }

    // Ahead of the sound of the press that moved it.
    const std::size_t at = std::min(sounds_before_, sounds_.size());
    sounds_.insert(std::next(sounds_.begin(), static_cast<std::ptrdiff_t>(at)), ui::Sound::HOVER);
}

void PageEvents::place_caret() {
    auto* field = dynamic_cast<Rml::ElementFormControlInput*>(caret_.get());
    caret_.reset();
    if (field != nullptr) {
        field->SetSelectionRange(std::numeric_limits<int>::max(), std::numeric_limits<int>::max());
    }
}

void PageEvents::caret_after_text(Rml::Element* field) {
    if (field != nullptr && takes_text(*field)) {
        caret_ = field->GetObserverPtr();
    }
}

std::vector<std::string> PageEvents::take_actions() { return std::exchange(actions_, {}); }

std::vector<ui::Sound> PageEvents::take_sounds() { return std::exchange(sounds_, {}); }

std::vector<std::string> PageEvents::take_shows() { return std::exchange(shows_, {}); }

}  // namespace wh::rmlui
