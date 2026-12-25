#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "ChainHarness.h"
#include "nodes/BuiltInNodes.h"
#include "nodes/EqNode.h"
#include "nodes/GainNode.h"
#include "ui/Inspector.h"
#include "ui/HeaderBar.h"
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

TEST_CASE("Inspector: de-esser shows frequency, threshold and range sliders")
{
    Fix f; f.c.insert(0, "deesser");
    REQUIRE(f.c.size() == 1);
    Inspector ins; ins.setSize(400, 400);
    ins.setNode(f.c.liveNode(f.c.entryId(0)));
    auto* freq = as<juce::Slider>(ins.control("frequency"));
    REQUIRE(freq != nullptr);
    CHECK(freq->getMinimum() == Approx(4000.0));
    CHECK(freq->getMaximum() == Approx(10000.0));
    CHECK(as<juce::Slider>(ins.control("threshold")) != nullptr);
    CHECK(as<juce::Slider>(ins.control("range")) != nullptr);
    CHECK(ins.eqEditor() == nullptr);
}

TEST_CASE("Inspector: pitch shift shows pitch and formant sliders")
{
    Fix f; f.c.insert(0, "pitch");
    REQUIRE(f.c.size() == 1);
    Inspector ins; ins.setSize(400, 400);
    ins.setNode(f.c.liveNode(f.c.entryId(0)));
    for (auto id : { "pitch", "formant" })
    {
        auto* slider = as<juce::Slider>(ins.control(id));
        REQUIRE(slider != nullptr);
        CHECK(slider->getMinimum() == Approx(-3.0));
        CHECK(slider->getMaximum() == Approx(0.0));
        CHECK(slider->getInterval() == Approx(0.1));
    }
    CHECK(ins.eqEditor() == nullptr);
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

TEST_CASE("Inspector: shows 'MicChain: <name>' title, cleared with no node")
{
    Fix f; f.c.insert(0, "compressor");
    Inspector ins; ins.setSize(400, 400); ins.setController(&f.c); ins.setRegistry(&f.r);
    CHECK(ins.titleText().isEmpty());
    ins.showEntry(f.c.entryId(0));
    CHECK(ins.titleText() == "MicChain: " + f.r.displayName("compressor"));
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

TEST_CASE("Inspector: input panel lists input devices without BlackHole, preselects current, fires uid, refresh is silent")
{
    HeaderBar::Model m;
    m.devices = { { "u1", "Maono Fairy", 1, 0 }, { "bh", "BlackHole 2ch", 2, 2 }, { "spk", "Speakers", 0, 2 }, { "u2", "Scarlett", 2, 0 } };
    m.micUid = "u2"; m.sinkUid = "bh"; m.status = "Running"; m.defaultInputUid = "u1";
    Inspector ins; ins.setSize(500, 300);
    juce::StringArray got;
    ins.onMicChanged = [&](juce::String u) { got.add(u); };
    ins.showInput(m);
    CHECK(ins.titleText() == "MicChain: Input");
    auto& cb = ins.micBox();
    CHECK(cb.getNumItems() == 3);
    CHECK(cb.getItemText(0) == "Default (Maono Fairy)");
    CHECK(cb.getItemText(1) == "Maono Fairy");
    CHECK(cb.getText() == "Scarlett");
    CHECK(cb.getBounds() == juce::Rectangle<int>(128, 63, 500 - 128 - 12, 18)); // first row y 62, dropdown 18 px centred
    m.micUid = "u1"; ins.setInputModel(m);
    CHECK(cb.getText() == "Maono Fairy");
    CHECK(got.isEmpty());
    cb.setSelectedItemIndex(2, juce::sendNotificationSync);
    cb.setSelectedItemIndex(0, juce::sendNotificationSync);
    CHECK(got == juce::StringArray { "u2", "" });
    ins.setNode(nullptr);
    CHECK(ins.titleText().isEmpty());
}

TEST_CASE("Inspector: a note explains Default when the macOS input is MicChain's output, in every mode")
{
    HeaderBar::Model m;
    m.devices = { { "u1", "Maono Fairy", 1, 0 }, { "bh", "BlackHole 2ch", 2, 2 } };
    m.sinkUid = "bh"; m.defaultInputUid = "bh"; m.micFollowsDefault = true;
    Inspector ins; ins.setSize(500, 300);
    ins.showInput(m);
    const juce::String note = "The Mac's default input is MicChain's output,\nso MicChain would hear itself. Choose a microphone here,\n"
                              "or another input in System Settings > Sound.";
    for (auto mode : { ListenMode::Off, ListenMode::Auto, ListenMode::On })
    {
        m.listenMode = mode;
        m.status = mode == ListenMode::On ? "Error: the Mac's default input is MicChain's output" : "Stopped (mic released)";
        ins.setInputModel(m);
        CHECK(ins.inputNote() == note);
    }
    // Readable in the narrowest window (826 minus the 320 sidebar): every line fits, and the label is tall enough for all.
    ins.setSize(506, 560);
    std::function<juce::Label*(juce::Component&)> find = [&](juce::Component& c) -> juce::Label*
    {
        if (auto* l = dynamic_cast<juce::Label*>(&c)) if (l->getText() == note) return l;
        for (auto* child : c.getChildren()) if (auto* l = find(*child)) return l;
        return nullptr;
    };
    auto* label = find(ins);
    REQUIRE(label != nullptr);
    const auto lines = juce::StringArray::fromLines(label->getText());
    CHECK(label->getHeight() >= lines.size() * 16);
    for (auto& line : lines) CHECK(juce::GlyphArrangement::getStringWidth(label->getFont(), line) <= (float) label->getWidth());
    m.micFollowsDefault = false; m.status = "Running"; ins.setInputModel(m);
    CHECK(ins.inputNote().isEmpty());
    m.micFollowsDefault = true; m.defaultInputUid = {}; m.sinkUid = {}; ins.setInputModel(m); // no devices at all is not this case
    CHECK(ins.inputNote().isEmpty());
}

TEST_CASE("Inspector: Listening Mode items carry the live status, Auto disabled when unavailable, refresh never fires")
{
    HeaderBar::Model m;
    m.listenMode = ListenMode::Auto; m.status = "Auto: waiting for an app to use BlackHole";
    Inspector ins; ins.setSize(500, 300);
    std::vector<ListenMode> got;
    ins.onListenModeChanged = [&](ListenMode x) { got.push_back(x); };
    ins.showInput(m);
    auto& lb = ins.listenBox();
    REQUIRE(lb.getNumItems() == 3);
    CHECK(lb.getText() == "Auto: waiting for an app to use BlackHole");
    CHECK(lb.getItemText(0) == "Off");
    CHECK(lb.getItemText(1) == "On");
    CHECK(lb.getY() == 62 + 26 + 1); // dropdown rows: 26 px pitch (design box y 89)
    CHECK(lb.getTooltip().isNotEmpty());

    m.listenMode = ListenMode::On; m.status = "Running | Speakers may echo"; ins.setInputModel(m);
    CHECK(lb.getText() == "On: running");
    CHECK(lb.getItemText(2) == "Auto");
    CHECK(lb.isItemEnabled(3));

    m.autoAvailable = false; ins.setInputModel(m);
    CHECK(lb.getItemText(2) == "Auto (needs a virtual output)");
    CHECK_FALSE(lb.isItemEnabled(3));
    m.listenMode = ListenMode::Auto; ins.setInputModel(m);
    CHECK(lb.getText() == "Auto: needs a virtual output like BlackHole, running as On");
    CHECK(got.empty());

    m.autoAvailable = true; m.listenMode = ListenMode::On; ins.setInputModel(m);
    lb.setSelectedId(1, juce::sendNotificationSync);
    REQUIRE(got.size() == 1);
    CHECK(got[0] == ListenMode::Off);
}

TEST_CASE("Inspector: input Error note shows only for an Error: status")
{
    HeaderBar::Model m; m.status = "Running";
    Inspector ins; ins.setSize(500, 300);
    ins.showInput(m);
    CHECK(ins.inputNote().isEmpty());
    m.status = "Error: device lost"; ins.setInputModel(m); // arrives while the screen is open
    CHECK(ins.inputNote() == "Error: device lost");
    juce::Component* noteLabel = nullptr;
    for (auto* c : ins.getChildren())
        if (auto* l = dynamic_cast<juce::Label*>(c); l != nullptr && l->getText() == "Error: device lost") noteLabel = l;
    REQUIRE(noteLabel != nullptr);
    CHECK(noteLabel->getHeight() > 0);
    CHECK(noteLabel->getY() >= ins.listenBox().getBottom());
    m.status = "Running"; ins.setInputModel(m);
    CHECK(noteLabel->getHeight() == 0);
}

TEST_CASE("Inspector: denied microphone access explains itself and opens System Settings", "[ui]")
{
    HeaderBar::Model m;
    m.micAccess = mac::MicAccess::denied; m.status = "Error: microphone access is off";
    Inspector ins; ins.setSize(500, 300);
    juce::Array<juce::URL> opened;
    ins.openUrl = [&](const juce::URL& u) { opened.add(u); return true; };
    ins.showInput(m);
    auto& b = ins.micSettingsButton();
    CHECK(ins.inputNote().startsWith(m.status));
    CHECK(ins.inputNote().contains("Privacy & Security"));
    CHECK(ins.inputNote().contains("quit and reopen"));
    REQUIRE(b.isVisible());
    CHECK(b.getParentComponent() == &ins);
    juce::Component* note = nullptr;
    for (auto* c : ins.getChildren())
        if (auto* l = dynamic_cast<juce::Label*>(c); l != nullptr && l->getText() == ins.inputNote()) note = l;
    REQUIRE(note != nullptr);
    CHECK(note->getHeight() == 3 * 16 + 2);
    CHECK(b.getY() == note->getBottom() + 8);
    CHECK(b.getX() == body::pad);
    CHECK(b.getWidth() == 172); CHECK(b.getHeight() == 23);

    REQUIRE(b.onClick != nullptr);
    b.onClick();
    REQUIRE(opened.size() == 1);
    CHECK(opened[0] == Inspector::micSettingsUrl);
    CHECK(opened[0].toString(true) == "x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone");

    m.micAccess = mac::MicAccess::authorized; m.status = "Running"; ins.setInputModel(m);
    CHECK_FALSE(b.isVisible());
    CHECK(ins.inputNote().isEmpty());

    m.micAccess = mac::MicAccess::restricted; m.status = "Error: microphone access is restricted on this Mac"; ins.setInputModel(m);
    CHECK(ins.inputNote() == m.status);
    CHECK_FALSE(b.isVisible());

    m.micAccess = mac::MicAccess::denied; m.listenMode = ListenMode::Off; m.status = "Stopped (mic released)"; ins.setInputModel(m);
    CHECK(ins.inputNote().isEmpty());
    CHECK_FALSE(b.isVisible());

    // the advice belongs to the access error only
    m.listenMode = ListenMode::On; m.status = "Error: No output device"; ins.setInputModel(m);
    CHECK(ins.inputNote() == m.status);
    CHECK_FALSE(b.isVisible());

    // the button's shadow lies outside its bounds: showing or hiding it repaints the screen
    struct Spy : juce::CachedComponentImage
    {
        int& full;
        explicit Spy(int& n) : full(n) {}
        void paint(juce::Graphics&) override {}
        bool invalidateAll() override { ++full; return true; }
        bool invalidate(const juce::Rectangle<int>&) override { return true; }
        void releaseResources() override {}
    };
    int full = 0;
    ins.setVisible(true); // an invisible component drops repaints
    ins.setCachedComponentImage(new Spy(full));
    m.status = "Error: microphone access is off"; ins.setInputModel(m);
    CHECK(b.isVisible());
    CHECK(full > 0);
    full = 0;
    m.status = "Running"; ins.setInputModel(m);
    CHECK(full > 0);
    ins.setCachedComponentImage(nullptr);
    ins.showOutput(m);
    CHECK(b.getParentComponent() == nullptr);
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
    CHECK(ins.titleText() == "MicChain: Output");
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

TEST_CASE("Inspector: Output rows (Testing output, Testing level, Buffer size) fire their callbacks; setOutputModel fires none")
{
    HeaderBar::Model m;
    m.devices = { { "u1", "Mic", 1, 0 }, { "bh", "BlackHole 2ch", 2, 2 }, { "hp", "Headphones", 0, 2 } };
    m.micUid = "u1"; m.sinkUid = "bh"; m.bufferSize = 128; m.monitorGainDb = -24.f;
    Inspector ins; ins.setSize(500, 400);
    int fired = 0;
    juce::StringArray mons; std::vector<float> gains; std::vector<int> bufs;
    ins.onSinkChanged = [&](juce::String) { ++fired; };
    ins.onSinkChannelChanged = [&](int) { ++fired; };
    ins.onMonitorChanged = [&](juce::String u) { mons.add(u); };
    ins.onMonitorGainChanged = [&](float db) { gains.push_back(db); };
    ins.onBufferSizeChanged = [&](int n) { bufs.push_back(n); };
    ins.showOutput(m);
    auto& mon = ins.monitorBox(); auto& buf = ins.bufferBox(); auto& lvl = ins.monitorLevel();
    CHECK(mon.getItemText(0) == "None");
    CHECK(mon.getText() == "None");
    CHECK(buf.getText() == "128");
    CHECK_FALSE(lvl.isVisible()); // monitor = None
    CHECK(buf.getY() == 62 + 2 * 26 + 1); // Output, Channels, Buffer size, separator, Testing output

    m.monitorUid = "hp"; m.bufferSize = 64; m.monitorGainDb = -30.f;
    ins.setOutputModel(m);
    CHECK(mon.getText() == "Headphones");
    CHECK(lvl.isVisible());
    CHECK(lvl.getValue() == Approx(-30.0));
    CHECK(lvl.getTextFromValue(-24.0) == "-24 dB");
    CHECK(buf.getText() == "64");
    CHECK(buf.getY() == 62 + 2 * 26 + 1);    // unchanged: above the separator
    CHECK(lvl.getY() == mon.getY() - 1 + 27); // dropdown -> slider: 27
    CHECK(fired == 0); CHECK(mons.isEmpty()); CHECK(gains.empty()); CHECK(bufs.empty());

    mon.setSelectedItemIndex(0, juce::sendNotificationSync);
    CHECK(mons == juce::StringArray { "" });
    lvl.setValue(-12.0, juce::sendNotificationSync);
    REQUIRE(gains.size() == 1); CHECK(gains[0] == Approx(-12.f));
    buf.setSelectedId(2, juce::sendNotificationSync);
    REQUIRE(bufs.size() == 1); CHECK(bufs[0] == 128);

    m.monitorUid = ""; ins.setOutputModel(m);
    CHECK_FALSE(lvl.isVisible());
}

TEST_CASE("Inspector: Output row order, separator between the settings and the Testing group, help icons after the labels", "[ui]")
{
    HeaderBar::Model m;
    m.devices = { { "u1", "Mic", 1, 0 }, { "bh", "BlackHole 2ch", 2, 2 }, { "hp", "Headphones", 0, 2 } };
    m.micUid = "u1"; m.sinkUid = "bh"; m.monitorUid = "hp";
    Inspector ins; ins.setSize(500, 400);
    ins.showOutput(m);
    auto& out = ins.outputBox(); auto& ch = ins.channelBox(); auto& buf = ins.bufferBox(); auto& mon = ins.monitorBox(); auto& lvl = ins.monitorLevel();
    REQUIRE(lvl.isVisible());
    CHECK(out.getY() == 63); CHECK(ch.getY() == 89); CHECK(buf.getY() == 115);
    const int sep = ins.outputSeparatorY();
    CHECK(sep == 62 + 2 * 26 + 20 + 12);       // 12 px below the Buffer size row
    CHECK(buf.getBottom() < sep);
    CHECK(mon.getY() - 1 == sep + 1 + 12);     // Testing output row 12 px below the line
    CHECK(lvl.getY() > mon.getBottom());
    for (auto* h : { &ins.channelHelp(), &ins.bufferHelp(), &ins.monitorHelp() })
    {
        CHECK(h->isVisible());
        CHECK(h->getParentComponent() == &ins);
        CHECK(h->getTooltip().isNotEmpty());
        CHECK(h->getWidth() == theme::HelpIcon::size);
        CHECK(h->getRight() < body::controlX); // between the label text and the control
    }
    auto rowOf = [](juce::Component& c) { return c.getBounds().getCentreY(); };
    CHECK(std::abs(ins.channelHelp().getBounds().getCentreY() - rowOf(ch)) <= 1);
    CHECK(std::abs(ins.bufferHelp().getBounds().getCentreY() - rowOf(buf)) <= 1);
    CHECK(std::abs(ins.monitorHelp().getBounds().getCentreY() - rowOf(mon)) <= 1);
    CHECK(ins.bufferHelp().getTooltip().contains("2.7 ms"));
    CHECK(ins.monitorHelp().getTooltip().contains("Testing level"));
    ins.setNode(nullptr);
    CHECK(ins.outputSeparatorY() == -1);
    CHECK(ins.channelHelp().getParentComponent() == nullptr);
}

TEST_CASE("Inspector: Output note and Install BlackHole sit between the output block and the separator; hidden ones take no space", "[ui]")
{
    HeaderBar::Model m;
    m.devices = { { "u1", "Mic", 1, 0 }, { "spk", "Speakers", 0, 2 } };
    m.micUid = "u1"; m.sinkUid = "spk"; m.blackHoleInstalled = false;
    Inspector ins; ins.setSize(500, 400);
    juce::Array<juce::URL> opened;
    ins.openUrl = [&](const juce::URL& u) { opened.add(u); return true; };
    int fired = 0;
    ins.onSinkChanged = [&](juce::String) { ++fired; };
    ins.onSinkChannelChanged = [&](int) { ++fired; };
    ins.onMonitorChanged = [&](juce::String) { ++fired; };
    ins.onBufferSizeChanged = [&](int) { ++fired; };
    ins.showOutput(m);
    auto& buf = ins.bufferBox(); auto& mon = ins.monitorBox(); auto& bh = ins.blackHoleButton(); auto& help = ins.blackHoleHelp();
    auto& note = ins.outputNoteLabel();

    // no note: Buffer size -> button -> separator -> Testing group
    REQUIRE(bh.isVisible()); REQUIRE(help.isVisible());
    CHECK(bh.getButtonText() == "Install BlackHole");
    CHECK(note.getHeight() == 0);
    CHECK(bh.getX() == body::pad);
    CHECK(bh.getWidth() == 172); CHECK(bh.getHeight() == 23); // Scan Plugins size
    CHECK(bh.getY() == buf.getBottom() + 9);
    CHECK(help.getX() == bh.getRight() + 6);
    CHECK(std::abs(help.getBounds().getCentreY() - bh.getBounds().getCentreY()) <= 1);
    CHECK(help.getTooltip().contains("BlackHole 2ch"));
    CHECK(ins.outputSeparatorY() == bh.getBottom() + 12);
    CHECK(mon.getY() - 1 == ins.outputSeparatorY() + 1 + 12);

    // note: Buffer size -> note -> button -> separator, no overlaps
    ins.setOutputNote("Line one\nLine two");
    CHECK(note.getHeight() == 2 * 16 + 2);
    CHECK(note.getY() == buf.getBottom() + 8);
    CHECK(bh.getY() == note.getBottom() + 8);
    CHECK(ins.outputSeparatorY() == bh.getBottom() + 12);
    CHECK(mon.getY() > ins.outputSeparatorY());

    // click -> the injected launcher gets the official page
    bh.onClick(); // sync, unlike triggerClick()
    REQUIRE(opened.size() == 1);
    CHECK(opened[0].toString(false) == "https://existential.audio/blackhole/");

    // BlackHole appears (live refresh): button + "?" hide, the separator moves up to the note; no callbacks
    m.devices.push_back({ "bh", "BlackHole 2ch", 2, 2 }); m.blackHoleInstalled = true;
    ins.setOutputModel(m);
    CHECK_FALSE(bh.isVisible()); CHECK_FALSE(help.isVisible());
    CHECK(ins.outputSeparatorY() == note.getBottom() + 12);
    ins.setOutputNote({});
    CHECK(note.getHeight() == 0);
    CHECK(ins.outputSeparatorY() == buf.getY() - 1 + body::rowH + 12); // same as the plain layout
    m.blackHoleInstalled = false;
    ins.setOutputModel(m);
    CHECK(bh.isVisible()); CHECK(help.isVisible());
    CHECK(ins.outputSeparatorY() == bh.getBottom() + 12);
    CHECK(fired == 0);
}

TEST_CASE("Inspector: rows follow the design grid (label x 12, control x 128 .. right-12, from y 62, slider pitch 28, slider -> dropdown 27)")
{
    Fix f; f.c.insert(0, "compressor");
    Inspector ins; ins.setController(&f.c); ins.setSize(506, 658);
    ins.showEntry(f.c.entryId(0));
    auto pos = [&](const char* id) { auto* c = ins.control(id); return ins.getLocalArea(c, c->getLocalBounds()); };
    CHECK(pos("threshold") == juce::Rectangle<int>(128, 62, 506 - 140, 20));
    CHECK(pos("ratio").getY() == 90);
    CHECK(as<juce::Slider>(ins.control("ratio"))->getTextBoxWidth() == 65);
    auto* det = as<juce::ComboBox>(ins.control("detector"));
    REQUIRE(det);
    CHECK(det->getHeight() == 18);
    CHECK(ins.getLocalArea(det, det->getLocalBounds()).getY() == 62 + 5 * 28 + 27 + 1); // after 6 sliders; design box y 230
}

TEST_CASE("Inspector: bool params are a checkbox in the control column with the label in the label column")
{
    micchain::GainNode g;
    Inspector ins; ins.setSize(500, 300);
    ins.setNode(&g);
    auto* t = as<juce::ToggleButton>(ins.control("invert"));
    REQUIRE(t);
    CHECK(t->getButtonText().isEmpty());
    CHECK(ins.getLocalArea(t, t->getLocalBounds()).getX() == 128);
}

TEST_CASE("Inspector: plugin message and missing-plugin screens")
{
    Inspector ins; ins.setSize(500, 300);
    ins.showPluginMessage("AUFilter");
    CHECK(ins.titleText() == "MicChain: AUFilter");
    CHECK(ins.messageText() == "External plugin. Plugin's setting will open in new window.");
    ins.showMissing("Missing: Gone", "Not installed");
    CHECK(ins.titleText() == "MicChain: Missing: Gone");
    CHECK(ins.messageText() == "This plugin could not be loaded.\nNot installed\nReinstall the plugin, or remove this node. Its saved state is kept.");
    ins.setNode(nullptr);
    CHECK(ins.messageText().isEmpty());
    CHECK(ins.titleText().isEmpty());
}

TEST_CASE("Inspector: typed nan or inf is read like any other text that is not a number (#37)")
{
    Fix f; f.c.loadDefault();
    Inspector ins; ins.setSize(400, 900);
    for (int i = 0; i < f.c.size(); ++i)
    {
        auto* n = f.c.liveNode(f.c.entryId(i));
        ins.setNode(n);
        for (auto* p : n->getParameters())
        {
            const auto id = dynamic_cast<juce::AudioProcessorParameterWithID*>(p)->paramID;
            auto* s = as<juce::Slider>(ins.control(id));
            if (s == nullptr) continue;
            CAPTURE(n->getTypeId(), id);
            for (auto* c : s->getChildren())
                if (auto* box = as<juce::Label>(c))
                {
                    const auto typed = [&](const char* text)
                    {
                        p->setValueNotifyingHost(p->getDefaultValue());
                        box->setText(text, juce::sendNotificationSync);
                        return p->getValue();
                    };
                    const float other = typed("abc");
                    for (auto* bad : { "nan", "inf", "-inf", "1e999" })
                    {
                        CAPTURE(bad);
                        CHECK(typed(bad) == other);
                        CHECK(std::isfinite(s->getValue()));
                    }
                }
        }
    }
}

TEST_CASE("testing level sliders: typed text that is not a number mutes, never jumps to the loudest level (#37)")
{
    Inspector ins; HeaderBar header;
    auto check = [](juce::Slider& s)
    {
        juce::Label* box = nullptr;
        for (auto* c : s.getChildren()) if (auto* l = as<juce::Label>(c)) box = l;
        REQUIRE(box != nullptr);
        for (auto* bad : { "nan", "inf", "-inf", "abc", "", "--12" })
        {
            CAPTURE(bad);
            s.setValue(-30.0, juce::dontSendNotification);
            box->setText(bad, juce::sendNotificationSync);
            CHECK(s.getValue() == -60.0);
        }
        for (auto* text : { "-12", "-12 dB", "-12dB" })
        {
            s.setValue(-30.0, juce::dontSendNotification);
            box->setText(text, juce::sendNotificationSync);
            CHECK(s.getValue() == -12.0);
        }
        box->setText("300", juce::sendNotificationSync);
        CHECK(s.getValue() == 0.0);
    };
    check(ins.monitorLevel());
    check(header.monitorSlider);
}
