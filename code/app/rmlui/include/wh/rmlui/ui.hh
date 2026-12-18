// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/hint_glyph.hh>
#include <wh/rmlui/page_box.hh>
#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/picture.hh>
#include <wh/rmlui/shown_text.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/ui/input.hh>
#include <wh/ui/sound.hh>

#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::rmlui {

namespace test {
struct UIAccess;
}  // namespace test

// The interface, laid out and drawn by RmlUi. RmlUi keeps one state per
// process, so only one UI exists at a time.
class UI {
public:
    // Drawn on the swapchain's window, in the format of its textures, so the
    // window must be claimed for the device first.
    [[nodiscard]] static std::expected<UI, std::string> create(const sdl::GpuDevice& device,
                                                               const sdl::Swapchain& swapchain);

    UI(UI&& other) noexcept;
    UI& operator=(UI&&) = delete;
    ~UI();

    [[nodiscard]] std::expected<void, std::string> load_font(const std::filesystem::path& file);
    // A data model by the name `model`, for the pages whose elements name it
    // in `data-model`, with `values` as its values and the names pages read
    // them by. Made before a page that uses it shows, since RmlUi finds a
    // page's names as it reads the page. A model by that name already, or a
    // name RmlUi can't read, such as one with a space, is an error, and so
    // is such a name of a row's field.
    [[nodiscard]] std::expected<void, std::string> add_model(std::string_view model, const PageValues& values);
    // One of a model's values, which the pages show from their next update;
    // a list is replaced whole. A model or a name add_model didn't make, a
    // value of another type than the one before, or a row's field by a name
    // RmlUi can't read, is an error.
    [[nodiscard]] std::expected<void, std::string> set_value(std::string_view model, std::string_view name,
                                                             const PageValue& value);
    // The picture the pages' images show by the source "picture:" and `name`,
    // from their next draw, in place of the one set before; until one is
    // set they show nothing. A picture whose bytes aren't width * height * 4
    // is an error, and changes nothing.
    [[nodiscard]] std::expected<void, std::string> set_picture(std::string_view name, Picture&& picture);
    // The page in `file` on `layer`, in place of the one shown by that name
    // before. An element on it that takes the focus, as the page opens or
    // after, and names `focus-shows="model.name=text"`, sets that text value
    // of a data model to the text after "=", so the page shows what goes with
    // the lit control; one that names no text value of a model warns. One
    // that loses the focus sets its `blur-shows` the same way, before the
    // next element sets its own. On MENU and DIALOG it opens with the focus on
    // the element its body names by id in `open-focus` (the first of several,
    // space apart, that takes it), or else on the first one marked `autofocus`.
    // While the focused control has a non-empty `action-hint` and a non-empty
    // `action` or `send-action`, its page gets the class "on-action-hint", its
    // `[action-hint-target]` takes `action-hint-id` (or its own id), and its
    // `[action-hint-label]` shows `action-hint`. While the focused control has
    // a non-empty `step-left` or `step-right`, its page gets "on-stepper".
    [[nodiscard]] std::expected<void, std::string> show(std::string_view name, const std::filesystem::path& file,
                                                        PageLayer layer);
    // A name not shown is no page to hide.
    void hide(std::string_view name);
    // Gives the focus to the element `id` names on the page shown by `name`,
    // and scrolls it into view, as the arrows would, with no sound. Whether
    // there is one to take it: the elements a page's lists make are there
    // from the update after their values are set.
    [[nodiscard]] bool focus(std::string_view name, std::string_view id);
    // The id of the element on the page shown by `name` that has the focus;
    // empty when none of its elements has it, or it has no id.
    [[nodiscard]] std::string focused(std::string_view name) const;
    // Where the element `id` names on the page shown by `name` lies, inside
    // its padding, as the last update laid it out, so the app can draw in
    // the room a page keeps for it. None without such an element, and for
    // one the page's style takes out (display: none), or takes out with an
    // element around it.
    [[nodiscard]] std::optional<PageBox> box(std::string_view name, std::string_view id) const;

    // While `on`, every page shown, and every page shown after, has `name`
    // among its body's classes, so its style can follow a state of the app's,
    // such as the device used last.
    void set_page_class(std::string_view name, bool on);
    // Registers `glyph` for `<hint-glyph key="name"/>` elements on pages loaded
    // after, replacing any earlier glyph with the same name.
    void add_hint_glyph(std::string_view name, const HintGlyph& glyph);
    // What the pages asked for since the last call, in order: the `action`
    // attribute of each element clicked or pressed with Enter or Space, or of
    // the nearest element around it that has one. An empty one asks for
    // nothing. A field for text asks for its `action` with its text after a
    // colon as the player changes it. One with a `send-action` sends its
    // text with Enter: it asks for that action the same way, and empties,
    // unless it has `send-keeps`.
    [[nodiscard]] std::vector<std::string> take_actions();
    // The texts the pages' `focus-shows` and `blur-shows` set since the last
    // call, in order, so the app can follow the lit control too.
    [[nodiscard]] std::vector<ShownText> take_shown();
    // The sounds the pages asked for since the last call, in order. A hover
    // as an event moved the focus onto a control. A press's sound as the left
    // button, Enter or Space went down on one: the `sound` attribute of the
    // element pressed or of the nearest one around it, or else a click. A
    // page that opens with its focus asks for none, and a field for text
    // never does.
    [[nodiscard]] std::vector<ui::Sound> take_sounds();

    // Lays the pages out at the frame's size and runs their animations.
    // Unless set_scale fixed it, the pages grow with the frame: a dp is the
    // frame's size over 1280 by 720 dp, by the side that runs out first, and
    // never less than 1x, whatever the system's display scale.
    void update(const sdl::PixelSize& size);
    // The same between frames, at the size the last update gave: the pages
    // show the values set since, so the next event meets them as they are.
    void refresh();
    // Over what the texture already holds, as the last update laid it out.
    void draw(const sdl::CommandBuffer& buffer, const sdl::SwapchainTexture& texture);

    // Whether a page took the event, so it goes no further: a page used it,
    // or holds_input. RmlUi hears every event first, even one a menu holds.
    [[nodiscard]] bool apply(const ui::Event& event);
    // A page on MENU or DIALOG is shown, so the game hears nothing but
    // releases.
    [[nodiscard]] bool holds_input() const;
    // A page on `layer` is shown.
    [[nodiscard]] bool shows(PageLayer layer) const;
    // A field that takes text has the focus, so every key pressed is the
    // field's, even one that is no ui::Key.
    [[nodiscard]] bool text_field_focused() const;
    // The field for text with the focus, if one has it, has its caret after
    // its text from the next update or refresh on, which shows the text its
    // page's model gave it since: the player types on after that text.
    void caret_after_text();
    // The pages' dp unit takes `pixels_a_dp` pixels from now on, but never so
    // many that the frame holds less than 640 by 480 dp; that cap never goes
    // below 1x. With none, it grows with the frame again.
    void set_scale(std::optional<float> pixels_a_dp);
    // The pixels the pages' dp unit takes now.
    [[nodiscard]] float scale() const;

private:
    struct State;

    // The tests read what a page shows through text_of and cursor_of.
    friend struct test::UIAccess;

    explicit UI(std::unique_ptr<State> state);

    // The words the element `id` names on the page shown by `name` shows, as
    // the last update laid it out: the text of each element in it that the
    // style doesn't take out (display: none), a space between two. None
    // without such an element, or for one the page's style takes out, as
    // box() has none.
    [[nodiscard]] std::optional<std::string> text_of(std::string_view name, std::string_view id) const;

    // The cursor's RCSS name over the element `id` names on the page shown
    // by `name`, as its style and the elements around it give it. None as
    // text_of has none.
    [[nodiscard]] std::optional<std::string> cursor_of(std::string_view name, std::string_view id) const;

    std::unique_ptr<State> state_;
};

}  // namespace wh::rmlui
