// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/rmlui/ui.hh>

#include <files.hh>
#include <hint_glyph_instancer.hh>
#include <hint_keys.hh>
#include <page_events.hh>
#include <page_scale.hh>
#include <renderer.hh>
#include <rml_input.hh>
#include <system.hh>

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataTypes.h>
#include <RmlUi/Core/DataVariable.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/ID.h>
#include <RmlUi/Core/ObserverPtr.h>
#include <RmlUi/Core/ScrollTypes.h>
#include <RmlUi/Core/StringUtilities.h>
#include <RmlUi/Core/Types.h>
#include <RmlUi/Core/Variant.h>

#include <SDL3/SDL_gpu.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::rmlui {

namespace {

constexpr const char* CONTEXT_NAME = "main";
constexpr std::size_t RGBA_BYTES = 4;
// What a page's text may have around its words.
constexpr const char* SPACES = " \t\n";

// The samples a pixel the interface asks for, so its shapes have soft edges.
// The renderer takes fewer when the GPU has no 4x for the swapchain's format.
constexpr SDL_GPUSampleCount SAMPLE_COUNT = SDL_GPU_SAMPLECOUNT_4;

int samples_a_pixel(SDL_GPUSampleCount count) {
    switch (count) {
    case SDL_GPU_SAMPLECOUNT_2:
        return 2;
    case SDL_GPU_SAMPLECOUNT_4:
        return 4;
    case SDL_GPU_SAMPLECOUNT_8:
        return 8;
    default:
        return 1;
    }
}

std::string utf8(const std::filesystem::path& path) {
    const std::u8string units = path.u8string();
    std::string text;
    std::ranges::transform(units, std::back_inserter(text), [](char8_t unit) { return static_cast<char>(unit); });
    return text;
}

// The layers in order, over the 0 of RmlUi's own root. A page with a
// z-index stays in its layer when it takes the focus.
int z_index(PageLayer layer) { return std::to_underlying(layer) + 1; }

bool takes_focus(PageLayer layer) { return layer == PageLayer::MENU || layer == PageLayer::DIALOG; }

// The element a page's body names in `open-focus` takes the focus. That's for
// a page whose main button is in a template it shares, where `autofocus`
// would mark it on every page.
void focus_named(Rml::ElementDocument& page) {
    const Rml::Variant* id = page.GetAttribute("open-focus");
    if (id == nullptr || id->GetType() != Rml::Variant::STRING) {
        return;
    }

    // Several names, space apart, are in order of preference: the first
    // that takes the focus gets it, as a page opened while a window covers
    // its main button has the window's button named after it.
    const Rml::String& names = id->GetReference<Rml::String>();
    Rml::StringList list;
    Rml::StringUtilities::ExpandString(list, names, ' ');
    for (const Rml::String& name : list) {
        Rml::Element* named = page.GetElementById(name);
        if (named == nullptr) {
            spdlog::warn("the page {} names no element {} to take the focus", page.GetSourceURL(), name);
            continue;
        }

        if (named->Focus(true)) {
            return;
        }

        if (&name == &list.back()) {
            spdlog::warn("the element {} the page {} names can't take the focus", name, page.GetSourceURL());
        }
    }
}

struct Page {
    Rml::ElementDocument* document = nullptr;
    PageLayer layer = PageLayer::HUD;
    // The element that had the focus as the page opened and took it, while
    // it lives.
    Rml::ObserverPtr<Rml::Element> focus_before;
};

// A data model's values, which its bindings read where they are, and the
// handle that tells RmlUi one changed.
struct Model {
    Rml::DataModelHandle handle;
    PageValues values;
};

// What RmlUi's bindings read for a switch or a text. A list is read through
// its definitions.
void read(const PageValue& value, Rml::Variant& into) {
    if (const auto* flag = std::get_if<bool>(&value)) {
        into = *flag;
    } else if (const auto* text = std::get_if<std::string>(&value)) {
        into = *text;
    }
}

// A row's field as RmlUi's bindings read it.
class FieldDefinition final : public Rml::VariableDefinition {
public:
    FieldDefinition() : Rml::VariableDefinition(Rml::DataVariableType::Scalar) {}

    bool Get(void* ptr, Rml::Variant& variant) override {
        std::visit([&variant](const auto& held) { variant = held; }, *static_cast<const PageField*>(ptr));
        return true;
    }
};

// A row, whose fields the bindings read by name.
class RowDefinition final : public Rml::VariableDefinition {
public:
    explicit RowDefinition(FieldDefinition& field)
        : Rml::VariableDefinition(Rml::DataVariableType::Struct)
        , field_(&field) {}

    Rml::DataVariable Child(void* ptr, const Rml::DataAddressEntry& address) override {
        PageFields& fields = *static_cast<PageFields*>(ptr);
        const auto found = fields.find(address.name);
        if (found == fields.end()) {
            spdlog::warn("a page reads a row's field {}, which the row doesn't have", address.name);
            return {};
        }

        return {field_, &found->second};
    }

private:
    FieldDefinition* field_;
};

// A field of a row past its list's end: empty.
class AbsentFieldDefinition final : public Rml::VariableDefinition {
public:
    AbsentFieldDefinition() : Rml::VariableDefinition(Rml::DataVariableType::Scalar) {}

    bool Get(void* /*ptr*/, Rml::Variant& variant) override {
        variant = Rml::String();
        return true;
    }
};

// A row past its list's end. RmlUi reads one when a list got shorter: a
// row's own bindings may update before `data-for` takes its element away.
class AbsentRowDefinition final : public Rml::VariableDefinition {
public:
    explicit AbsentRowDefinition(AbsentFieldDefinition& field)
        : Rml::VariableDefinition(Rml::DataVariableType::Struct)
        , field_(&field) {}

    Rml::DataVariable Child(void* /*ptr*/, const Rml::DataAddressEntry& /*address*/) override {
        return {field_, nullptr};
    }

private:
    AbsentFieldDefinition* field_;
};

// A list, whose rows `data-for` reads by index, and its `size`.
class RowsDefinition final : public Rml::VariableDefinition {
public:
    RowsDefinition(RowDefinition& row, AbsentRowDefinition& absent)
        : Rml::VariableDefinition(Rml::DataVariableType::Array)
        , row_(&row)
        , absent_(&absent) {}

    int Size(void* ptr) override { return static_cast<int>(static_cast<const PageRows*>(ptr)->size()); }

    Rml::DataVariable Child(void* ptr, const Rml::DataAddressEntry& address) override {
        PageRows& rows = *static_cast<PageRows*>(ptr);
        const int size = static_cast<int>(rows.size());
        if (address.index >= 0 && address.index < size) {
            return {row_, &rows.at(static_cast<std::size_t>(address.index))};
        }

        if (address.index >= size) {
            return {absent_, nullptr};
        }

        if (address.name == "size") {
            return Rml::MakeLiteralIntVariable(size);
        }

        spdlog::warn("a page reads {} of a list, which has rows and a size", address.name);
        return {};
    }

private:
    RowDefinition* row_;
    AbsentRowDefinition* absent_;
};

// A field's name as the bindings can read it after a row's: letters, digits
// and underscores, a letter first.
bool readable(std::string_view name) {
    const auto letter = [](char unit) { return (unit >= 'a' && unit <= 'z') || (unit >= 'A' && unit <= 'Z'); };
    const auto digit = [](char unit) { return unit >= '0' && unit <= '9'; };
    return !name.empty() && letter(name.front()) &&
           std::ranges::all_of(name, [&](char unit) { return letter(unit) || digit(unit) || unit == '_'; });
}

// The first of a list's field names the bindings can't read.
std::optional<std::string> unreadable_field(const PageValue& value) {
    const auto* rows = std::get_if<PageRows>(&value);
    if (rows == nullptr) {
        return std::nullopt;
    }

    for (const PageFields& row : *rows) {
        for (const auto& [name, field] : row) {
            if (!readable(name)) {
                return name;
            }
        }
    }

    return std::nullopt;
}

// Sets the texts the elements that lost and took the focus name in
// `blur-shows` and `focus-shows`, "model.name=text", in order, adding each
// one set to `shown`, and lights the rows around `focused`, where the focus
// is now.
void show_focused(UI& ui, PageEvents& events, Rml::Element* focused, std::vector<ShownText>& shown) {
    events.light_around(focused);
    for (const std::string& shows : events.take_shows()) {
        const std::size_t dot = shows.find('.');
        const std::size_t equals = shows.find('=');
        if (dot == std::string::npos || equals == std::string::npos || equals < dot) {
            spdlog::warn("a page's focus-shows {} names no model's value", shows);
            continue;
        }

        ShownText text{.model = shows.substr(0, dot),
                       .name = shows.substr(dot + 1, equals - dot - 1),
                       .text = shows.substr(equals + 1)};
        if (const auto set = ui.set_value(text.model, text.name, text.text); !set) {
            spdlog::warn("a page's focus-shows {} sets nothing: {}", shows, set.error());
            continue;
        }

        shown.push_back(std::move(text));
    }
}

// The element with the focus asks again for its `focus-shows` when the
// values its page was just given changed it, and the page takes the text it
// sets.
void show_changed(UI& ui, PageEvents& events, Rml::Context& context, std::vector<ShownText>& shown) {
    Rml::Element* focused = context.GetFocusElement();
    const bool shows = events.ask_changed_shows(focused);
    const bool stepped = events.light_stepper(focused);
    const bool action_hinted = events.light_action_hint(focused);
    if (shows) {
        show_focused(ui, events, focused, shown);
    }

    if (shows || stepped || action_hinted) {
        context.Update();
    }
}

// Whether the style takes `element` out (display: none), or takes out an
// element around it: one taken out keeps the box it last had.
bool taken_out(Rml::Element& element) {
    for (Rml::Element* around = &element; around != nullptr; around = around->GetParentNode()) {
        if (around->GetDisplay() == Rml::Style::Display::None) {
            return true;
        }
    }

    return false;
}

// The element `id` names on the page shown by `name` in `pages`, unless the
// style takes it out.
Rml::Element* laid_out(const std::map<std::string, Page, std::less<>>& pages, std::string_view name,
                       std::string_view id) {
    const auto page = pages.find(name);
    if (page == pages.end()) {
        return nullptr;
    }

    Rml::Element* element = page->second.document->GetElementById(Rml::String(id));
    return element == nullptr || taken_out(*element) ? nullptr : element;
}

// The words `element` shows, onto `words`: the text of each element in it
// that the style doesn't take out, each trimmed, a space between two.
void add_words(Rml::Element& element, std::string& words) {
    if (element.GetDisplay() == Rml::Style::Display::None) {
        return;
    }

    if (const auto* text = dynamic_cast<const Rml::ElementText*>(&element)) {
        const Rml::String& said = text->GetText();
        const std::size_t first = said.find_first_not_of(SPACES);
        if (first != Rml::String::npos) {
            const std::size_t last = said.find_last_not_of(SPACES);
            words += words.empty() ? "" : " ";
            words += said.substr(first, last - first + 1);
        }
    }

    for (int child = 0; child < element.GetNumChildren(); ++child) {
        add_words(*element.GetChild(child), words);
    }
}

}  // namespace

// RmlUi keeps pointers to the interfaces and to each font's bytes until it
// shuts down, so they live here, where moving the UI doesn't move them.
struct UI::State {
    State(const sdl::GpuDevice& device, const sdl::Swapchain& swapchain)
        : system(swapchain.get())
        , renderer(device.get(), swapchain.get(), SAMPLE_COUNT) {}

    ~State() {
        if (started) {
            Rml::Shutdown();
        }

        // After RmlUi, which releases its meshes and textures through it.
        renderer.Shutdown();
    }

    // While a page on MENU or DIALOG is shown, the game hears nothing but
    // releases.
    [[nodiscard]] bool holds_input() const {
        return std::ranges::any_of(pages, [](const auto& shown) { return takes_focus(shown.second.layer); });
    }

    // The dp unit's size for the context's size and the scale set.
    void rescale() {
        const Rml::Vector2i size = context->GetDimensions();
        context->SetDensityIndependentPixelRatio(page_scale({.width = size.x, .height = size.y}, pixels_a_dp));
    }

    System system;
    Files files;
    PageEvents events;
    HintKeys hint_keys{events};
    Renderer renderer;
    std::vector<std::vector<Rml::byte>> fonts;
    bool started = false;
    Rml::Context* context = nullptr;
    std::optional<float> pixels_a_dp;
    std::map<std::string, Page, std::less<>> pages;
    // The classes every page's body has, as set_page_class gives them.
    std::set<std::string, std::less<>> page_classes;
    // The caps `<hint-glyph key="..."/>` expands to.
    HintGlyphInstancer::GlyphMap hint_glyphs;
    HintGlyphInstancer hint_glyph_instancer{hint_glyphs};
    // How the bindings read a list, its rows and their fields.
    FieldDefinition field;
    RowDefinition row{field};
    AbsentFieldDefinition absent_field;
    AbsentRowDefinition absent_row{absent_field};
    RowsDefinition rows{row, absent_row};
    // Kept while RmlUi has them, so their bindings read their values where
    // they are.
    std::map<std::string, Model, std::less<>> models;
    // The texts focus-shows set, for take_shown.
    std::vector<ShownText> shown_texts;
};

UI::UI(std::unique_ptr<State> state) : state_(std::move(state)) {}

UI::UI(UI&& other) noexcept = default;

UI::~UI() = default;

std::expected<UI, std::string> UI::create(const sdl::GpuDevice& device, const sdl::Swapchain& swapchain) {
    const auto size = sdl::pixel_size(swapchain);
    if (!size) {
        return std::unexpected(size.error());
    }

    auto state = std::make_unique<State>(device, swapchain);
    Rml::SetSystemInterface(&state->system);
    Rml::SetFileInterface(&state->files);
    Rml::SetRenderInterface(&state->renderer);
    if (!Rml::Initialise()) {
        return std::unexpected("RmlUi didn't start");
    }

    state->started = true;
    Rml::Factory::RegisterElementInstancer("hint-glyph", &state->hint_glyph_instancer);
    state->context = Rml::CreateContext(CONTEXT_NAME, Rml::Vector2i(size->width, size->height));
    if (state->context == nullptr) {
        return std::unexpected("RmlUi made no context");
    }

    // RCSS's dp unit grows with the window; its px unit stays a pixel.
    state->rescale();
    spdlog::info("RmlUi {}, {}x MSAA", Rml::GetVersion(), samples_a_pixel(state->renderer.GetSampleCount()));
    return UI(std::move(state));
}

std::expected<void, std::string> UI::load_font(const std::filesystem::path& file) {
    // Read here, not by RmlUi's file reader, whose C file calls can't open
    // every path Windows can.
    std::ifstream stream(file, std::ios::binary);
    const std::string contents{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    if (contents.empty()) {
        return std::unexpected(std::format("no font in {}", utf8(file)));
    }

    // Kept even when RmlUi refuses them, as it may hold some of their faces.
    std::vector<Rml::byte>& kept = state_->fonts.emplace_back(contents.size());
    std::ranges::transform(contents, kept.begin(), [](char unit) { return static_cast<Rml::byte>(unit); });
    // With no family given, RmlUi takes the face's own family and style.
    if (!Rml::LoadFontFace(kept, "", Rml::Style::FontStyle::Normal)) {
        return std::unexpected(std::format("RmlUi can't read the font in {}", utf8(file)));
    }

    return {};
}

std::expected<void, std::string> UI::add_model(std::string_view model, const PageValues& values) {
    State& state = *state_;
    if (state.models.contains(model)) {
        return std::unexpected(std::format("a data model {} is there already", model));
    }

    for (const auto& [name, value] : values) {
        if (const auto field = unreadable_field(value)) {
            return std::unexpected(
                std::format("RmlUi can't name a field {} in the rows of {} in the data model {}", *field, name, model));
        }
    }

    Rml::DataModelConstructor constructor = state.context->CreateDataModel(Rml::String(model));
    if (!constructor) {
        return std::unexpected(std::format("RmlUi made no data model {}", model));
    }

    const auto made = state.models.try_emplace(std::string(model), Model{.handle = {}, .values = values}).first;
    for (auto& [name, value] : made->second.values) {
        PageValue* held = &value;
        auto* rows = std::get_if<PageRows>(held);
        const bool bound = rows != nullptr
                               ? constructor.BindCustomDataVariable(name, Rml::DataVariable(&state.rows, rows))
                               : constructor.BindFunc(name, [held](Rml::Variant& into) { read(*held, into); });
        if (!bound) {
            // Before the erase, which takes the name with it.
            std::string error = std::format("RmlUi can't name a value {} in the data model {}", name, model);
            state.context->RemoveDataModel(Rml::String(model));
            state.models.erase(made);
            return std::unexpected(std::move(error));
        }
    }

    made->second.handle = constructor.GetModelHandle();
    return {};
}

std::expected<void, std::string> UI::set_value(std::string_view model, std::string_view name, const PageValue& value) {
    const auto found = state_->models.find(model);
    if (found == state_->models.end()) {
        return std::unexpected(std::format("no data model {}", model));
    }

    Model& changed = found->second;
    const auto held = changed.values.find(name);
    if (held == changed.values.end()) {
        return std::unexpected(std::format("the data model {} has no value {}", model, name));
    }

    if (held->second.index() != value.index()) {
        return std::unexpected(std::format("the data model {}'s value {} is of another type", model, name));
    }

    if (const auto field = unreadable_field(value)) {
        return std::unexpected(
            std::format("RmlUi can't name a field {} in the rows of {} in the data model {}", *field, name, model));
    }

    if (held->second != value) {
        held->second = value;
        changed.handle.DirtyVariable(held->first);
    }

    return {};
}

std::expected<void, std::string> UI::set_picture(std::string_view name, Picture&& picture) {
    const auto pixels =
        static_cast<std::size_t>(std::max(0, picture.width)) * static_cast<std::size_t>(std::max(0, picture.height));
    if (pixels == 0 || picture.rgba.size() != pixels * RGBA_BYTES) {
        return std::unexpected(std::format("the picture {} is {} x {} with {} bytes", name, picture.width,
                                           picture.height, picture.rgba.size()));
    }

    state_->renderer.set_picture(name, std::move(picture));
    // RmlUi loads the texture again as it next draws it.
    Rml::ReleaseTexture(std::format("{}{}", PICTURE_SOURCE, name), &state_->renderer);
    return {};
}

std::expected<void, std::string> UI::show(std::string_view name, const std::filesystem::path& file, PageLayer layer) {
    State& state = *state_;
    // With forward slashes, RmlUi finds what the page links next to it.
    Rml::ElementDocument* page = state.context->LoadDocument(utf8(file.generic_u8string()));
    if (page == nullptr) {
        return std::unexpected(std::format("RmlUi can't read the page {}", utf8(file)));
    }

    hide(name);
    // A key presses what has the focus on any page, and moves a slider; the
    // mouse moves the focus only on a page that takes it.
    page->AddEventListener(Rml::EventId::Mousedown, &state.events);
    page->AddEventListener(Rml::EventId::Click, &state.events);
    page->AddEventListener(Rml::EventId::Keydown, &state.events);
    // The hints' keys on the way down, before a field for text keeps them.
    page->AddEventListener(Rml::EventId::Keydown, &state.hint_keys, true);
    page->AddEventListener(Rml::EventId::Change, &state.events);
    // The focus and blur events go to the elements that take and lose the
    // focus alone, which the page hears on the way down.
    page->AddEventListener(Rml::EventId::Focus, &state.events, true);
    page->AddEventListener(Rml::EventId::Blur, &state.events, true);
    if (takes_focus(layer)) {
        page->AddEventListener(Rml::EventId::Mouseover, &state.events);
        page->AddEventListener(Rml::EventId::Mouseout, &state.events);
    }

    for (const std::string& page_class : state.page_classes) {
        page->SetClass(page_class, true);
    }

    page->SetProperty(Rml::PropertyId::ZIndex, Rml::Property(z_index(layer), Rml::Unit::NUMBER));
    Rml::Element* focus_before = takes_focus(layer) ? state.context->GetFocusElement() : nullptr;
    page->Show(layer == PageLayer::DIALOG ? Rml::ModalFlag::Modal : Rml::ModalFlag::None,
               takes_focus(layer) ? Rml::FocusFlag::Auto : Rml::FocusFlag::None);
    if (takes_focus(layer)) {
        focus_named(*page);
    }

    state.pages.insert_or_assign(std::string(name),
                                 Page{.document = page,
                                      .layer = layer,
                                      .focus_before = focus_before != nullptr ? focus_before->GetObserverPtr()
                                                                              : Rml::ObserverPtr<Rml::Element>()});
    show_focused(*this, state.events, state.context->GetFocusElement(), state.shown_texts);
    return {};
}

void UI::hide(std::string_view name) {
    State& state = *state_;
    const auto shown = state.pages.find(name);
    if (shown == state.pages.end()) {
        return;
    }

    // A page that has the focus as it closes gives it back to the element
    // that had it before: RmlUi does that itself only for a page whose own
    // element had it, not for one with nothing to focus, as the Please wait
    // box. That element may name a text to show.
    Rml::Element* focused = state.context->GetFocusElement();
    const bool had_focus = focused != nullptr && focused->GetOwnerDocument() == shown->second.document;
    Rml::ObserverPtr<Rml::Element> before = std::move(shown->second.focus_before);
    shown->second.document->Close();
    state.pages.erase(shown);
    const auto still_shown = [&state](const Rml::Element& element) {
        return std::ranges::any_of(
            state.pages, [&element](const auto& page) { return page.second.document == element.GetOwnerDocument(); });
    };
    if (had_focus && before && still_shown(*before.get())) {
        before->Focus();
    }

    show_focused(*this, state.events, state.context->GetFocusElement(), state.shown_texts);
}

void UI::set_page_class(std::string_view name, bool on) {
    State& state = *state_;
    const Rml::String named(name);
    if (on) {
        state.page_classes.insert(named);
    } else {
        state.page_classes.erase(named);
    }

    for (const auto& [shown, page] : state.pages) {
        page.document->SetClass(named, on);
    }
}

void UI::add_hint_glyph(std::string_view name, HintGlyph glyph) {
    state_->hint_glyphs.insert_or_assign(std::string(name), std::move(glyph));
}

bool UI::focus(std::string_view name, std::string_view id) {
    State& state = *state_;
    const auto page = state.pages.find(name);
    if (page == state.pages.end()) {
        return false;
    }

    Rml::Element* element = page->second.document->GetElementById(Rml::String(id));
    if (element == nullptr || !element->Focus(true)) {
        return false;
    }

    element->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
    show_focused(*this, state.events, element, state.shown_texts);
    return true;
}

std::string UI::focused(std::string_view name) const {
    const State& state = *state_;
    const auto page = state.pages.find(name);
    if (page == state.pages.end()) {
        return {};
    }

    const Rml::Element* element = page->second.document->GetContext()->GetFocusElement();
    if (element == nullptr || element == page->second.document ||
        element->GetOwnerDocument() != page->second.document) {
        return {};
    }

    return element->GetId();
}

std::optional<PageBox> UI::box(std::string_view name, std::string_view id) const {
    Rml::Element* element = laid_out(state_->pages, name, id);
    if (element == nullptr) {
        return std::nullopt;
    }

    // Each edge at its nearest pixel, as the page draws it.
    const Rml::Vector2f corner = element->GetAbsoluteOffset(Rml::BoxArea::Content);
    const Rml::Vector2f far = corner + element->GetBox().GetSize(Rml::BoxArea::Content);
    const int left = static_cast<int>(std::lround(corner.x));
    const int top = static_cast<int>(std::lround(corner.y));
    return PageBox{.left = left,
                   .top = top,
                   .width = static_cast<int>(std::lround(far.x)) - left,
                   .height = static_cast<int>(std::lround(far.y)) - top};
}

std::optional<std::string> UI::text_of(std::string_view name, std::string_view id) const {
    Rml::Element* element = laid_out(state_->pages, name, id);
    if (element == nullptr) {
        return std::nullopt;
    }

    std::string words;
    add_words(*element, words);
    return words;
}

std::optional<std::string> UI::cursor_of(std::string_view name, std::string_view id) const {
    const Rml::Element* element = laid_out(state_->pages, name, id);
    if (element == nullptr) {
        return std::nullopt;
    }

    return element->GetComputedValues().cursor();
}

std::vector<std::string> UI::take_actions() { return state_->events.take_actions(); }

std::vector<ShownText> UI::take_shown() { return std::exchange(state_->shown_texts, {}); }

std::vector<ui::Sound> UI::take_sounds() { return state_->events.take_sounds(); }

void UI::update(const sdl::PixelSize& size) {
    State& state = *state_;
    // The pages follow the window as it's resized.
    const Rml::Vector2i dimensions(size.width, size.height);
    if (state.context->GetDimensions() != dimensions) {
        state.context->SetDimensions(dimensions);
        state.rescale();
    }

    state.context->Update();
    show_changed(*this, state.events, *state.context, state.shown_texts);
    state.events.place_caret();
}

void UI::refresh() {
    State& state = *state_;
    state.context->Update();
    show_changed(*this, state.events, *state.context, state.shown_texts);
    state.events.place_caret();
}

void UI::draw(const sdl::CommandBuffer& buffer, const sdl::SwapchainTexture& texture) {
    State& state = *state_;
    state.renderer.BeginFrame(buffer.get(), texture.texture, texture.width, texture.height);
    state.context->Render();
    state.renderer.EndFrame();
}

bool UI::apply(const ui::Event& event) {
    State& state = *state_;
    // What is typed goes after the text of a field given the focus since.
    state.events.place_caret();
    state.events.input_starts(state.context->GetFocusElement());
    const bool used = std::visit([&state](const auto& happened) { return process(*state.context, happened); }, event);
    state.events.input_ends(state.context->GetFocusElement());
    show_focused(*this, state.events, state.context->GetFocusElement(), state.shown_texts);
    return used || holds_input();
}

bool UI::holds_input() const { return state_->holds_input(); }

bool UI::shows(PageLayer layer) const {
    return std::ranges::any_of(state_->pages, [layer](const auto& shown) { return shown.second.layer == layer; });
}

void UI::caret_after_text() { state_->events.caret_after_text(state_->context->GetFocusElement()); }

bool UI::text_field_focused() const {
    const Rml::Element* focus = state_->context->GetFocusElement();
    return focus != nullptr && takes_text(*focus);
}

void UI::set_scale(std::optional<float> pixels_a_dp) {
    state_->pixels_a_dp = pixels_a_dp;
    state_->rescale();
}

float UI::scale() const { return state_->context->GetDensityIndependentPixelRatio(); }

}  // namespace wh::rmlui
