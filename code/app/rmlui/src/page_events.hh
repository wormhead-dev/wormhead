// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/ui/sound.hh>

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/ObserverPtr.h>

#include <cstddef>
#include <string>
#include <vector>

namespace wh::rmlui {

// Whether RmlUi edits the element as text: a text area, or an input whose
// type is no other control's, a slider's or a box's.
[[nodiscard]] bool takes_text(const Rml::Element& element);

// Listens to the pages. A click, or Enter or Space on the focused element,
// asks for the `action` of the element under it or of the nearest one around
// it that has one; an empty one asks for nothing. A press inside a focusable
// element focuses that element.
//
// On a page that takes the focus, the mouse over a focusable element other
// than a text field focuses it, so the mouse and the keys point at one
// element at a time. The mouse leaving the element it focused gives the focus
// back to the page, so nothing is lit, and the next arrow focuses that
// element again.
//
// A slider, an input of type range, moved by Left and Right or by the mouse
// asks for its own `action` with the whole number it moved to after a colon:
// "settings:sound:ui_music:55". A click on it asks for nothing more, and nor
// does a move past either end or a value its page's model gives it.
//
// A field for text with an `action` asks for it with its text after a colon
// at each change the player makes: "host:name:Ola". Enter in one with a
// `send-action` and some text sends the text: it asks for that action the
// same way, "lobby:send:hello", and the field empties, which it doesn't ask
// for as a change. Enter changes nothing else.
//
// A stepper, a control with a `step-left` or `step-right` naming an action,
// keeps the focus on Left and Right: each asks for the action it names, with
// a click, or for nothing when it names none, at that end of the stepper's
// values. When neither names an action, as on a bound control that cannot step
// right now, Left and Right leave it alone and move the focus.
//
// On every page a press sounds, as the left button, Enter or Space goes
// down: the `sound` of the element pressed or of the nearest one around it
// that names one, or else a click when it is a control, an element the keys
// can focus. The focus coming onto a control sounds a hover, ahead of the
// press that moved it there. A field for text and a slider are silent as
// they are pressed, as is the page around the controls.
//
// F5, or a gamepad's Y, presses the page's element marked `extra`, its foot
// hint, with the hint's `sound`, or a click: it asks for the hint's
// `action`; F6, or X, the one marked `alternate`; F7, or the gamepad's Menu
// button, the one marked `menu`. While its page's model
// hides the hint, or on a page without one, they do nothing and go on to the
// game. In a field for text they press only a hint marked `in-field`, ahead
// of the field, as they type nothing (HintKeys); any other hint they leave
// alone there, and the field keeps the key. A
// hint is no control, so a click on it sounds only with a `sound` of its own.
// A right click on a control with an `alternate-action` focuses it and asks
// for that action, with the control's `sound`, or a click; an empty one asks
// for nothing. A middle click, the wheel's, does the same with its
// `middle-action`, always with a click: it asks something of the page
// around the control, not of the control itself. RmlUi's middle button
// starts a scroll of the list under it, which follows the pointer until the
// next click, or while the button is held until its release; anywhere on a
// page, a middle press starts none.
//
// An element that takes the focus asks for its `focus-shows`, which names a
// text of a data model and what it becomes: "settings.about=ui-audio". One
// that loses it asks for its `blur-shows` the same way, before the next
// element asks for its own, so the text can go back to what shows with no
// control lit: "lobby.about=". One whose `focus-shows` changes while it keeps
// the focus, as its page's values change under it, asks for the new one, and
// so does one that gains one. An empty one, as a bound one can be, names
// none.
// While it has the focus, each element around it marked `focus-lights` has
// the class "lit", so a row can light with the control in it, its page has
// the class "on-stepper" while the focused control can step, and its page has
// "on-action-hint" while the focused control names an `action-hint` with a
// non-empty `action` or `send-action`, updating `[action-hint-target]` and
// `[action-hint-label]`.
class PageEvents final : public Rml::EventListener {
public:
    void ProcessEvent(Rml::Event& event) override;

    // The actions asked for since the last call, in order.
    [[nodiscard]] std::vector<std::string> take_actions();
    // The sounds asked for since the last call, in order.
    [[nodiscard]] std::vector<ui::Sound> take_sounds();
    // Whether `key` pressed the hint of the page of `element` it presses: F5
    // the one marked `extra`, F6 `alternate` and F7 `menu`.
    [[nodiscard]] bool press_hint(const Rml::Element& element, int key);

    // The `focus-shows` and `blur-shows` asked for since the last call, in
    // order.
    [[nodiscard]] std::vector<std::string> take_shows();
    // An event the interface is given starts, with the focus on `focused`.
    void input_starts(Rml::Element* focused);
    // It has ended, with the focus on `now`.
    void input_ends(const Rml::Element* now);
    // A field for text that took the focus since has its caret after its
    // text, where the player types on. RmlUi keeps a field's caret where it
    // was, at its start at first, and moves it only once the field has the
    // focus, after the event that gave it. A field given the focus by a
    // press keeps its caret where it was pressed.
    void place_caret();
    // `field`, if it is a field for text, has its caret placed so too, at the
    // next place_caret.
    void caret_after_text(Rml::Element* field);
    // Lights each element marked `focus-lights` around `focused`, and puts
    // out the ones lit before that aren't; also updates the page's
    // "on-stepper" and "on-action-hint" state for `focused`.
    void light_around(Rml::Element* focused);
    // Updates the page's "on-stepper" class for `focused`, returning whether
    // it changed (for example when bound step attributes change while focus
    // stays on the control).
    [[nodiscard]] bool light_stepper(Rml::Element* focused);
    // Updates the page's "on-action-hint" class, `[action-hint-target]` id,
    // and `[action-hint-label]` text for `focused`, returning whether anything
    // changed.
    [[nodiscard]] bool light_action_hint(Rml::Element* focused);
    // Whether `focused` has another `focus-shows` than the one it asked for
    // as it took the focus, or since, which it asks for now. One it gains
    // counts too.
    [[nodiscard]] bool ask_changed_shows(Rml::Element* focused);

private:
    // The element's `focus-shows` or `blur-shows`, by `attribute`, if it
    // names one.
    void ask_shows(const Rml::Element& element, const char* attribute);
    void point_at(Rml::Element& element);
    void leave(Rml::Element& element);
    // Whether the key went to lighting the element the mouse left.
    bool light_left(const Rml::Event& key);
    // The element the mouse left takes the focus again, on a press of `on`
    // while no control on its page has the focus.
    void relight_left(Rml::Element& on);
    // Whether the key went to stepping the stepper with the focus.
    bool step(Rml::Element& element, int key);
    void press(Rml::Element& element);
    void click(Rml::Element& element);
    // Whether the page had an action to ask for in its hint `selector` finds.
    bool extra(const Rml::Element& element, const char* selector);
    // A right or middle click: the control's action `attribute` names, if
    // it names one.
    void button_click(Rml::Element& element, const char* attribute, bool own_sound);
    // A field for text with an action asks for it with the text typed in
    // after a ':', at each change the player makes; Enter for its
    // send-action.
    void type(Rml::Element& element, const Rml::Event& change);
    void slide(const Rml::Element& element, const Rml::Event& change);
    void sound_press(Rml::Element& element);
    // Whether `element`, or the nearest element around it, names a `sound`,
    // which is asked for when it is one.
    bool sound_named(const Rml::Element& element);

    std::vector<std::string> actions_;
    std::vector<ui::Sound> sounds_;
    std::vector<std::string> shows_;
    // The element that took the focus last, or had it as the page last
    // changed, and the `focus-shows` it asked for: none when it named none.
    Rml::ObserverPtr<Rml::Element> shown_by_;
    Rml::String focus_shown_;
    // The elements `light_around` lit last, and the pages with "on-stepper" and
    // "on-action-hint".
    std::vector<Rml::ObserverPtr<Rml::Element>> lit_;
    Rml::ObserverPtr<Rml::Element> stepper_page_;
    Rml::ObserverPtr<Rml::Element> action_hint_page_;
    Rml::ObserverPtr<Rml::Element> action_hint_target_;
    Rml::String action_hint_default_id_;
    // The element the mouse last took the focus from as it left it.
    Rml::ObserverPtr<Rml::Element> left_;
    // The focus as the event the interface is given started, which the
    // event may free, and how many sounds were asked for before it.
    Rml::ObserverPtr<Rml::Element> focused_;
    std::size_t sounds_before_ = 0;
    // Whether the interface is given an event: a slider moves by the
    // player's hand only then.
    bool in_input_ = false;
    // The field for text that took the focus last, for `place_caret`.
    Rml::ObserverPtr<Rml::Element> caret_;
};

}  // namespace wh::rmlui
