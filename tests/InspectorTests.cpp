#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "ChainHarness.h"
#include "nodes/BuiltInNodes.h"
#include "nodes/EqNode.h"
#include "nodes/GainNode.h"
#include "ui/Inspector.h"
using namespace micchain;
using namespace micchain::test;
using Catch::Approx;

namespace
{
struct Fix
{
    NodeRegistry r = [] { NodeRegistry x; registerBuiltInNodes(x); return x; }();
    Rig rig { 1.f };
    ChainController c { rig.e, r };
};
float get(NodeBase& n, const char* id) { return n.apvts.getRawParameterValue(id)->load(); }
void set(NodeBase& n, const char* id, float real)
{
    auto* p = n.apvts.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(real));
}
template <class T> T* as(juce::Component* c) { return dynamic_cast<T*>(c); }
}

TEST_CASE("Inspector: gain node gets a slider for gain and a toggle for invert")
{
    micchain::GainNode g;
    Inspector ins; ins.setSize(400, 300);
    ins.setNode(&g);
    CHECK(ins.node() == &g);
    CHECK(as<juce::Slider>(ins.control("gain")) != nullptr);
    CHECK(as<juce::ToggleButton>(ins.control("invert")) != nullptr);
    CHECK(ins.eqEditor() == nullptr);
}

TEST_CASE("Inspector: slider and toggle are bound to the apvts both ways")
{
    micchain::GainNode g;
    Inspector ins; ins.setSize(400, 300);
    ins.setNode(&g);
    auto* s = as<juce::Slider>(ins.control("gain"));
    auto* t = as<juce::ToggleButton>(ins.control("invert"));
    REQUIRE(s); REQUIRE(t);

    s->setValue(-6.0, juce::sendNotificationSync);
    CHECK(get(g, "gain") == Approx(-6.f).margin(0.01));
    set(g, "gain", 3.f);
    CHECK(s->getValue() == Approx(3.0).margin(0.01));

    t->setToggleState(true, juce::sendNotificationSync);
    CHECK(get(g, "invert") > 0.5f);
    set(g, "invert", 0.f);
    CHECK_FALSE(t->getToggleState());
}

TEST_CASE("Inspector: setNode(nullptr) removes the controls; switching nodes replaces them")
{
    Fix f; f.c.insert(0, "gain"); f.c.insert(1, "compressor");
    Inspector ins; ins.setSize(400, 300);
    ins.setNode(f.c.liveNode(f.c.entryId(0)));
    REQUIRE(ins.control("gain") != nullptr);
    ins.setNode(f.c.liveNode(f.c.entryId(1)));
    CHECK(ins.control("gain") == nullptr);
    CHECK(ins.control("threshold") != nullptr);
    ins.setNode(nullptr);
    CHECK(ins.node() == nullptr);
    CHECK(ins.control("threshold") == nullptr);
    CHECK(ins.control("gain") == nullptr);
    CHECK(ins.getNumChildComponents() == 0);
}

TEST_CASE("Inspector: compressor detector is a ComboBox bound to the choice param; thresholds are sliders")
{
    Fix f; f.c.insert(0, "compressor");
    auto* n = f.c.liveNode(f.c.entryId(0));
    Inspector ins; ins.setSize(400, 400);
    ins.setNode(n);
    auto* cb = as<juce::ComboBox>(ins.control("detector"));
    REQUIRE(cb);
    CHECK(cb->getNumItems() >= 2);
    cb->setSelectedItemIndex(1, juce::sendNotificationSync);
    CHECK(get(*n, "detector") == Approx(1.f));
    CHECK(as<juce::Slider>(ins.control("ratio")) != nullptr);
}

TEST_CASE("Inspector: EQ node shows an EqCurveEditor above the generic controls")
{
    Fix f; f.c.insert(0, "eq"); f.c.insert(1, "gain");
    Inspector ins; ins.setSize(600, 600);
    ins.setNode(f.c.liveNode(f.c.entryId(0)));
    auto* ed = ins.eqEditor();
    REQUIRE(ed != nullptr);
    CHECK(ed->isVisible());
    CHECK(as<juce::Slider>(ins.control("b2_freq")) != nullptr);
    CHECK(ed->getBottom() <= ins.getLocalPoint(ins.control("b2_freq"), juce::Point<int>()).y); // controls live in a scroll panel
    ins.setNode(f.c.liveNode(f.c.entryId(1)));
    CHECK(ins.eqEditor() == nullptr);
}

TEST_CASE("Inspector + controller: re-binds to the new live node after a structural change, clears on removal")
{
    Fix f;
    auto a = f.c.insert(0, "gain"), b = f.c.insert(1, "eq");
    Inspector ins; ins.setSize(600, 600);
    ins.setController(&f.c);
    ins.showEntry(a);
    CHECK(ins.shownEntry() == a);
    auto* before = ins.node();
    CHECK(before == f.c.liveNode(a));
    set(*before, "gain", -9.f);

    f.c.move(a, 1); // rebuild: new node objects, state copied
    auto* after = f.c.liveNode(a);
    CHECK(after != before);
    CHECK(ins.node() == after);
    CHECK(ins.shownEntry() == a);
    auto* s = as<juce::Slider>(ins.control("gain"));
    REQUIRE(s);
    CHECK(s->getValue() == Approx(-9.0).margin(0.01));
    s->setValue(-2.0, juce::sendNotificationSync);
    CHECK(get(*f.c.liveNode(a), "gain") == Approx(-2.f).margin(0.01));

    ins.showEntry(b);
    CHECK(ins.eqEditor() != nullptr);
    f.c.insert(0, "gate");
    CHECK(ins.node() == f.c.liveNode(b));

    f.c.remove(b);
    CHECK(ins.node() == nullptr);
    CHECK(ins.shownEntry() == ChainController::invalidId);
    CHECK(ins.getNumChildComponents() == 0);

    ins.showEntry(9999); // unknown
    CHECK(ins.node() == nullptr);
}

TEST_CASE("Inspector: destroyed before controller does not crash on later changes")
{
    Fix f; auto a = f.c.insert(0, "gain");
    { Inspector ins; ins.setController(&f.c); ins.showEntry(a); }
    f.c.insert(0, "gate");
    SUCCEED();
}

// ---- EqCurveEditor ----
TEST_CASE("EqCurveEditor: freq/x log mapping with exact ends and round-trip")
{
    using E = EqCurveEditor;
    CHECK(E::freqToX(20.0, 800.f) == Approx(0.f).margin(1e-3));
    CHECK(E::freqToX(20000.0, 800.f) == Approx(800.f).margin(1e-2));
    CHECK(E::freqToX(632.455532, 800.f) == Approx(400.f).margin(0.05)); // geometric mean
    CHECK(E::freqToX(10.0, 800.f) <= 0.f + 1e-3);                      // below range: clamped or left of 0, never inside
    for (double hz : { 20.0, 55.0, 440.0, 1000.0, 8000.0, 20000.0 })
        CHECK(E::xToFreq(E::freqToX(hz, 731.f), 731.f) == Approx(hz).epsilon(1e-3));
    CHECK(E::xToFreq(-50.f, 800.f) == Approx(20.0));
    CHECK(E::xToFreq(5000.f, 800.f) == Approx(20000.0));
}

TEST_CASE("EqCurveEditor: gain/y linear mapping +-18 dB with round-trip and clamping")
{
    using E = EqCurveEditor;
    CHECK(E::gainToY(18.0, 200.f) == Approx(0.f).margin(1e-3));
    CHECK(E::gainToY(0.0, 200.f) == Approx(100.f).margin(1e-3));
    CHECK(E::gainToY(-18.0, 200.f) == Approx(200.f).margin(1e-3));
    for (double db : { -18.0, -7.5, 0.0, 4.0, 18.0 })
        CHECK(E::yToGain(E::gainToY(db, 333.f), 333.f) == Approx(db).margin(1e-3));
    CHECK(E::yToGain(-100.f, 200.f) == Approx(18.0));
    CHECK(E::yToGain(900.f, 200.f) == Approx(-18.0));
}

namespace
{
struct EqFix
{
    EqNode n;
    EqCurveEditor ed { n.apvts };
    EqFix() { ed.setSize(800, 200); }
};
}

TEST_CASE("EqCurveEditor: handlePosition follows params; bandAt hit-tests enabled bands only")
{
    EqFix f;
    set(f.n, "b3_freq", 1000.f); set(f.n, "b3_gain", 6.f);
    auto p = f.ed.handlePosition(2);
    CHECK(p.x == Approx(EqCurveEditor::freqToX(1000.0, 800.f)).margin(0.5));
    CHECK(p.y == Approx(EqCurveEditor::gainToY(6.0, 200.f)).margin(0.5));
    CHECK(f.ed.bandAt(p) == 2);
    CHECK(f.ed.bandAt(p + juce::Point<float>(3.f, -3.f)) == 2);
    CHECK(f.ed.bandAt({ 5.f, 5.f }) == -1);

    // band 1 (low cut) is off by default -> no handle to hit; its handle sits on the 0 dB line once on
    auto lc = f.ed.handlePosition(0);
    CHECK(f.ed.bandAt(lc) == -1);
    set(f.n, "b1_on", 1.f);
    CHECK(f.ed.bandAt(f.ed.handlePosition(0)) == 0);
    CHECK(f.ed.handlePosition(0).y == Approx(EqCurveEditor::gainToY(0.0, 200.f)).margin(0.5));

    set(f.n, "b3_on", 0.f);
    CHECK(f.ed.bandAt(p) == -1);
}

TEST_CASE("EqCurveEditor: dragging a bell handle sets freq (x) and gain (y)")
{
    EqFix f;
    f.ed.dragBandTo(3, { EqCurveEditor::freqToX(2000.0, 800.f), EqCurveEditor::gainToY(-5.0, 200.f) });
    CHECK(get(f.n, "b4_freq") == Approx(2000.f).epsilon(0.01));
    CHECK(get(f.n, "b4_gain") == Approx(-5.f).margin(0.1));
    CHECK(get(f.n, "b3_freq") == Approx(400.f).epsilon(0.01)); // others untouched
    CHECK(get(f.n, "b4_q") == Approx(1.f));
    // out of the box -> clamped to params' ranges
    f.ed.dragBandTo(3, { 5000.f, -500.f });
    CHECK(get(f.n, "b4_freq") == Approx(20000.f).epsilon(0.01));
    CHECK(get(f.n, "b4_gain") == Approx(18.f).margin(0.01));
}

TEST_CASE("EqCurveEditor: low cut drag changes freq only, gain param does not exist and nothing else changes")
{
    EqFix f;
    set(f.n, "b1_on", 1.f);
    CHECK(f.n.apvts.getParameter("b1_gain") == nullptr);
    f.ed.dragBandTo(0, { EqCurveEditor::freqToX(200.0, 800.f), 30.f });
    CHECK(get(f.n, "b1_freq") == Approx(200.f).epsilon(0.01));
    f.ed.dragBandTo(0, { EqCurveEditor::freqToX(5000.0, 800.f), 100.f }); // clamped to the 500 Hz max
    CHECK(get(f.n, "b1_freq") == Approx(500.f).epsilon(0.01));
    for (int b = 2; b <= 6; ++b) CHECK(get(f.n, ("b" + juce::String(b) + "_gain").toRawUTF8()) == Approx(0.f));
}

TEST_CASE("EqCurveEditor: drag is a change gesture (begin ... end) on the dragged params")
{
    EqFix f;
    struct L : juce::AudioProcessorParameter::Listener
    {
        int begin = 0, end = 0, changes = 0;
        void parameterValueChanged(int, float) override { ++changes; }
        void parameterGestureChanged(int, bool s) override { s ? ++begin : ++end; }
    } l;
    auto* freq = f.n.apvts.getParameter("b4_freq");
    freq->addListener(&l);
    f.ed.dragBandTo(3, { EqCurveEditor::freqToX(3000.0, 800.f), 100.f });
    freq->removeListener(&l);
    CHECK(l.changes >= 1);
    CHECK(l.begin >= 1);
    CHECK(l.begin == l.end);
}

TEST_CASE("EqCurveEditor: mouse events drag a handle (down on handle, drag, up)")
{
    EqFix f;
    auto start = f.ed.handlePosition(3);
    auto target = juce::Point<float>(EqCurveEditor::freqToX(2500.0, 800.f), EqCurveEditor::gainToY(8.0, 200.f));
    auto ev = [&](juce::Point<float> p, bool dragged)
    {
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        return juce::MouseEvent(src, p, juce::ModifierKeys(), 0.f, 0.f, 0.f, 0.f, 0.f, &f.ed, &f.ed,
                                juce::Time::getCurrentTime(), start, juce::Time::getCurrentTime(), 1, dragged);
    };
    f.ed.mouseDown(ev(start, false));
    f.ed.mouseDrag(ev(target, true));
    f.ed.mouseUp(ev(target, false));
    CHECK(get(f.n, "b4_freq") == Approx(2500.f).epsilon(0.01));
    CHECK(get(f.n, "b4_gain") == Approx(8.f).margin(0.1));
    // a press on empty space grabs nothing
    f.ed.mouseDown(ev({ 2.f, 2.f }, false));
    f.ed.mouseDrag(ev({ 400.f, 100.f }, true));
    f.ed.mouseUp(ev({ 400.f, 100.f }, false));
    CHECK(get(f.n, "b4_freq") == Approx(2500.f).epsilon(0.01));
}

TEST_CASE("EqCurveEditor: wheel scales Q of the band (up = narrower), clamped to 0.1..10")
{
    EqFix f;
    f.ed.scrollBandQ(2, 0.5f);
    CHECK(get(f.n, "b3_q") > 1.f);
    f.ed.scrollBandQ(2, -1.0f);
    CHECK(get(f.n, "b3_q") < 1.f);
    for (int i = 0; i < 100; ++i) f.ed.scrollBandQ(2, 1.f);
    CHECK(get(f.n, "b3_q") == Approx(10.f));
    for (int i = 0; i < 200; ++i) f.ed.scrollBandQ(2, -1.f);
    CHECK(get(f.n, "b3_q") == Approx(0.1f));
    CHECK(get(f.n, "b4_q") == Approx(1.f));
}

TEST_CASE("EqCurveEditor: paints (curve + handles) without crashing")
{
    EqFix f;
    set(f.n, "b4_gain", 9.f);
    juce::Image img(juce::Image::ARGB, 800, 200, true);
    juce::Graphics g(img);
    f.ed.paint(g);
    SUCCEED();
}

TEST_CASE("Inspector: shows 'Editing: <name>' title, cleared with no node")
{
    Fix f; f.c.insert(0, "compressor");
    Inspector ins; ins.setSize(400, 400); ins.setController(&f.c); ins.setRegistry(&f.r);
    CHECK(ins.titleText().isEmpty());
    ins.showEntry(f.c.entryId(0));
    CHECK(ins.titleText() == "Editing: " + f.r.displayName("compressor"));
    ins.setNode(nullptr);
    CHECK(ins.titleText().isEmpty());
}

TEST_CASE("Inspector: scrolls vertically when controls do not fit, not when they do")
{
    Fix f; f.c.insert(0, "eq"); f.c.insert(1, "gain");
    Inspector ins; ins.setController(&f.c); ins.setSize(600, 300);
    ins.showEntry(f.c.entryId(0));
    CHECK(ins.contentHeight() > ins.visibleHeight());
    CHECK(ins.isScrollable());
    ins.setSize(600, 1200);
    CHECK(ins.contentHeight() <= ins.visibleHeight());
    CHECK_FALSE(ins.isScrollable());
    ins.setSize(600, 300);
    ins.showEntry(f.c.entryId(1));
    CHECK(ins.control("gain") != nullptr);
}

TEST_CASE("Inspector: mic panel lists input devices without BlackHole, preselects current, fires uid, refresh is silent")
{
    std::vector<mac::DeviceInfo> devs { { "u1", "Maono Fairy", 1, 0 }, { "bh", "BlackHole 2ch", 2, 2 }, { "spk", "Speakers", 0, 2 }, { "u2", "Scarlett", 2, 0 } };
    Inspector ins; ins.setSize(400, 300);
    juce::StringArray got;
    ins.onMicChanged = [&](juce::String u) { got.add(u); };
    ins.showMic(devs, "u2", "bh");
    CHECK(ins.titleText() == "Editing: Microphone");
    auto& cb = ins.micBox();
    CHECK(cb.getNumItems() == 2);
    CHECK(cb.getItemText(0) == "Maono Fairy");
    CHECK(cb.getText() == "Scarlett");
    ins.setMicModel(devs, "u1", "bh");
    CHECK(cb.getText() == "Maono Fairy");
    CHECK(got.isEmpty());
    cb.setSelectedItemIndex(1, juce::sendNotificationSync);
    CHECK(got == juce::StringArray { "u2" });
    ins.setNode(nullptr);
    CHECK(ins.titleText().isEmpty());
}

TEST_CASE("Inspector: output panel mirrors the header model, fires uid / first channel, refresh is silent, note shows")
{
    HeaderBar::Model m;
    m.devices = { { "u1", "Maono Fairy", 1, 0 }, { "bh", "BlackHole 2ch", 2, 2 }, { "big", "Interface", 0, 4 }, { "ap", "AirPods", 1, 2 } };
    m.bluetoothUids = { "ap" };
    m.micUid = "u1"; m.sinkUid = "bh";
    Inspector ins; ins.setSize(400, 300);
    juce::StringArray sinks; std::vector<int> chs;
    ins.onSinkChanged = [&](juce::String u) { sinks.add(u); };
    ins.onSinkChannelChanged = [&](int c) { chs.push_back(c); };
    ins.showOutput(m);
    CHECK(ins.titleText() == "Editing: Output");
    auto& cb = ins.outputBox(); auto& ch = ins.channelBox();
    CHECK(cb.getNumItems() == 3);
    CHECK(cb.getItemText(2) == "AirPods (Bluetooth)");
    CHECK(cb.getText() == "BlackHole 2ch");
    CHECK(ch.getNumItems() == 1);
    m.sinkUid = "big"; m.sinkChannel = 2; ins.setOutputModel(m);
    CHECK(cb.getText() == "Interface");
    CHECK(ch.getNumItems() == 2); CHECK(ch.getText() == "3-4");
    CHECK(sinks.isEmpty()); CHECK(chs.empty());
    cb.setSelectedItemIndex(0, juce::sendNotificationSync);
    CHECK(sinks == juce::StringArray { "bh" });
    ch.setSelectedItemIndex(0, juce::sendNotificationSync);
    REQUIRE(chs.size() == 1); CHECK(chs[0] == 0);
    CHECK(ins.outputNote().isEmpty());
    ins.setOutputNote("Not 2 channels");
    CHECK(ins.outputNote() == "Not 2 channels");
    ins.setNode(nullptr);
    CHECK(ins.titleText().isEmpty());
}
