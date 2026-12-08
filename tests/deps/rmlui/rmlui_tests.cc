// SPDX-License-Identifier: GPL-3.0-or-later
// RmlUi as this project builds it (cmake/RmlUi.cmake): a document laid out
// from its style sheet and drawn through a render interface that keeps what
// it is given, text set in a font FreeType reads, a data model's value in a
// document's text, a click from the context's input, and the debugger over a
// context. WH_RMLUI_FONT names the font, one of RmlUi's own.
#include <catch2/catch_test_macros.hpp>

#include <RmlUi/Core.h>
#include <RmlUi/Debugger.h>

#include <algorithm>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

// The RmlUi release cmake/RmlUi.cmake pins.
constexpr std::string_view PINNED_VERSION = "6.3";
// The context's size in pixels.
constexpr int CONTEXT_WIDTH = 640;
constexpr int CONTEXT_HEIGHT = 480;

// A mesh as RmlUi drew it: its vertices moved to where they were drawn, and
// its texture (0 for none).
struct DrawnMesh {
    std::vector<Rml::Vertex> vertices;
    Rml::TextureHandle texture = 0;
};

// The render interface: keeps every mesh RmlUi compiles, each one it draws,
// and the size of each texture it makes (a font's glyphs). These documents
// load no images, so a texture from a file is refused. A handle is the
// mesh's or texture's index plus 1, as 0 means none.
class RecordingRender final : public Rml::RenderInterface {
public:
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                Rml::Span<const int> /*indices*/) override {
        meshes_.emplace_back(vertices.begin(), vertices.end());
        return meshes_.size();
    }

    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                        Rml::TextureHandle texture) override {
        DrawnMesh drawn{.vertices = meshes_.at(geometry - 1), .texture = texture};
        for (Rml::Vertex& vertex : drawn.vertices) {
            vertex.position += translation;
        }
        drawn_.push_back(std::move(drawn));
    }

    void ReleaseGeometry(Rml::CompiledGeometryHandle /*geometry*/) override {}

    Rml::TextureHandle LoadTexture(Rml::Vector2i& /*texture_dimensions*/, const Rml::String& /*source*/) override {
        return 0;
    }

    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> /*source*/,
                                       Rml::Vector2i source_dimensions) override {
        textures_.push_back(source_dimensions);
        return textures_.size();
    }

    void ReleaseTexture(Rml::TextureHandle /*texture*/) override {}

    void EnableScissorRegion(bool /*enable*/) override {}

    void SetScissorRegion(Rml::Rectanglei /*region*/) override {}

    // The meshes drawn since clear_drawn().
    const std::vector<DrawnMesh>& drawn() const { return drawn_; }

    void clear_drawn() { drawn_.clear(); }

    // The size of each texture made, by its handle less 1.
    const std::vector<Rml::Vector2i>& textures() const { return textures_; }

private:
    std::vector<std::vector<Rml::Vertex>> meshes_;
    std::vector<DrawnMesh> drawn_;
    std::vector<Rml::Vector2i> textures_;
};

// The system interface: a clock that stands still, and RmlUi's errors and
// warnings kept for the test to check.
class RecordingSystem final : public Rml::SystemInterface {
public:
    double GetElapsedTime() override { return 0.0; }

    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override {
        if (type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT || type == Rml::Log::LT_WARNING) {
            problems_.push_back(message);
        }
        return true;
    }

    const std::vector<std::string>& problems() const { return problems_; }

private:
    std::vector<std::string> problems_;
};

// Rml::Initialise with the interfaces set, and Rml::Shutdown, which closes
// the contexts and gives back their meshes and textures.
class Running {
public:
    Running(RecordingSystem& system, RecordingRender& render) {
        Rml::SetSystemInterface(&system);
        Rml::SetRenderInterface(&render);
        REQUIRE(Rml::Initialise());
    }

    ~Running() { Rml::Shutdown(); }

    Running(const Running&) = delete;
    Running& operator=(const Running&) = delete;
    Running(Running&&) = delete;
    Running& operator=(Running&&) = delete;
};

// RmlUi running for one test, the font loaded, with a context of
// CONTEXT_WIDTH x CONTEXT_HEIGHT pixels.
class Session {
public:
    Session() : running_(system_, render_) {
        REQUIRE(Rml::LoadFontFace(WH_RMLUI_FONT));
        context_ = Rml::CreateContext("test", Rml::Vector2i(CONTEXT_WIDTH, CONTEXT_HEIGHT));
        REQUIRE(context_ != nullptr);
    }

    Rml::Context& context() { return *context_; }

    const RecordingRender& render() const { return render_; }

    // RmlUi's errors and warnings so far.
    const std::vector<std::string>& problems() const { return system_.problems(); }

    // `rml` loaded, shown, laid out and drawn.
    Rml::ElementDocument& show(std::string_view rml) {
        Rml::ElementDocument* document = context_->LoadDocumentFromMemory(Rml::String(rml));
        REQUIRE(document != nullptr);
        document->Show();
        draw();
        return *document;
    }

    // The context laid out and drawn again.
    void draw() {
        render_.clear_drawn();
        REQUIRE(context_->Update());
        REQUIRE(context_->Render());
    }

private:
    RecordingSystem system_;
    RecordingRender render_;
    Running running_;
    Rml::Context* context_ = nullptr;
};

// The element of `document` with the id `id`, which must be there.
Rml::Element& element(Rml::ElementDocument& document, const Rml::String& id) {
    Rml::Element* found = document.GetElementById(id);
    REQUIRE(found != nullptr);
    return *found;
}

// A rectangle by its edges.
struct Bounds {
    float left = std::numeric_limits<float>::max();
    float top = std::numeric_limits<float>::max();
    float right = std::numeric_limits<float>::lowest();
    float bottom = std::numeric_limits<float>::lowest();
};

// The smallest rectangle around every vertex of `meshes`.
Bounds bounds(const std::vector<DrawnMesh>& meshes) {
    Bounds around;
    for (const DrawnMesh& mesh : meshes) {
        for (const Rml::Vertex& vertex : mesh.vertices) {
            around.left = std::min(around.left, vertex.position.x);
            around.top = std::min(around.top, vertex.position.y);
            around.right = std::max(around.right, vertex.position.x);
            around.bottom = std::max(around.bottom, vertex.position.y);
        }
    }
    return around;
}

// Whether every vertex of `meshes` has the colour `colour`.
bool coloured(const std::vector<DrawnMesh>& meshes, Rml::ColourbPremultiplied colour) {
    return std::ranges::all_of(meshes, [colour](const DrawnMesh& mesh) {
        return std::ranges::all_of(mesh.vertices,
                                   [colour](const Rml::Vertex& vertex) { return vertex.colour == colour; });
    });
}

// A panel: 200 x 100 pixels of content in 10 pixels of padding, 40 pixels
// from the left and 30 from the top, on an orange background.
constexpr std::string_view PANEL_DOCUMENT = R"(<rml>
<head>
<style>
body { margin: 0; width: 100%; height: 100%; }
#panel { position: absolute; left: 40px; top: 30px; width: 200px; height: 100px; padding: 10px;
         background-color: #ff8000; }
</style>
</head>
<body><div id="panel"/></body>
</rml>)";

// Two lines of white text 20 pixels high in RmlUi's Lato, 30 pixels apart.
constexpr std::string_view TEXT_DOCUMENT = R"(<rml>
<head>
<style>
body { margin: 0; font-family: LatoLatin; font-size: 20px; line-height: 30px; color: #ffffff; }
p { display: block; }
span { display: inline-block; }
</style>
</head>
<body>
<p id="first"><span id="short">WA</span></p>
<p id="second"><span id="long">WORMHEAD</span></p>
</body>
</rml>)";

// A line whose text is the "match" data model's worms.
constexpr std::string_view COUNT_DOCUMENT = R"(<rml>
<head>
<style>
body { margin: 0; font-family: LatoLatin; font-size: 20px; }
</style>
</head>
<body data-model="match"><p id="count">{{worms}} worms</p></body>
</rml>)";

// A button 50 x 20 pixels, 100 pixels from the left and the top.
constexpr std::string_view BUTTON_DOCUMENT = R"(<rml>
<head>
<style>
body { margin: 0; width: 100%; height: 100%; }
#button { position: absolute; left: 100px; top: 100px; width: 50px; height: 20px; }
</style>
</head>
<body><div id="button"/></body>
</rml>)";

// Counts the events it hears.
class Counter final : public Rml::EventListener {
public:
    void ProcessEvent(Rml::Event& /*event*/) override { ++count_; }

    int count() const { return count_; }

private:
    int count_ = 0;
};

// The pointer moved to `x`, `y` and the left button pressed and let go there.
void click(Rml::Context& context, int x, int y) {
    context.ProcessMouseMove(x, y, 0);
    context.ProcessMouseButtonDown(0, 0);
    context.ProcessMouseButtonUp(0, 0);
}

}  // namespace

TEST_CASE("RmlUi is the release cmake/RmlUi.cmake pins", "[rmlui]") { CHECK(Rml::GetVersion() == PINNED_VERSION); }

TEST_CASE("a box is laid out from the style sheet and its background drawn over its padding", "[rmlui]") {
    Session session;
    Rml::ElementDocument& document = session.show(PANEL_DOCUMENT);
    Rml::Element& panel = element(document, "panel");

    CHECK(panel.GetAbsoluteOffset(Rml::BoxArea::Border) == Rml::Vector2f(40, 30));
    CHECK(panel.GetBox().GetSize(Rml::BoxArea::Content) == Rml::Vector2f(200, 100));
    CHECK(panel.GetBox().GetSize(Rml::BoxArea::Padding) == Rml::Vector2f(220, 120));

    // The background is the one mesh drawn: untextured, orange, from the
    // panel's corner to 220 x 120 pixels past it.
    const std::vector<DrawnMesh>& drawn = session.render().drawn();
    REQUIRE(drawn.size() == 1);
    CHECK(drawn[0].texture == 0);
    CHECK(coloured(drawn, Rml::ColourbPremultiplied(255, 128, 0, 255)));
    const Bounds background = bounds(drawn);
    CHECK(background.left == 40);
    CHECK(background.top == 30);
    CHECK(background.right == 260);
    CHECK(background.bottom == 150);
    CHECK(session.problems().empty());
}

TEST_CASE("text is set in a font FreeType reads and drawn from the glyphs' texture", "[rmlui]") {
    Session session;
    Rml::ElementDocument& document = session.show(TEXT_DOCUMENT);
    Rml::Element& first = element(document, "first");
    Rml::Element& second = element(document, "second");
    const float short_width = element(document, "short").GetBox().GetSize().x;
    const float long_width = element(document, "long").GetBox().GetSize().x;

    // Each line is as high as its line-height, the second under the first;
    // the longer word is the wider.
    CHECK(first.GetBox().GetSize().y == 30);
    CHECK(second.GetAbsoluteOffset(Rml::BoxArea::Border).y == 30);
    CHECK(short_width > 0);
    CHECK(long_width > short_width);

    // FreeType's glyphs went into textures, and every mesh drawn is white
    // text from one of them, no wider than the longer word and no lower than
    // the two lines.
    const std::vector<Rml::Vector2i>& textures = session.render().textures();
    REQUIRE_FALSE(textures.empty());
    CHECK(std::ranges::all_of(textures, [](Rml::Vector2i size) { return size.x > 0 && size.y > 0; }));
    const std::vector<DrawnMesh>& drawn = session.render().drawn();
    REQUIRE_FALSE(drawn.empty());
    CHECK(std::ranges::all_of(
        drawn, [&textures](const DrawnMesh& mesh) { return mesh.texture > 0 && mesh.texture <= textures.size(); }));
    CHECK(coloured(drawn, Rml::ColourbPremultiplied(255, 255, 255, 255)));
    const Bounds text = bounds(drawn);
    CHECK(text.left >= 0);
    CHECK(text.top >= 0);
    CHECK(text.right <= long_width);
    CHECK(text.bottom <= 60);
    CHECK(session.problems().empty());
}

TEST_CASE("a data model's value is written into the text, and again when it changes", "[rmlui]") {
    int worms = 4;
    Session session;
    Rml::DataModelConstructor model = session.context().CreateDataModel("match");
    REQUIRE(model);
    REQUIRE(model.Bind("worms", &worms));
    Rml::ElementDocument& document = session.show(COUNT_DOCUMENT);
    Rml::Element& count = element(document, "count");
    CHECK(count.GetInnerRML() == "4 worms");

    worms = 8;
    model.GetModelHandle().DirtyVariable("worms");
    session.draw();
    CHECK(count.GetInnerRML() == "8 worms");
    CHECK(session.problems().empty());
}

TEST_CASE("a click from the context's input reaches the element under the pointer", "[rmlui]") {
    Counter clicks;
    Session session;
    Rml::ElementDocument& document = session.show(BUTTON_DOCUMENT);
    Rml::Element& button = element(document, "button");
    button.AddEventListener(Rml::EventId::Click, &clicks);

    click(session.context(), 110, 105);
    CHECK(clicks.count() == 1);
    CHECK(session.context().GetHoverElement() == &button);

    // A click beside it reaches the body, not the button.
    click(session.context(), 10, 10);
    CHECK(clicks.count() == 1);
    CHECK(session.context().GetHoverElement() == &document);
    CHECK(session.problems().empty());
}

TEST_CASE("the debugger opens over a context and draws its panels", "[rmlui]") {
    Session session;
    const int documents = session.context().GetNumDocuments();
    REQUIRE(Rml::Debugger::Initialise(&session.context()));
    Rml::Debugger::SetVisible(true);
    session.draw();

    CHECK(Rml::Debugger::IsVisible());
    CHECK(session.context().GetNumDocuments() > documents);
    CHECK_FALSE(session.render().drawn().empty());
    CHECK(session.problems().empty());
}
