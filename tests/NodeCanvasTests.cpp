#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "ChainHarness.h"
#include "PumpUntil.h"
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
        canvas->setBounds(0, 0, 320, 720);
        canvas->resized();
        canvas->setAnimated(false); // slides jump to their end position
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

TEST_CASE("dropIndexForY: above first, middle, below last, empty")
{
    std::vector<R> b { { 0, 0, 288, 64 }, { 0, 80, 288, 64 }, { 0, 160, 288, 64 } };
    CHECK(dropIndexForY(-50, b) == 0);
    CHECK(dropIndexForY(30, b) == 0);
    CHECK(dropIndexForY(115, b) == 1);
    CHECK(dropIndexForY(190, b) == 2);
    CHECK(dropIndexForY(900, b) == 2);
    CHECK(dropIndexForY(10, {}) == 0);
}

TEST_CASE("canvas: tile count equals controller size, plus fixed Input/Output tiles")
{
    UiFix f;
    CHECK(f.canvas->numNodeTiles() == 3);
    REQUIRE(f.canvas->sourceTile());
    REQUIRE(f.canvas->sinkTile());
    CHECK(f.canvas->sourceTile()->getDisplayName() == "Input");
    CHECK(f.canvas->sinkTile()->getDisplayName() == "Output");
    CHECK(f.canvas->sourceTile()->isFixed());
    CHECK(f.tileNames() == std::vector<juce::String> { "Gain", "Noise Gate", "EQ" });
    REQUIRE(f.canvas->numNodeTiles() == 3);
    for (int i = 0; i < 3; ++i) CHECK(f.canvas->nodeTile(i)->getEntryId() == f.c.entryId(i));
}

TEST_CASE("canvas: empty chain has just Input and Output")
{
    UiFix f({});
    CHECK(f.canvas->numNodeTiles() == 0);
    CHECK(f.canvas->sourceTile() != nullptr);
    CHECK(f.canvas->sinkTile() != nullptr);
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
    CHECK(f.canvas->nodeTile(0)->getY() < f.canvas->nodeTile(1)->getY());
    CHECK(f.canvas->nodeTile(1)->getY() < f.canvas->nodeTile(2)->getY());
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
    CHECK(t->bypassButton().getToggleState()); // enabled
    CHECK(t->bypassButton().getComponentID() == "bypass");
    CHECK(t->bypassButton().getTitle() == "Enable Noise Gate");
    click(t->bypassButton());
    CHECK(f.c.liveNode(id)->isBypassed());
    CHECK(t->isBypassed());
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
    CHECK(t->isBypassed());
    CHECK_FALSE(t->bypassButton().getToggleState()); // the control shows "enabled"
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

TEST_CASE("canvas: dropping a tile at y reorders via controller.move")
{
    UiFix f;
    auto id = f.c.entryId(0);
    auto* last = f.canvas->nodeTile(2);
    REQUIRE(last);
    f.canvas->dropTile(id, last->getBounds().getCentreY() + 5);
    CHECK(f.c.indexOf(id) == 2);
    CHECK(f.tileNames() == std::vector<juce::String> { "Noise Gate", "EQ", "Gain" });
    f.canvas->dropTile(id, -100); // far up -> first
    CHECK(f.c.indexOf(id) == 0);
}

namespace
{
// Real mouse path: down on the tile at `down`, drag by dy screen pixels (positions relative to the tile, which moves while dragged), up.
void dragTile(NodeTile& t, int dy, juce::Point<float> down = { 10.f, 30.f }) // default: on the drag handle
{
    const int startY = t.getY();
    auto ev = [&](bool dragged)
    {
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        const juce::Point<float> pos { down.x, down.y + (float) (startY + dy - t.getY()) };
        return juce::MouseEvent(src, pos, juce::ModifierKeys(), 0.f, 0.f, 0.f, 0.f, 0.f, &t, &t, juce::Time::getCurrentTime(),
                                down, juce::Time::getCurrentTime(), 1, dragged);
    };
    t.mouseDown(ev(false));
    t.mouseDrag(ev(true));
    t.mouseUp(ev(true));
}
std::vector<R> boundsOf(UiFix& f) { std::vector<R> v; for (int i = 0; i < f.canvas->numNodeTiles(); ++i) v.push_back(f.canvas->nodeTile(i)->getBounds()); return v; }
std::vector<int> order(UiFix& f) { std::vector<int> v; for (int i = 0; i < f.c.size(); ++i) v.push_back(f.c.entryId(i)); return v; }
}

TEST_CASE("canvas: dragging a tile by its handle and releasing moves it in the controller")
{
    constexpr int pitch = 80; // 64 px tile + 16 px gap
    UiFix f;
    const auto o = order(f);
    SECTION("down past one") { dragTile(*f.canvas->tileForEntry(o[0]), pitch); CHECK(order(f) == std::vector<int> { o[1], o[0], o[2] }); }
    SECTION("down past two") { dragTile(*f.canvas->tileForEntry(o[0]), 2 * pitch); CHECK(order(f) == std::vector<int> { o[1], o[2], o[0] }); }
    SECTION("up past one") { dragTile(*f.canvas->tileForEntry(o[2]), -pitch); CHECK(order(f) == std::vector<int> { o[0], o[2], o[1] }); }
    SECTION("up to first") { dragTile(*f.canvas->tileForEntry(o[2]), -2 * pitch); CHECK(order(f) == std::vector<int> { o[2], o[0], o[1] }); }
    SECTION("far past the end clamps to last") { dragTile(*f.canvas->tileForEntry(o[0]), 5000); CHECK(order(f) == std::vector<int> { o[1], o[2], o[0] }); }
    SECTION("small drag snaps back") { dragTile(*f.canvas->tileForEntry(o[1]), 20); CHECK(order(f) == o); }
    SECTION("drag from the tile body does nothing") { dragTile(*f.canvas->tileForEntry(o[0]), 2 * pitch, { 100.f, 30.f }); CHECK(order(f) == o); }
}

TEST_CASE("canvas: while dragged, the tile follows vertically and is clamped; the others reflow around the gap")
{
    UiFix f;
    auto& t = *f.canvas->nodeTile(0);
    const auto before = boundsOf(f);
    const auto src = juce::Desktop::getInstance().getMainMouseSource();
    auto ev = [&](juce::Point<float> pos, juce::Point<float> down, bool dragged)
    { return juce::MouseEvent(src, pos, {}, 0.f, 0.f, 0.f, 0.f, 0.f, &t, &t, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, dragged); };
    t.mouseDown(ev({ 10.f, 30.f }, { 10.f, 30.f }, false));
    t.mouseDrag(ev({ 40.f, 120.f }, { 10.f, 30.f }, true)); // 90 down, 30 sideways
    CHECK(t.isDragging());
    CHECK(t.getX() == before[0].getX());
    CHECK(t.getY() == before[0].getY() + 90);
    CHECK(f.canvas->dragTargetIndex() == 1); // centre 122 is nearest slot 1 (centre 112)
    CHECK(f.canvas->nodeTile(1)->getBounds() == before[0]); // moved up into the vacated slot
    CHECK(f.canvas->nodeTile(2)->getBounds() == before[2]);
    CHECK(f.canvas->dragGapBounds() == before[1]);
    t.mouseDrag(ev({ 10.f, -5000.f }, { 10.f, 30.f - 90.f }, true));
    CHECK(t.getY() == 0); // clamped to the list
    CHECK(f.canvas->dragTargetIndex() == 0);
    CHECK(f.canvas->nodeTile(1)->getBounds() == before[1]); // back home
    t.mouseUp(ev({ 10.f, 30.f }, { 10.f, 30.f }, true));
    CHECK_FALSE(t.isDragging());
    CHECK(f.canvas->dragTargetIndex() == -1);
    CHECK(f.canvas->dragGapBounds().isEmpty());
    CHECK(boundsOf(f) == before);
}

namespace
{
// Drag tile t by its handle to `dy` below its start (positions relative to t, which moves). Returns the move/release event maker.
struct HandleDrag
{
    NodeTile& t;
    int startY = t.getY();
    juce::MouseEvent ev(int dy, bool dragged) const
    {
        const juce::Point<float> down { 10.f, 30.f }, pos { 10.f, 30.f + (float) (startY + dy - t.getY()) };
        return { juce::Desktop::getInstance().getMainMouseSource(), pos, {}, 0.f, 0.f, 0.f, 0.f, 0.f, &t, &t, juce::Time::getCurrentTime(),
                 down, juce::Time::getCurrentTime(), 1, dragged };
    }
    void down() { t.mouseDown(ev(0, false)); }
    void to(int dy) { t.mouseDrag(ev(dy, true)); }
    void up() { t.mouseUp(ev(t.getY() - startY, true)); }
};
}

TEST_CASE("canvas: live reorder opens a gap at the landing slot; the drop lands there")
{
    UiFix f({ "gain", "gate", "eq", "gain" });
    const auto before = boundsOf(f);
    const auto o = order(f);
    HandleDrag d { *f.canvas->nodeTile(0) };
    d.down();

    SECTION("drag start: the original slot stays empty, nothing moves")
    {
        d.to(3);
        CHECK(f.canvas->dragTargetIndex() == 0);
        CHECK(f.canvas->dragGapBounds() == before[0]);
        for (int i = 1; i < 4; ++i)
        {
            CHECK(f.canvas->nodeTile(i)->getBounds() == before[(size_t) i]);
            CHECK_FALSE(f.canvas->nodeTile(i)->getBounds().intersects(before[0]));
        }
        d.up();
        CHECK(order(f) == o);
    }
    SECTION("past node 2's centre: tiles 1 and 2 move up one pitch, tile 3 stays; release matches the target")
    {
        d.to(before[2].getCentreY() - before[0].getCentreY() + 10);
        const int target = f.canvas->dragTargetIndex();
        CHECK(target == 2);
        CHECK(f.canvas->nodeTile(1)->getY() == before[1].getY() - 80);
        CHECK(f.canvas->nodeTile(2)->getY() == before[2].getY() - 80);
        CHECK(f.canvas->nodeTile(3)->getBounds() == before[3]);
        CHECK(f.canvas->dragGapBounds() == before[2]);
        const auto gap = f.canvas->dragGapBounds();
        d.up();
        CHECK(order(f) == std::vector<int> { o[1], o[2], o[0], o[3] });
        CHECK(f.c.indexOf(o[0]) == target);
        CHECK(f.canvas->tileForEntry(o[0])->getBounds() == gap); // settled into the gap
        CHECK(boundsOf(f) == before);                            // every slot filled, no jump
    }
    SECTION("to the last slot and back to the start restores every position")
    {
        d.to(5000);
        CHECK(f.canvas->dragTargetIndex() == 3);
        for (int i = 1; i < 4; ++i) CHECK(f.canvas->nodeTile(i)->getBounds() == before[(size_t) i - 1]);
        d.to(0);
        CHECK(f.canvas->dragTargetIndex() == 0);
        for (int i = 1; i < 4; ++i) CHECK(f.canvas->nodeTile(i)->getBounds() == before[(size_t) i]);
        d.up();
        CHECK(order(f) == o);
        CHECK(boundsOf(f) == before);
    }
    SECTION("dragging the last tile up to the first slot shifts the others down")
    {
        d.up();
        HandleDrag u { *f.canvas->nodeTile(3) };
        u.down();
        u.to(-5000);
        CHECK(f.canvas->dragTargetIndex() == 0);
        for (int i = 0; i < 3; ++i) CHECK(f.canvas->nodeTile(i)->getBounds() == before[(size_t) i + 1]);
        u.up();
        CHECK(order(f) == std::vector<int> { o[3], o[0], o[1], o[2] });
        CHECK(boundsOf(f) == before);
    }
}

TEST_CASE("canvas: the landing ghost exists only while dragging, sits at the gap, and is a 50% copy of the tile")
{
    UiFix f({ "gain", "gate", "eq" });
    CHECK(f.canvas->dragGhostBounds().isEmpty());
    HandleDrag d { *f.canvas->nodeTile(0) };
    d.down();
    CHECK(f.canvas->dragGhostBounds().isEmpty()); // pressed, not yet dragged
    d.to(90);
    CHECK(f.canvas->dragGhostBounds() == f.canvas->dragGapBounds());
    d.to(5000); // clamped to the list bottom, far below the gap: the ghost is not covered
    REQUIRE(f.canvas->dragTargetIndex() == 2);
    const auto gap = f.canvas->dragGhostBounds();
    CHECK(gap == f.canvas->dragGapBounds());
    REQUIRE_FALSE(f.canvas->nodeTile(0)->getBounds().intersects(gap));

    // A plain surface pixel inside the ghost (right of the meters, left of the buttons): #B6BFC1 at 50% over #929C99 ~ #A4AEAD.
    const auto p = f.canvas->getLocalPoint(f.canvas->chainView().getViewedComponent(), gap.getPosition() + juce::Point<int> { 210, 30 });
    const auto px = [&] { return f.canvas->createComponentSnapshot(f.canvas->getLocalBounds(), false).getPixelAt(p.x, p.y); };
    const auto near = [](juce::Colour c, juce::uint32 argb, int tol = 3)
    {
        const juce::Colour e(argb);
        return std::abs(c.getRed() - e.getRed()) <= tol && std::abs(c.getGreen() - e.getGreen()) <= tol && std::abs(c.getBlue() - e.getBlue()) <= tol;
    };
    const auto ghostPx = px();
    INFO(ghostPx.toDisplayString(false));
    CHECK(near(ghostPx, 0xffa4aead));

    d.up();
    CHECK(f.canvas->dragGhostBounds().isEmpty());
    CHECK(f.canvas->nodeTile(2)->getBounds() == gap); // settled into the slot: the real tile covers it
    CHECK(near(px(), theme::surface));
}

TEST_CASE("canvas: a bypassed tile's ghost is 50% of its unfaded look, not 50% of its 50% fade")
{
    UiFix f({ "gain", "gate", "eq" });
    auto* t = f.canvas->nodeTile(0);
    click(t->bypassButton());
    REQUIRE(t->isBypassed());
    HandleDrag d { *t };
    d.down();
    d.to(5000);
    const auto gap = f.canvas->dragGhostBounds();
    REQUIRE_FALSE(t->getBounds().intersects(gap));
    const auto p = f.canvas->getLocalPoint(f.canvas->chainView().getViewedComponent(), gap.getPosition() + juce::Point<int> { 210, 30 });
    const auto c = f.canvas->createComponentSnapshot(f.canvas->getLocalBounds(), false).getPixelAt(p.x, p.y);
    INFO(c.toDisplayString(false));
    const juce::Colour e(0xffa4aead); // same as an unbypassed tile's ghost
    CHECK(std::abs(c.getRed() - e.getRed()) <= 3);
    CHECK(std::abs(c.getGreen() - e.getGreen()) <= 3);
    CHECK(std::abs(c.getBlue() - e.getBlue()) <= 3);
    CHECK(t->isBypassed()); // the real tile is untouched
    CHECK(t->bypassButton().getAlpha() < 0.6f);
    d.up();
}

TEST_CASE("canvas: a model change mid-drag drops the ghost")
{
    UiFix f({ "gain", "gate", "eq" });
    HandleDrag d { *f.canvas->nodeTile(0) };
    d.down();
    d.to(90);
    REQUIRE_FALSE(f.canvas->dragGhostBounds().isEmpty());
    f.c.remove(f.c.entryId(2));
    CHECK(f.canvas->dragGhostBounds().isEmpty());
    d.up();
}

TEST_CASE("canvas: animated ghost slides with the gap and ends on it")
{
    UiFix f({ "gain", "gate", "eq" });
    f.canvas->setAnimated(true);
    HandleDrag d { *f.canvas->nodeTile(0) };
    d.down();
    d.to(10);
    CHECK(f.canvas->dragGhostBounds() == f.canvas->dragGapBounds()); // first gap: appears in place
    const auto from = f.canvas->dragGhostBounds();
    const auto start = juce::Time::getMillisecondCounterHiRes();
    d.to(90);
    const int moved = f.canvas->dragGhostBounds().getY() - from.getY();
    // It slides 80 px in 120 ms and starts at twice the average speed: it can be no further than the time since the drag allows.
    CHECK(moved >= 0);
    CHECK(moved <= 1 + 2 * 80 * (juce::Time::getMillisecondCounterHiRes() - start) / 120);
    juce::Thread::sleep(150);
    CHECK(f.canvas->dragGhostBounds() == f.canvas->dragGapBounds());
    d.up();
    CHECK(f.canvas->dragGhostBounds().isEmpty());
}

TEST_CASE("canvas: single-node drag keeps target 0")
{
    UiFix f({ "gain" });
    const auto before = boundsOf(f);
    HandleDrag d { *f.canvas->nodeTile(0) };
    d.down();
    d.to(300);
    CHECK(f.canvas->dragTargetIndex() == 0);
    d.up();
    CHECK(boundsOf(f) == before);
}

TEST_CASE("canvas: animated slides end at the gap layout and do not restart while the target holds")
{
    UiFix f({ "gain", "gate", "eq" });
    f.canvas->setAnimated(true);
    const auto before = boundsOf(f);
    HandleDrag d { *f.canvas->nodeTile(0) };
    d.down();
    d.to(90);
    CHECK(f.canvas->nodeTile(1)->getY() == before[1].getY()); // slide started, not jumped
    d.to(95);                                                 // same target: keeps the running slide
    CHECK(pumpUntil([&] { return f.canvas->nodeTile(1)->getY() == before[0].getY(); }));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50); // the slide's last step must not move it off again
    CHECK(f.canvas->nodeTile(1)->getY() == before[0].getY());
    d.up();
    CHECK(pumpUntil([&] { return boundsOf(f) == before; }));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    CHECK(boundsOf(f) == before);
}

TEST_CASE("canvas: re-grabbing a tile during its drop slide cancels the slide; release lands at the shown gap")
{
    UiFix f({ "gain", "gate", "eq" });
    f.canvas->setAnimated(true);
    auto& t = *f.canvas->nodeTile(0);
    const auto id = t.getEntryId();
    HandleDrag d { t };
    d.down();
    d.to(90); // off-slot, so the drop slides it into slot 1
    d.up();
    REQUIRE(f.c.indexOf(id) == 1);
    REQUIRE(f.canvas->nodeTile(1) == &t);
    HandleDrag again { t }; // within the 120 ms slide
    again.down();
    again.to(80);
    const int draggedY = t.getY();
    const int shown = f.canvas->dragTargetIndex();
    REQUIRE(shown == 2);
    juce::Thread::sleep(150);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
    CHECK(t.getY() == draggedY); // the old slide neither fights the pointer nor snaps it back
    CHECK(f.canvas->dragTargetIndex() == shown);
    again.up();
    CHECK(f.c.indexOf(id) == shown);
}

TEST_CASE("tile: click without drag fires onOpen with the entry id; drag does not")
{
    UiFix f;
    auto id = f.c.entryId(1);
    auto* t = f.canvas->tileForEntry(id);
    REQUIRE(t);
    std::vector<int> opened;
    f.canvas->onOpen = [&](ChainController::EntryId e) { opened.push_back(e); };
    t->mouseUp(mouseEvent(*t, { 100.f, 10.f }, false));
    REQUIRE(opened.size() == 1);
    CHECK(opened[0] == id);
    t->mouseUp(mouseEvent(*t, { 100.f, 10.f }, true));
    CHECK(opened.size() == 1);
    t->mouseDown(mouseEvent(*t, { 10.f, 10.f }, false)); // click on the handle does not open
    t->mouseUp(mouseEvent(*t, { 10.f, 10.f }, false));
    CHECK(opened.size() == 1);
    t->editButton().onClick(); // edit button opens
    REQUIRE(opened.size() == 2);
    CHECK(opened[1] == id);
    CHECK(t->editButton().getComponentID() == "edit");
    CHECK(t->editButton().getTitle() == "Edit Noise Gate");
}

TEST_CASE("tile: handle drag-then-release reports drop through onDropped")
{
    juce::Component parent;
    parent.setSize(320, 400);
    NodeTile t(7, "X", nullptr);
    parent.addAndMakeVisible(t);
    t.setBounds(16, 0, 288, 64);
    int dropped = 0;
    t.onDropped = [&](NodeTile&, int) { ++dropped; };
    bool opened = false;
    t.onOpen = [&](int) { opened = true; };
    t.mouseDown(mouseEvent(t, { 5.f, 5.f }, false));
    t.mouseDrag(mouseEvent(t, { 5.f, 50.f }, true));
    t.mouseUp(mouseEvent(t, { 5.f, 50.f }, true));
    CHECK(dropped == 1);
    CHECK_FALSE(opened);
}

TEST_CASE("tile: accessible titles and the selected suffix")
{
    UiFix f;
    auto* t = f.canvas->nodeTile(0);
    CHECK(t->getTitle() == "Gain");
    CHECK(t->removeButton().getTitle() == "Remove Gain");
    CHECK(t->removeButton().getComponentID() == "remove");
    CHECK(t->bypassButton().getTitle() == "Enable Gain");
    CHECK(t->editButton().getTitle() == "Edit Gain");
    CHECK(t->moveUpButton().getTitle() == "Move Gain up");
    CHECK(t->moveDownButton().getTitle() == "Move Gain down");
    f.canvas->setSelectedEntry(t->getEntryId());
    CHECK(t->getTitle() == "Gain (selected)");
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
    t->mouseUp(mouseEvent(*t, { 100.f, 10.f }, false));
    CHECK(f.canvas->selectedEntry() == o[1]);
    CHECK(t->isSelected());
    auto* t2 = f.canvas->tileForEntry(o[2]);
    t2->mouseUp(mouseEvent(*t2, { 100.f, 10.f }, false));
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
    explicit ScrollFix(int n) : UiFix({}) { for (int i = 0; i < n; ++i) c.insert(i, "gain"); }
    juce::Viewport& vp() { return canvas->chainView(); }
};
}

TEST_CASE("canvas scroll: the list is a vertical viewport; tiles keep their size; vertical bar only on overflow")
{
    ScrollFix few(1), many(10);
    CHECK(few.vp().getViewedComponent()->getHeight() <= few.vp().getHeight());
    CHECK_FALSE(few.vp().getVerticalScrollBar().isVisible());
    CHECK(many.vp().getViewedComponent()->getHeight() > many.vp().getHeight());
    CHECK(many.vp().getVerticalScrollBar().isVisible());
    CHECK_FALSE(many.vp().getHorizontalScrollBar().isVisible());
    CHECK(many.canvas->nodeTile(9)->getBounds().getHeight() == 64);
    CHECK(many.canvas->nodeTile(9)->getWidth() == 288);
    CHECK(many.canvas->nodeTile(1)->getY() - many.canvas->nodeTile(0)->getY() == 80);
}

TEST_CASE("canvas scroll: dropping with a scrolled viewport uses content coordinates")
{
    ScrollFix f(10);
    f.vp().setViewPosition(0, f.vp().getViewedComponent()->getHeight() - f.vp().getHeight());
    const auto id = f.c.entryId(9);
    f.canvas->dropTile(id, f.canvas->nodeTile(1)->getBounds().getCentreY() + 3);
    CHECK(f.c.indexOf(id) == 1);
    const auto id2 = f.c.entryId(0);
    f.canvas->dropTile(id2, f.canvas->nodeTile(8)->getBounds().getCentreY());
    CHECK(f.c.indexOf(id2) == 8);
}

TEST_CASE("canvas scroll: a dragged tile stays under the mouse when the list auto-scrolls")
{
    ScrollFix f(10);
    auto& t = *f.canvas->nodeTile(2);
    t.onDragMoved = nullptr; // its edge auto-scroll reads the real mouse; the scroll is simulated below
    t.onDropped = nullptr;
    f.vp().setViewPosition(0, 0); // appending scrolled to the last tile
    const auto src = juce::Desktop::getInstance().getMainMouseSource();
    const auto grab = t.localPointToGlobal(juce::Point<float> { 10.f, 30.f }); // screen point, fixed while the list scrolls
    auto ev = [&](juce::Point<float> screen, bool dragged)
    {
        const auto pos = t.getLocalPoint(nullptr, screen);
        return juce::MouseEvent(src, pos, {}, 0.f, 0.f, 0.f, 0.f, 0.f, &t, &t, juce::Time::getCurrentTime(), t.getLocalPoint(nullptr, grab),
                                juce::Time::getCurrentTime(), 1, dragged);
    };
    const int y0 = t.getY();
    t.mouseDown(ev(grab, false));
    t.mouseDrag(ev(grab + juce::Point<float> { 0.f, 5.f }, true));
    CHECK(t.getY() == y0 + 5);
    f.vp().setViewPosition(0, 50); // auto-scroll: content moves up 50 px under the still mouse
    REQUIRE(f.vp().getViewPositionY() == 50);
    t.mouseDrag(ev(grab + juce::Point<float> { 0.f, 5.f }, true));
    CHECK(t.getY() == y0 + 55);
    CHECK(t.localPointToGlobal(juce::Point<float> { 10.f, 30.f }).y == Approx(grab.y + 5.f));
    t.mouseUp(ev(grab + juce::Point<float> { 0.f, 5.f }, true));
}

TEST_CASE("canvas scroll: painting with a ghost while the list scrolls")
{
    ScrollFix f(10);
    f.vp().setViewPosition(0, 0);
    HandleDrag d { *f.canvas->nodeTile(2) };
    d.down();
    d.to(170);
    for (int y : { 0, 60, 200, 10000 })
    {
        f.vp().setViewPosition(0, y);
        d.to(170 + f.vp().getViewPositionY());
        CHECK(f.canvas->dragGhostBounds() == f.canvas->dragGapBounds());
        CHECK(f.canvas->createComponentSnapshot(f.canvas->getLocalBounds(), false).isValid());
    }
    d.up();
    CHECK(f.canvas->dragGhostBounds().isEmpty());
}

TEST_CASE("canvas scroll: selecting a tile scrolls it into view")
{
    ScrollFix f(10);
    f.vp().setViewPosition(0, 0);
    f.canvas->setSelectedEntry(f.c.entryId(9));
    CHECK(f.vp().getViewArea().contains(f.canvas->nodeTile(9)->getBounds()));
    f.canvas->setSelectedEntry(f.c.entryId(0));
    CHECK(f.vp().getViewArea().contains(f.canvas->nodeTile(0)->getBounds()));
}

TEST_CASE("canvas scroll: appending a node scrolls to the new tile")
{
    ScrollFix f(10);
    const auto id = f.c.insert(10, "gate");
    CHECK(f.vp().getViewArea().contains(f.canvas->tileForEntry(id)->getBounds()));
}

TEST_CASE("canvas scroll: loading a whole chain starts at the top")
{
    ScrollFix f(10);
    f.vp().setViewPosition(0, 200);
    REQUIRE(f.vp().getViewPositionY() == 200);
    std::vector<ChainController::EntrySpec> specs(10);
    for (auto& s : specs) s.typeId = "gate";
    REQUIRE(f.c.loadEntries(specs) == 10);
    CHECK(f.vp().getViewPositionY() == 0);
    f.vp().setViewPosition(0, 200);
    f.c.loadDefault();
    CHECK(f.vp().getViewPositionY() == 0);

    ScrollFix empty(0);
    std::vector<ChainController::EntrySpec> one(1);
    one[0].typeId = "gain";
    REQUIRE(empty.c.loadEntries(one) == 1);
    CHECK(empty.vp().getViewPositionY() == 0);
    CHECK(empty.vp().getViewArea().contains(empty.canvas->nodeTile(0)->getBounds()));
}

TEST_CASE("canvas scroll: reordering keeps the scroll position, even with a selected tile out of view")
{
    ScrollFix f(10);
    f.canvas->setSelectedEntry(f.c.entryId(0));
    const int bottom = f.vp().getViewedComponent()->getHeight() - f.vp().getHeight();
    f.vp().setViewPosition(0, bottom);
    REQUIRE(f.vp().getViewPositionY() == bottom);
    SECTION("drop tile 8 on slot 9")
    {
        const auto id = f.c.entryId(8);
        f.canvas->dropTile(id, f.canvas->nodeTile(9)->getBounds().getCentreY() + 5);
        REQUIRE(f.c.indexOf(id) == 9);
    }
    SECTION("model-driven move mid-drag")
    {
        HandleDrag d { *f.canvas->nodeTile(5) };
        d.down();
        f.c.move(f.c.entryId(8), 9);
        CHECK(f.vp().getViewPositionY() == bottom);
        d.up();
    }
    CHECK(f.vp().getViewPositionY() == bottom);
    CHECK(f.canvas->selectedEntry() == f.c.entryId(0));
}

TEST_CASE("canvas scroll: removing a node keeps the scroll position, clamped to the shorter list")
{
    ScrollFix f(10);
    f.canvas->setSelectedEntry(f.c.entryId(0));
    const int bottom = f.vp().getViewedComponent()->getHeight() - f.vp().getHeight();
    f.vp().setViewPosition(0, 40);
    f.c.remove(f.c.entryId(5));
    CHECK(f.vp().getViewPositionY() == 40); // still in range: unchanged
    f.vp().setViewPosition(0, bottom);
    f.c.remove(f.c.entryId(5));
    const int newBottom = f.vp().getViewedComponent()->getHeight() - f.vp().getHeight();
    CHECK(newBottom < bottom);
    CHECK(f.vp().getViewPositionY() == newBottom);
}

TEST_CASE("canvas scroll: clicking a partly hidden tile scrolls it into view")
{
    ScrollFix f(10);
    auto* t = f.canvas->nodeTile(9);
    f.vp().setViewPosition(0, t->getY() + 20 - f.vp().getHeight()); // only its top 20 px show
    REQUIRE_FALSE(f.vp().getViewArea().contains(t->getBounds()));
    t->mouseUp(mouseEvent(*t, { 100.f, 10.f }, false));
    CHECK(f.canvas->selectedEntry() == t->getEntryId());
    CHECK(f.vp().getViewArea().contains(t->getBounds()));
}

TEST_CASE("canvas layout: sidebar positions for a 720 px window (REDESIGN_PLAN §3)")
{
    UiFix f;
    auto& c = *f.canvas;
    CHECK(c.sourceTile()->getBounds() == R(16, 8, 288, 64));
    CHECK(c.processingToggle.getY() == 80);
    CHECK(c.presetsBox.getBounds() == R(196, 80, 108, 18));
    CHECK(c.chainView().getY() == 110);
    CHECK(c.addButton.getBounds() == R(16, 560, 288, 46));
    CHECK(c.chainView().getBottom() == 544);
    CHECK(c.sinkTile()->getBounds() == R(16, 624, 288, 64));
    CHECK(c.latencyView.getY() == 696);
    CHECK(c.nodeTile(0)->getBounds() == R(16, 0, 288, 64));
    c.setSize(320, 560); // min height: the list shrinks, the bottom block stays anchored
    CHECK(c.addButton.getY() == 400);
    CHECK(c.sinkTile()->getY() == 464);
}

TEST_CASE("source tile: shows the mic name, 'No microphone' when empty; click selects source")
{
    UiFix f;
    auto* s = f.canvas->sourceTile();
    CHECK(s->getDisplayName() == "Input");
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
    t->mouseUp(mouseEvent(*t, { 100.f, 10.f }, false));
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

TEST_CASE("selection: Add Chain is its own item; exactly one item is selected at a time")
{
    UiFix f;
    std::vector<int> opened;
    f.canvas->onOpen = [&](ChainController::EntryId e) { opened.push_back(e); };
    f.canvas->addButton.onClick();
    CHECK(f.canvas->selectedEntry() == NodeCanvas::addChainEntryId);
    REQUIRE(opened.size() == 1); CHECK(opened[0] == NodeCanvas::addChainEntryId);
    CHECK_FALSE(f.canvas->sourceTile()->isSelected());
    CHECK_FALSE(f.canvas->sinkTile()->isSelected());
    for (int i = 0; i < 3; ++i) CHECK_FALSE(f.canvas->nodeTile(i)->isSelected());
    f.canvas->sinkTile()->editButton().onClick();
    CHECK(f.canvas->selectedEntry() == NodeCanvas::sinkEntryId);
    f.canvas->setSelectedEntry(12345); // unknown -> nothing (Home)
    CHECK(f.canvas->selectedEntry() == ChainController::invalidId);
}

TEST_CASE("selection: removing the selected node goes back to Home; removing another keeps the selection")
{
    UiFix f;
    std::vector<int> opened;
    f.canvas->onOpen = [&](ChainController::EntryId e) { opened.push_back(e); };
    const auto a = f.c.entryId(0), b = f.c.entryId(1);
    f.canvas->nodeTile(1)->mouseUp(mouseEvent(*f.canvas->nodeTile(1), { 100.f, 10.f }, false));
    click(f.canvas->tileForEntry(a)->removeButton());
    CHECK(f.canvas->selectedEntry() == b);
    CHECK(opened == std::vector<int> { b });
    click(f.canvas->tileForEntry(b)->removeButton());
    CHECK(f.canvas->selectedEntry() == ChainController::invalidId);
    CHECK(opened == std::vector<int> { b, ChainController::invalidId });
    f.canvas->sourceTile()->editButton().onClick();
    click(f.canvas->nodeTile(0)->removeButton()); // a fixed item stays selected
    CHECK(f.canvas->selectedEntry() == NodeCanvas::sourceEntryId);
}

namespace
{
HeaderBar::Model model()
{
    HeaderBar::Model m;
    m.devices = { { "MIC", "Test mic", 1, 0 }, { "BH", "BlackHole 2ch", 2, 2 } };
    m.micUid = "MIC"; m.sinkUid = "BH"; m.status = "Running: mic -> BlackHole 2ch"; m.listenMode = ListenMode::Auto;
    m.latency.bufferSize = 64; m.cpu = 0.028;
    return m;
}
}

TEST_CASE("sidebar model: tile values, Listening, processing checkbox, footer; never fires callbacks")
{
    UiFix f;
    int fired = 0;
    f.canvas->onProcessingChanged = [&](bool) { ++fired; };
    f.canvas->onOpen = [&](ChainController::EntryId) { ++fired; };
    auto m = model();
    f.canvas->setModel(m);
    CHECK(f.canvas->sourceTile()->subtitle() == "Test mic");
    CHECK(f.canvas->sourceTile()->listening() == "Auto");
    CHECK(f.canvas->sinkTile()->subtitle() == "BlackHole 2ch");
    CHECK(f.canvas->processingToggle.getToggleState());
    CHECK(f.canvas->processingToggle.getButtonText() == "Processing is on");
    CHECK(f.canvas->latencyView.text() == "2.7ms");
    CHECK(f.canvas->latencyView.valueColour() == juce::Colour(theme::ink));
    CHECK(f.canvas->latencyView.getTooltip() == latencyBreakdown(m.latency));
    CHECK(f.canvas->cpuView.text() == "2.8%");
    // "?" right after the latency value, clear of the right-aligned CPU, centred on the footer line
    auto& help = f.canvas->latencyHelp;
    CHECK(help.isVisible());
    CHECK(help.getTooltip() == NodeCanvas::latencyHelpText());
    CHECK(help.getTooltip().contains("10 ms"));
    CHECK_FALSE(help.getTooltip().contains("Hover")); // the value's own tooltip is the breakdown; no need to say so
    CHECK(help.getX() >= f.canvas->latencyView.getRight());
    CHECK(help.getX() - f.canvas->latencyView.getRight() <= 4);
    CHECK(help.getRight() + 40 < f.canvas->cpuView.getRight() - (int) theme::keyValueWidth("CPU:", "100.0%"));
    CHECK(help.getBounds().getCentreY() == f.canvas->latencyView.getBounds().getCentreY());
    m.rawCompare = true; m.listenMode = ListenMode::Off; m.micUid = "gone";
    m.latency.nodeLatencySamples = 480; // +10 ms
    f.canvas->setModel(m);
    CHECK_FALSE(f.canvas->processingToggle.getToggleState());
    CHECK(f.canvas->processingToggle.getButtonText() == "Processing is off (raw mic)");
    CHECK(f.canvas->sourceTile()->listening() == "Off");
    CHECK(f.canvas->sourceTile()->subtitle() == "No microphone");
    CHECK(f.canvas->sourceTile()->getTooltip() == "No microphone\n" + m.status); // the detailed running status lives here
    CHECK(f.canvas->latencyView.valueColour() == juce::Colour(theme::danger));
    m.status = "Error: no microphone"; f.canvas->setModel(m);
    CHECK(f.canvas->sourceTile()->listening() == "Error");
    CHECK(f.canvas->sourceTile()->getTooltip() == "No microphone\nError: no microphone");
    CHECK(fired == 0);
}

TEST_CASE("sidebar: processing checkbox and R fire onProcessingChanged; other keys and modifiers are ignored")
{
    UiFix f;
    std::vector<bool> got;
    f.canvas->onProcessingChanged = [&](bool on) { got.push_back(on); };
    CHECK(f.canvas->processingToggle.getTitle() == "Process microphone (R toggles raw compare)");
    click(f.canvas->processingToggle);
    REQUIRE(got.size() == 1); CHECK_FALSE(got[0]);
    CHECK(f.canvas->processingToggle.getButtonText() == "Processing is off (raw mic)");
    CHECK(f.canvas->handleShortcut(juce::KeyPress('r', juce::ModifierKeys(), 'r')));
    REQUIRE(got.size() == 2); CHECK(got[1]);
    CHECK_FALSE(f.canvas->handleShortcut(juce::KeyPress('x', juce::ModifierKeys(), 'x')));
    CHECK_FALSE(f.canvas->handleShortcut(juce::KeyPress('r', juce::ModifierKeys::commandModifier, 'r')));
    CHECK(got.size() == 2);
}

TEST_CASE("sidebar: presets dropdown opens the owner's menu; disabled at 50%")
{
    UiFix f;
    int shown = 0;
    f.canvas->presetsBox.onShowMenu = [&] { ++shown; };
    f.canvas->presetsBox.showPopup();
    CHECK(shown == 1);
    CHECK(f.canvas->presetsBox.getText() == "Presets");
    f.canvas->setPresetsEnabled(false);
    CHECK_FALSE(f.canvas->presetsBox.isEnabled());
    CHECK(f.canvas->presetsBox.getAlpha() == Approx(0.5f).margin(0.01));
}

TEST_CASE("output tile: a non-empty note shows the warning with the note as tooltip")
{
    UiFix f;
    f.canvas->setSinkName("Speakers");
    CHECK_FALSE(f.canvas->sinkTile()->hasWarning());
    f.canvas->setOutputNote("Speakers may feed back into the mic");
    CHECK(f.canvas->sinkTile()->hasWarning());
    CHECK(f.canvas->sinkTile()->getTooltip() == "Speakers may feed back into the mic");
    f.canvas->setOutputNote({});
    CHECK_FALSE(f.canvas->sinkTile()->hasWarning());
    CHECK(f.canvas->sinkTile()->getTooltip() == "Speakers");
}

TEST_CASE("tile: long names get the full name as tooltip; short ones none")
{
    NodeTile shortT(1, "Gain", nullptr), longT(2, "A Very Long Plugin Name That Will Not Fit In The Tile", nullptr);
    CHECK(shortT.getTooltip().isEmpty());
    CHECK(longT.getTooltip() == "A Very Long Plugin Name That Will Not Fit In The Tile");
}

TEST_CASE("tile: remove/bypass/edit show the pointing hand, disabled ones the arrow")
{
    UiFix f;
    auto* t = f.canvas->nodeTile(0);
    for (auto* id : { "remove", "bypass", "edit" })
    {
        auto* b = t->findChildWithID(id);
        REQUIRE(b != nullptr);
        CHECK(b->getMouseCursor() == juce::MouseCursor::PointingHandCursor);
        b->setEnabled(false);
        CHECK(b->getMouseCursor() == juce::MouseCursor::NormalCursor);
    }
    CHECK(f.canvas->sourceTile()->editButton().getMouseCursor() == juce::MouseCursor::PointingHandCursor);
    CHECK(f.canvas->sinkTile()->editButton().getMouseCursor() == juce::MouseCursor::PointingHandCursor);
}

namespace
{
const juce::KeyPress cmdUp { juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0 };
const juce::KeyPress cmdDown { juce::KeyPress::downKey, juce::ModifierKeys::commandModifier, 0 };
struct MoveFix : UiFix
{
    juce::StringArray said;
    using UiFix::UiFix;
    void listen() { canvas->announce = [this](const juce::String& s) { said.add(s); }; }
};
}

TEST_CASE("reorder: Cmd+Up/Down moves the selected node, keeps its tile and selection, announces")
{
    MoveFix f;
    f.listen();
    CHECK_FALSE(f.canvas->handleShortcut(cmdUp)); // nothing selected
    f.canvas->setSelectedEntry(NodeCanvas::sourceEntryId);
    CHECK_FALSE(f.canvas->handleShortcut(cmdDown)); // the Input tile is fixed
    const auto id = f.c.entryId(2);
    auto* tile = f.canvas->tileForEntry(id);
    f.canvas->setSelectedEntry(id);
    CHECK_FALSE(f.canvas->handleShortcut(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(f.canvas->handleShortcut(cmdUp));
    CHECK(f.c.indexOf(id) == 1);
    CHECK(f.canvas->nodeTile(1) == tile);
    CHECK(f.canvas->selectedEntry() == id);
    CHECK(f.canvas->handleShortcut(cmdDown));
    auto* live = f.c.liveNode(id);
    CHECK(f.canvas->handleShortcut(cmdDown));
    CHECK(f.c.liveNode(id) == live); // already last: no rebuild
    CHECK(f.said == juce::StringArray { "EQ moved to position 2 of 3", "EQ moved to position 3 of 3", "EQ is already last" });
    f.said.clear();
    f.canvas->moveBy(f.c.entryId(0), -1);
    CHECK(f.said == juce::StringArray { "Gain is already first" });
}

TEST_CASE("reorder: a move asked for while one is running is ignored, as is one during a drag")
{
    MoveFix f;
    f.listen();
    const auto gain = f.c.entryId(0), eq = f.c.entryId(2);
    int focused = 0;
    f.canvas->focusTile = [&](NodeTile&) { ++focused; };
    f.canvas->setSelectedEntry(eq);
    // a key repeat delivered by a message loop that plugin code runs inside controller.move()
    f.c.beforeChange = [&] { f.canvas->moveBy(eq, -1); CHECK(f.canvas->handleShortcut(cmdUp)); };
    f.canvas->moveBy(gain, 1);
    f.c.beforeChange = nullptr;
    CHECK(f.tileNames() == std::vector<juce::String> { "Noise Gate", "Gain", "EQ" });
    CHECK(f.said == juce::StringArray { "Gain moved to position 2 of 3" });
    CHECK(focused == 0); // the focus stays where it is (#148)

    auto* t = f.canvas->tileForEntry(gain);
    t->mouseDown(mouseEvent(*t, { 8.f, 30.f }, false));
    t->mouseDrag(mouseEvent(*t, { 8.f, 40.f }, true));
    REQUIRE(t->isDragging());
    CHECK(f.canvas->handleShortcut(cmdUp));
    CHECK(f.c.indexOf(eq) == 2);
    CHECK(f.said.size() == 1);
}

TEST_CASE("reorder: the chain list leaves Cmd+Up/Down alone and a moved tile scrolls into view")
{
    MoveFix f { "gain", "gate", "eq", "gain", "gate", "eq", "gain", "gate" };
    f.listen();
    f.canvas->setBounds(0, 0, 320, 560);
    auto& view = f.canvas->chainView();
    REQUIRE(view.getVerticalScrollBar().isVisible());
    CHECK_FALSE(view.keyPressed(cmdUp)); // it is between a focused tile button and the window
    CHECK_FALSE(view.keyPressed(cmdDown));
    const auto id = f.c.entryId(0);
    for (int i = 0; i < 7; ++i) f.canvas->moveBy(id, 1);
    CHECK(f.c.indexOf(id) == 7);
    CHECK(view.getViewArea().contains(f.canvas->tileForEntry(id)->getBounds()));
}

TEST_CASE("reorder: Move up / Move down are press actions for screen readers, and no Tab stops")
{
    MoveFix f;
    f.listen();
    f.canvas->addToDesktop(0); // never made visible; accessibility handlers need a window
    auto* t = f.canvas->nodeTile(0);
    juce::AccessibilityHandler* handlers[2] {};
    int i = 0;
    for (auto* b : { &t->moveUpButton(), &t->moveDownButton() })
    {
        CHECK_FALSE(b->getWantsKeyboardFocus());
        CHECK(b->isEnabled());
        handlers[i] = b->getAccessibilityHandler();
        REQUIRE(handlers[i] != nullptr);
        CHECK(handlers[i]->getRole() == juce::AccessibilityRole::button);
        CHECK(handlers[i++]->getActions().contains(juce::AccessibilityActionType::press));
    }
    handlers[1]->getActions().invoke(juce::AccessibilityActionType::press);
    REQUIRE(pumpUntil([&] { return !f.said.isEmpty(); })); // button presses are asynchronous
    CHECK(f.canvas->nodeTile(1) == t);
    CHECK(t->moveDownButton().getAccessibilityHandler() == handlers[1]); // the VoiceOver cursor stays on it
    CHECK(f.said == juce::StringArray { "Gain moved to position 2 of 3" });
    f.canvas->removeFromDesktop();
}

TEST_CASE("tile buttons: a focus ring for keyboard focus, none after a click, also restored focus")
{
    UiFix f;
    auto* t = f.canvas->nodeTile(0);
    const auto shot = [&] { return t->createComponentSnapshot(t->getLocalBounds()); };
    const auto same = [](const juce::Image& a, const juce::Image& b)
    {
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return false;
        return true;
    };
    const auto plain = shot();
    for (auto* b : { &t->removeButton(), &t->bypassButton(), &t->editButton() })
    {
        juce::Component& c = *b;
        c.focusGained(juce::Component::focusChangedByMouseClick);
        CHECK(same(shot(), plain));
        c.focusLost(juce::Component::focusChangedDirectly);
        c.focusGained(juce::Component::focusChangedDirectly); // the window is activated again, or a Remove handed it on
        CHECK(same(shot(), plain));
        CHECK_FALSE(t->hasKeyboardRing());
        c.focusGained(juce::Component::focusChangedByTabKey);
        CHECK_FALSE(same(shot(), plain));
        c.focusLost(juce::Component::focusChangedDirectly); // no component has the focus: the window lost it
        CHECK(same(shot(), plain));
        c.focusGained(juce::Component::focusChangedDirectly);
        CHECK_FALSE(same(shot(), plain));
        t->mouseDown(mouseEvent(*t, { 100.f, 30.f }, false)); // a click on the body of the same tile
        CHECK(same(shot(), plain));
        c.focusLost(juce::Component::focusChangedDirectly);
    }
}

TEST_CASE("reorder: the tile focused from the keyboard wins over the selection, and gets the focus back")
{
    MoveFix f;
    f.listen();
    const auto gain = f.c.entryId(0), eq = f.c.entryId(2);
    std::vector<NodeTile*> focused;
    f.canvas->focusTile = [&](NodeTile& t) { focused.push_back(&t); };
    f.canvas->setSelectedEntry(eq);
    juce::Component& edit = f.canvas->tileForEntry(gain)->editButton();
    edit.focusGained(juce::Component::focusChangedDirectly); // left there by a mouse click on another tile's Remove
    CHECK(f.canvas->handleShortcut(cmdUp));
    CHECK(f.c.indexOf(eq) == 1);
    CHECK(f.c.indexOf(gain) == 0);
    CHECK(focused == std::vector<NodeTile*> { f.canvas->tileForEntry(eq) });

    edit.focusGained(juce::Component::focusChangedByTabKey);
    CHECK(f.canvas->handleShortcut(cmdDown));
    CHECK(f.c.indexOf(gain) == 1);
    CHECK(f.canvas->selectedEntry() == eq);

    focused.clear();
    CHECK(f.canvas->moveBy(gain, 1)); // the action for screen readers does not move the focus (#148)
    CHECK(f.canvas->moveBy(gain, -1));
    CHECK(focused.empty());
    edit.focusLost(juce::Component::focusChangedDirectly);
    CHECK(f.canvas->handleShortcut(cmdUp)); // EQ is first now: nothing moves, the focus stays where it is
    CHECK(f.said[f.said.size() - 1] == "EQ is already first");
    CHECK(focused.empty());
}

TEST_CASE("reorder: nothing is announced for a node removed before or during the move")
{
    MoveFix f;
    f.listen();
    const auto gain = f.c.entryId(0), gate = f.c.entryId(1);
    f.c.beforeChange = [&] // the entry is gone, its tile not rebuilt yet
    {
        f.c.beforeChange = nullptr;
        CHECK_FALSE(f.canvas->moveBy(gain, 1));
        CHECK_FALSE(f.canvas->moveBy(gain, -1)); // not "already first" either
    };
    f.c.remove(gain);
    f.c.beforeChange = [&] // removed while the move's plugins are re-created
    {
        f.c.beforeChange = nullptr;
        f.c.remove(gate);
    };
    CHECK_FALSE(f.canvas->moveBy(gate, 1));
    CHECK(f.said.isEmpty());
}

TEST_CASE("reorder: the Move actions leave the mouse to the tile")
{
    UiFix f;
    auto* t = f.canvas->nodeTile(0);
    for (auto* b : { &t->moveUpButton(), &t->moveDownButton() })
        CHECK(t->getComponentAt(b->getBounds().getCentre()) == t);
}

TEST_CASE("reorder: after a removal from the keyboard the next tile gets the ring, after a click none does")
{
    UiFix f { "gain", "gate", "eq", "limiter" };
    std::vector<NodeTile*> focused;
    f.canvas->focusTile = [&](NodeTile& t) { focused.push_back(&t); };
    const auto removeTabbed = [&](int i)
    {
        auto& b = f.canvas->nodeTile(i)->removeButton();
        static_cast<juce::Component&>(b).focusGained(juce::Component::focusChangedByTabKey);
        click(b);
    };
    removeTabbed(1);
    CHECK(focused == std::vector<NodeTile*> { f.canvas->nodeTile(1) }); // the one that moved up into its place
    focused.clear();
    removeTabbed(2); // the last one
    CHECK(focused == std::vector<NodeTile*> { f.canvas->nodeTile(1) });

    focused.clear();
    auto& b = f.canvas->nodeTile(0)->removeButton();
    juce::Component& c = b;
    c.focusGained(juce::Component::focusChangedByTabKey);
    c.mouseDown(mouseEvent(c, { 8.f, 8.f }, false)); // a click on the tabbed-to button
    CHECK_FALSE(f.canvas->nodeTile(0)->hasKeyboardRing());
    click(b);
    CHECK(focused.empty());
    CHECK(f.c.size() == 1);

    removeTabbed(0); // nothing left to focus
    CHECK(focused.empty());
    CHECK(f.c.size() == 0);
}

TEST_CASE("reorder: a removal from the keyboard copes with plugin code that removes more nodes")
{
    UiFix f;
    std::vector<NodeTile*> focused;
    f.canvas->focusTile = [&](NodeTile& t) { focused.push_back(&t); };
    const auto removeTabbedWhileRemoving = [&](int i, ChainController::EntryId other)
    {
        f.c.beforeChange = [&f, other] { f.c.beforeChange = nullptr; f.c.remove(other); };
        auto& b = f.canvas->nodeTile(i)->removeButton();
        static_cast<juce::Component&>(b).focusGained(juce::Component::focusChangedByTabKey);
        click(b);
    };
    removeTabbedWhileRemoving(2, f.c.entryId(1)); // index 2 is past the end by then
    CHECK(focused == std::vector<NodeTile*> { f.canvas->nodeTile(0) });
    focused.clear();
    f.c.insert(1, "eq");
    removeTabbedWhileRemoving(0, f.c.entryId(1)); // the chain ends up empty
    CHECK(focused.empty());
    CHECK(f.c.size() == 0);
}

TEST_CASE("sidebar model: the Output tile says when the microphone is muted (#20)")
{
    UiFix f;
    auto m = model();
    m.muted = true;
    f.canvas->setModel(m);
    CHECK(f.canvas->sinkTile()->subtitle() == "Muted - BlackHole 2ch");
    m.sinkUid = "gone";
    f.canvas->setModel(m);
    CHECK(f.canvas->sinkTile()->subtitle() == "Muted - No output");
    m = model();
    f.canvas->setModel(m);
    CHECK(f.canvas->sinkTile()->subtitle() == "BlackHole 2ch");
}
