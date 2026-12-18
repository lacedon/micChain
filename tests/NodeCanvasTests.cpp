#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "ChainHarness.h"
#include "nodes/BuiltInNodes.h"
#include "ui/NodeCanvas.h"
using namespace micchain;
using namespace micchain::test;
using Catch::Approx;

namespace
{
struct UiFix
{
    NodeRegistry r = [] { NodeRegistry x; registerBuiltInNodes(x); return x; }();
    Rig rig { 1.f };
    ChainController c { rig.e, r };
    std::unique_ptr<NodeCanvas> canvas;
    explicit UiFix(std::initializer_list<const char*> types = { "gain", "gate", "eq" })
    {
        int i = 0;
        for (auto* t : types) c.insert(i++, t);
        canvas = std::make_unique<NodeCanvas>(c, r);
        canvas->setBounds(0, 0, 1400, 120);
        canvas->resized();
    }
    std::vector<juce::String> tileNames() const
    {
        std::vector<juce::String> v;
        for (int i = 0; i < canvas->numNodeTiles(); ++i) v.push_back(canvas->nodeTile(i)->getDisplayName());
        return v;
    }
};

juce::MouseEvent mouseEvent(juce::Component& c, juce::Point<float> pos, bool dragged)
{
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    return { src, pos, juce::ModifierKeys(), 0.f, 0.f, 0.f, 0.f, 0.f, &c, &c, juce::Time::getCurrentTime(),
             pos, juce::Time::getCurrentTime(), 1, dragged };
}
using R = juce::Rectangle<int>;
// Button::triggerClick() is asynchronous (posts a command message), so simulate the synchronous click instead.
void click(juce::Button& b)
{
    if (b.getClickingTogglesState()) b.setToggleState(!b.getToggleState(), juce::sendNotification);
    else b.onClick();
}
}

TEST_CASE("meterLevelToProportion: -60..0 dB maps to 0..1, clamped")
{
    CHECK(meterLevelToProportion(1.f) == Approx(1.f));
    CHECK(meterLevelToProportion(0.f) == Approx(0.f));
    CHECK(meterLevelToProportion(0.001f) == Approx(0.f).margin(1e-4)); // -60 dB
    CHECK(meterLevelToProportion(0.1f) == Approx(40.f / 60.f).margin(1e-4)); // -20 dB
    CHECK(meterLevelToProportion(0.5f) == Approx((60.f - 6.0206f) / 60.f).margin(1e-3));
    CHECK(meterLevelToProportion(1e-6f) == Approx(0.f)); // below floor
    CHECK(meterLevelToProportion(4.f) == Approx(1.f));   // above 0 dBFS
}

TEST_CASE("dropIndexForX: before first, middle, after last, empty")
{
    std::vector<R> b { { 0, 0, 100, 50 }, { 110, 0, 100, 50 }, { 220, 0, 100, 50 } };
    CHECK(dropIndexForX(-50, b) == 0);
    CHECK(dropIndexForX(40, b) == 0);
    CHECK(dropIndexForX(160, b) == 1);
    CHECK(dropIndexForX(250, b) == 2);
    CHECK(dropIndexForX(900, b) == 2);
    CHECK(dropIndexForX(10, {}) == 0);
}

TEST_CASE("canvas: tile count equals controller size, plus fixed Mic/Output tiles")
{
    UiFix f;
    CHECK(f.canvas->numNodeTiles() == 3);
    REQUIRE(f.canvas->sourceTile());
    REQUIRE(f.canvas->sinkTile());
    CHECK(f.canvas->sourceTile()->getDisplayName() == "Mic");
    CHECK(f.canvas->sinkTile()->getDisplayName() == "Output");
    CHECK(f.canvas->sourceTile()->isFixed());
    CHECK(f.canvas->numPlusButtons() == 4);
    CHECK(f.tileNames() == std::vector<juce::String> { "Gain", "Noise Gate", "EQ" });
    REQUIRE(f.canvas->numNodeTiles() == 3);
    for (int i = 0; i < 3; ++i) CHECK(f.canvas->nodeTile(i)->getEntryId() == f.c.entryId(i));
}

TEST_CASE("canvas: empty chain has just Mic, BlackHole and one plus button")
{
    UiFix f({});
    CHECK(f.canvas->numNodeTiles() == 0);
    CHECK(f.canvas->numPlusButtons() == 1);
    CHECK(f.canvas->sourceTile() != nullptr);
}

TEST_CASE("canvas: layout is Mic, [+], tiles with [+] between, BlackHole, left to right")
{
    UiFix f;
    REQUIRE(f.canvas->sourceTile());
    REQUIRE(f.canvas->sinkTile());
    REQUIRE(f.canvas->numPlusButtons() == 4);
    int prevRight = f.canvas->sourceTile()->getRight();
    for (int i = 0; i < 3; ++i)
    {
        auto* p = f.canvas->plusButton(i);
        auto* t = f.canvas->nodeTile(i);
        REQUIRE((p && t));
        CHECK(p->getX() >= prevRight);
        CHECK(t->getX() >= p->getRight());
        prevRight = t->getRight();
    }
    CHECK(f.canvas->plusButton(3)->getX() >= prevRight);
    CHECK(f.canvas->sinkTile()->getX() >= f.canvas->plusButton(3)->getRight());
}

TEST_CASE("canvas: tiles follow controller order after move, ids kept")
{
    UiFix f;
    auto gainId = f.c.entryId(0);
    f.c.move(gainId, 2);
    CHECK(f.tileNames() == std::vector<juce::String> { "Noise Gate", "EQ", "Gain" });
    REQUIRE(f.canvas->numNodeTiles() == 3);
    for (int i = 0; i < 3; ++i) CHECK(f.canvas->nodeTile(i)->getEntryId() == f.c.entryId(i));
    REQUIRE(f.canvas->numNodeTiles() == 3);
    CHECK(f.canvas->nodeTile(0)->getX() < f.canvas->nodeTile(1)->getX());
    CHECK(f.canvas->nodeTile(1)->getX() < f.canvas->nodeTile(2)->getX());
}

TEST_CASE("canvas: rebuild keeps tile instances of surviving entries and drops removed ones")
{
    UiFix f;
    auto idA = f.c.entryId(0), idB = f.c.entryId(1), idC = f.c.entryId(2);
    auto* ta = f.canvas->tileForEntry(idA);
    auto* tc = f.canvas->tileForEntry(idC);
    REQUIRE((ta && tc));
    f.c.remove(idB);
    CHECK(f.canvas->numNodeTiles() == 2);
    CHECK(f.canvas->tileForEntry(idA) == ta);
    CHECK(f.canvas->tileForEntry(idC) == tc);
    CHECK(f.canvas->tileForEntry(idB) == nullptr);
    f.c.insert(1, "limiter");
    CHECK(f.canvas->numNodeTiles() == 3);
    CHECK(f.canvas->tileForEntry(idA) == ta);
    CHECK(f.canvas->nodeTile(1)->getDisplayName() == "Limiter");
}

TEST_CASE("canvas: bypass button toggles the live node")
{
    UiFix f;
    auto id = f.c.entryId(1);
    auto* t = f.canvas->tileForEntry(id);
    REQUIRE(t);
    CHECK_FALSE(f.c.liveNode(id)->isBypassed());
    click(t->bypassButton());
    CHECK(f.c.liveNode(id)->isBypassed());
    click(t->bypassButton());
    CHECK_FALSE(f.c.liveNode(id)->isBypassed());
}

TEST_CASE("canvas: bypass state survives a rebuild (tile reflects the new live node)")
{
    UiFix f;
    auto id = f.c.entryId(1);
    auto* t0 = f.canvas->tileForEntry(id);
    REQUIRE(t0);
    click(t0->bypassButton());
    f.c.insert(0, "limiter"); // rebuild: new live nodes
    auto* t = f.canvas->tileForEntry(id);
    REQUIRE(t);
    CHECK(f.c.liveNode(id)->isBypassed());
    CHECK(t->bypassButton().getToggleState());
}

TEST_CASE("canvas: plus slot handler inserts at that index")
{
    UiFix f;
    auto menu = f.canvas->buildAddMenu();
    auto ids = f.r.ids();
    CHECK(menu.getNumItems() == (int) ids.size());
    int k = 0;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next(); ++k)
    {
        REQUIRE(k < (int) ids.size());
        CHECK(it.getItem().text == f.r.displayName(ids[(size_t) k]));
        CHECK(it.getItem().itemID == k + 1);
    }
    auto limiterResult = (int) (std::find(ids.begin(), ids.end(), "limiter") - ids.begin()) + 1;

    f.canvas->insertFromMenu(0, limiterResult);   // after Mic
    CHECK(f.c.size() == 4);
    CHECK(f.c.typeId(0) == "limiter");
    f.canvas->insertFromMenu(2, limiterResult);   // middle
    CHECK(f.c.typeId(2) == "limiter");
    f.canvas->insertFromMenu(f.c.size(), limiterResult); // before BlackHole
    CHECK(f.c.size() == 6);
    CHECK(f.c.typeId(5) == "limiter");
    CHECK(f.canvas->numNodeTiles() == 6);
}

TEST_CASE("canvas: dismissed or invalid menu result inserts nothing")
{
    UiFix f;
    f.canvas->insertFromMenu(1, 0);
    f.canvas->insertFromMenu(1, 999);
    CHECK(f.c.size() == 3);
}

TEST_CASE("canvas: remove button removes that entry")
{
    UiFix f;
    auto id = f.c.entryId(1);
    auto* t = f.canvas->tileForEntry(id);
    REQUIRE(t);
    click(t->removeButton());
    CHECK(f.c.size() == 2);
    CHECK(f.c.indexOf(id) == -1);
    CHECK(f.canvas->numNodeTiles() == 2);
}

TEST_CASE("canvas: dropping a tile at x reorders via controller.move")
{
    UiFix f;
    auto id = f.c.entryId(0);
    auto* last = f.canvas->nodeTile(2);
    REQUIRE(last);
    f.canvas->dropTile(id, last->getBounds().getCentreX() + 5);
    CHECK(f.c.indexOf(id) == 2);
    CHECK(f.tileNames() == std::vector<juce::String> { "Noise Gate", "EQ", "Gain" });
    f.canvas->dropTile(id, -100); // far left -> first
    CHECK(f.c.indexOf(id) == 0);
}

namespace
{
// Real mouse path: down on the tile, drag by dx screen pixels (positions relative to the tile, which moves while dragged), up.
void dragTile(NodeTile& t, int dx)
{
    const juce::Point<float> down { 50.f, 50.f };
    const int startX = t.getX();
    auto ev = [&](bool dragged)
    {
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        const juce::Point<float> pos { down.x + (float) (startX + dx - t.getX()) , down.y };
        return juce::MouseEvent(src, pos, juce::ModifierKeys(), 0.f, 0.f, 0.f, 0.f, 0.f, &t, &t, juce::Time::getCurrentTime(),
                                down, juce::Time::getCurrentTime(), 1, dragged);
    };
    t.mouseDown(ev(false));
    t.mouseDrag(ev(true));
    t.mouseUp(ev(true));
}
std::vector<int> order(UiFix& f) { std::vector<int> v; for (int i = 0; i < f.c.size(); ++i) v.push_back(f.c.entryId(i)); return v; }
}

TEST_CASE("canvas: dragging a tile with the mouse and releasing moves it in the controller")
{
    constexpr int pitch = 152; // tileW + plusW + 2*gap
    UiFix f;
    const auto o = order(f);
    SECTION("right past one") { dragTile(*f.canvas->tileForEntry(o[0]), pitch); CHECK(order(f) == std::vector<int> { o[1], o[0], o[2] }); }
    SECTION("right past two") { dragTile(*f.canvas->tileForEntry(o[0]), 2 * pitch); CHECK(order(f) == std::vector<int> { o[1], o[2], o[0] }); }
    SECTION("left past one") { dragTile(*f.canvas->tileForEntry(o[2]), -pitch); CHECK(order(f) == std::vector<int> { o[0], o[2], o[1] }); }
    SECTION("left to first") { dragTile(*f.canvas->tileForEntry(o[2]), -2 * pitch); CHECK(order(f) == std::vector<int> { o[2], o[0], o[1] }); }
    SECTION("small drag snaps back") { dragTile(*f.canvas->tileForEntry(o[1]), 20); CHECK(order(f) == o); }
}

TEST_CASE("tile: click without drag fires onOpen with the entry id; drag does not")
{
    UiFix f;
    auto id = f.c.entryId(1);
    auto* t = f.canvas->tileForEntry(id);
    REQUIRE(t);
    std::vector<int> opened;
    f.canvas->onOpen = [&](ChainController::EntryId e) { opened.push_back(e); };
    t->mouseUp(mouseEvent(*t, { 10.f, 10.f }, false));
    REQUIRE(opened.size() == 1);
    CHECK(opened[0] == id);
    t->mouseUp(mouseEvent(*t, { 10.f, 10.f }, true));
    CHECK(opened.size() == 1);
}

TEST_CASE("tile: drag-then-release reports drop through onDropped")
{
    NodeTile t(7, "X", nullptr);
    t.setBounds(0, 0, 100, 100);
    int dropped = 0;
    t.onDropped = [&](NodeTile&, int) { ++dropped; };
    bool opened = false;
    t.onOpen = [&](int) { opened = true; };
    t.mouseUp(mouseEvent(t, { 5.f, 5.f }, true));
    CHECK(dropped == 1);
    CHECK_FALSE(opened);
}

TEST_CASE("tile: updateMeters maps node meters to 0..1 levels")
{
    UiFix f;
    auto id = f.c.entryId(0);
    auto* t = f.canvas->tileForEntry(id);
    auto* n = f.c.liveNode(id);
    REQUIRE((t && n));
    n->inputMeter.peak = 1.f;
    n->outputMeter.peak = 0.1f;
    n->gainReductionMeter.gainReduction = 0.f;
    t->updateMeters();
    CHECK(t->inputLevel() == Approx(1.f));
    CHECK(t->outputLevel() == Approx(40.f / 60.f).margin(1e-3));
    CHECK(t->gainReductionLevel() == Approx(0.f));
    n->gainReductionMeter.gainReduction = 12.f;
    t->updateMeters();
    CHECK(t->gainReductionLevel() == Approx(0.5f).margin(1e-3));
}

TEST_CASE("tile: fixed tiles have no node and updateMeters is harmless")
{
    UiFix f;
    auto* m = f.canvas->sourceTile();
    REQUIRE(m);
    m->updateMeters();
    CHECK(m->inputLevel() == Approx(0.f));
}

TEST_CASE("selection: click selects exactly one tile; survives move; cleared on remove")
{
    UiFix f;
    auto o = std::vector<int> { f.c.entryId(0), f.c.entryId(1), f.c.entryId(2) };
    CHECK(f.canvas->selectedEntry() == ChainController::invalidId);
    for (int i = 0; i < 3; ++i) CHECK_FALSE(f.canvas->nodeTile(i)->isSelected());
    auto* t = f.canvas->tileForEntry(o[1]);
    t->mouseUp(mouseEvent(*t, { 10.f, 10.f }, false));
    CHECK(f.canvas->selectedEntry() == o[1]);
    CHECK(t->isSelected());
    auto* t2 = f.canvas->tileForEntry(o[2]);
    t2->mouseUp(mouseEvent(*t2, { 10.f, 10.f }, false));
    CHECK(t2->isSelected());
    CHECK_FALSE(f.canvas->tileForEntry(o[1])->isSelected());
    f.c.move(o[2], 0);
    CHECK(f.canvas->selectedEntry() == o[2]);
    CHECK(f.canvas->tileForEntry(o[2])->isSelected());
    f.c.remove(o[2]);
    CHECK(f.canvas->selectedEntry() == ChainController::invalidId);
    for (int i = 0; i < 2; ++i) CHECK_FALSE(f.canvas->nodeTile(i)->isSelected());
}

namespace
{
struct ScrollFix : UiFix
{
    juce::Viewport vp;
    ScrollFix(int n, int w = 800) : UiFix({})
    {
        for (int i = 0; i < n; ++i) c.insert(i, "gain");
        vp.setScrollBarsShown(false, true);
        vp.setSize(w, 150);
        vp.setViewedComponent(canvas.get(), false);
        canvas->fitToViewport();
    }
};
}

TEST_CASE("canvas scroll: content width grows with node count, exceeds the viewport, tiles keep their width")
{
    ScrollFix few(1), many(10);
    CHECK(few.canvas->getWidth() == few.vp.getWidth()); // fits: no scrolling
    CHECK(few.canvas->contentWidth() < few.vp.getWidth());
    CHECK(many.canvas->contentWidth() > many.vp.getWidth());
    CHECK(many.canvas->getWidth() == many.canvas->contentWidth());
    CHECK(many.canvas->nodeTile(9)->getWidth() == many.canvas->nodeTile(0)->getWidth());
    CHECK(many.canvas->contentWidth() > few.canvas->contentWidth());
    CHECK(many.vp.getHorizontalScrollBar().isVisible());
}

TEST_CASE("canvas scroll: dropping with a scrolled viewport uses content coordinates")
{
    ScrollFix f(10);
    f.vp.setViewPosition(f.canvas->contentWidth() - f.vp.getWidth(), 0);
    const auto id = f.c.entryId(9);
    f.canvas->dropTile(id, f.canvas->nodeTile(1)->getBounds().getCentreX() + 3);
    CHECK(f.c.indexOf(id) == 1);
    const auto id2 = f.c.entryId(0);
    f.canvas->dropTile(id2, f.canvas->nodeTile(8)->getBounds().getCentreX());
    CHECK(f.c.indexOf(id2) == 8);
}

TEST_CASE("canvas scroll: selecting a tile scrolls it into view")
{
    ScrollFix f(10);
    f.vp.setViewPosition(0, 0);
    f.canvas->setSelectedEntry(f.c.entryId(9));
    CHECK(f.vp.getViewArea().contains(f.canvas->nodeTile(9)->getBounds()));
    f.canvas->setSelectedEntry(f.c.entryId(0));
    CHECK(f.vp.getViewArea().contains(f.canvas->nodeTile(0)->getBounds()));
}

TEST_CASE("canvas scroll: inserting a node scrolls to the new tile")
{
    ScrollFix f(10);
    const auto id = f.c.insert(10, "gate");
    CHECK(f.vp.getViewArea().contains(f.canvas->tileForEntry(id)->getBounds()));
}

TEST_CASE("source tile: shows mic name under Mic, 'No microphone' when empty; click selects source")
{
    UiFix f;
    auto* s = f.canvas->sourceTile();
    CHECK(s->getDisplayName() == "Mic");
    CHECK(s->subtitle() == "No microphone");
    f.canvas->setSourceName("Maono Fairy");
    CHECK(s->subtitle() == "Maono Fairy");
    CHECK(s->getTooltip() == "Maono Fairy");
    f.canvas->setSourceName({});
    CHECK(s->subtitle() == "No microphone");

    int opened = -1;
    f.canvas->onOpen = [&](ChainController::EntryId e) { opened = e; };
    s->mouseUp(mouseEvent(*s, { 10.f, 10.f }, false));
    CHECK(opened == NodeCanvas::sourceEntryId);
    CHECK(f.canvas->selectedEntry() == NodeCanvas::sourceEntryId);
    CHECK(s->isSelected());
    auto* t = f.canvas->nodeTile(0);
    t->mouseUp(mouseEvent(*t, { 10.f, 10.f }, false));
    CHECK_FALSE(s->isSelected());
    CHECK(t->isSelected());
    f.c.remove(f.c.entryId(1)); // rebuild keeps selection logic sane
    CHECK(f.canvas->sinkTile()->getDisplayName() == "Output");
}

TEST_CASE("sink tile: titled Output, shows device name, click selects the sink entry")
{
    UiFix f;
    auto* s = f.canvas->sinkTile();
    CHECK(s->getDisplayName() == "Output");
    f.canvas->setSinkName("BlackHole 2ch");
    CHECK(s->subtitle() == "BlackHole 2ch");
    CHECK(s->getTooltip() == "BlackHole 2ch");
    f.canvas->setSinkName({});
    CHECK(s->subtitle() == "No output");
    int opened = -1;
    f.canvas->onOpen = [&](ChainController::EntryId e) { opened = e; };
    s->mouseUp(mouseEvent(*s, { 10.f, 10.f }, false));
    CHECK(NodeCanvas::sinkEntryId == -101);
    CHECK(opened == NodeCanvas::sinkEntryId);
    CHECK(f.canvas->selectedEntry() == NodeCanvas::sinkEntryId);
    CHECK(s->isSelected());
    f.canvas->sourceTile()->mouseUp(mouseEvent(*f.canvas->sourceTile(), { 10.f, 10.f }, false));
    CHECK_FALSE(s->isSelected());
}
