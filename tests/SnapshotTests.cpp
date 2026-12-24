// Offscreen renderer for the main window content (826x720), for visual checks against docs/redesign/screenshots/.
// Hidden from the normal run. Usage:  build/micchain_tests "[.snapshot]"
// PNGs go to $MICCHAIN_SHOTS_DIR (default /tmp/micchain-shots). Uses temp dirs only, never the user's settings.
#include <catch2/catch_test_macros.hpp>
#include "ContentFixture.h"
#include "ui/MicChainLookAndFeel.h"
using namespace micchain;
using namespace micchain::test;

namespace
{
juce::File shotsDir()
{
    const auto env = juce::SystemStats::getEnvironmentVariable("MICCHAIN_SHOTS_DIR", "/tmp/micchain-shots");
    juce::File d(env);
    d.createDirectory();
    return d;
}
void save(juce::Component& c, const juce::String& name, float scale = 1.f)
{
    const auto img = c.createComponentSnapshot(c.getLocalBounds(), true, scale);
    auto f = shotsDir().getChildFile(name + ".png");
    f.deleteFile();
    juce::FileOutputStream out(f);
    REQUIRE(out.openedOk());
    juce::PNGImageFormat().writeImageToStream(img, out);
}
HeaderBar::Model designModel()
{
    HeaderBar::Model m;
    m.devices = { { "mic", "Test mic", 1, 0 }, { "mbp", "MacBook Pro Microphone", 1, 0 }, { "bh", "BlackHole 2ch", 2, 2 },
                  { "hp", "External Headphones", 0, 2 } };
    m.micUid = "mic"; m.sinkUid = "bh";
    m.listenMode = ListenMode::Auto;
    m.status = "Auto: waiting for an app to use BlackHole";
    m.latency.bufferSize = 64; m.latency.sampleRate = 48000.0;
    m.cpu = 0.028;
    return m;
}
struct Scene
{
    std::unique_ptr<MicChainLookAndFeel> lnf = std::make_unique<MicChainLookAndFeel>();
    ContentRig f;
    HeaderBar::Model m = designModel();
    Scene() { juce::LookAndFeel::setDefaultLookAndFeel(lnf.get()); }
    ~Scene() { f.content.reset(); juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }
    void apply()
    {
        auto& w = *f.content;
        w.header.pollModel = [this] { f.content->setModel(m); return m; };
        w.header.refresh();
    }
};
}

TEST_CASE("snapshot: render every body screen to PNG", "[.snapshot]")
{
    Scene s;
    auto& f = s.f;
    const auto auFilter = f.addPlugin("AUFilter", "Apple");
    f.addPlugin("AUDelay", "Apple");
    f.addPlugin("Anon", "");
    const auto pid = f.c.insert(0, auFilter);
    const auto comp = f.c.insert(1, "compressor");
    f.c.setBypassed(comp, true);
    f.c.insert(2, "gate");
    const auto gain = f.c.insert(3, "gain");
    auto& w = f.build();
    s.apply();

    w.select(ChainController::invalidId);       save(w, "01-home");
    w.select(NodeCanvas::sourceEntryId);        save(w, "02-edit-input");
    w.select(pid);                              save(w, "03-edit-aufilter");
    w.select(comp);                             save(w, "04-edit-compressor");
    w.select(NodeCanvas::sinkEntryId);          save(w, "05-edit-output");
    w.select(NodeCanvas::addChainEntryId);
    w.addPanel.groupButton("Apple")->onClick(); save(w, "06-add-chain");
    w.select(gain);                             save(w, "07-edit-gain");
    const auto eq = f.c.insert(f.c.size(), "eq");
    w.select(eq);                               save(w, "08-edit-eq");
    for (auto* k : w.inspector.getChildren())  // rows scrolled to the bottom: the last row ends above the version label
        if (auto* vp = dynamic_cast<juce::Viewport*>(k); vp != nullptr && vp->isVisible()) vp->setViewPosition(0, 100000);
    save(w, "08b-edit-eq-scrolled");

    s.m.monitorUid = "hp"; s.m.monitorGainDb = -24.f;
    s.apply();
    w.inspector.setOutputNote("Output is not a virtual device: other apps will not hear MicChain.\nSecond line of the note.");
    w.canvas.setOutputNote("Output warning");
    w.select(NodeCanvas::sinkEntryId);          save(w, "09-output-monitor-note");

    s.m.blackHoleInstalled = false; s.m.sinkUid = "hp"; s.m.monitorUid = "";
    s.apply();
    w.inspector.setOutputNote("Output goes to a real device - watch for feedback if the mic can hear it");
    w.select(NodeCanvas::sinkEntryId);          save(w, "09b-output-no-blackhole-note");
    w.inspector.setOutputNote({});              save(w, "09c-output-no-blackhole");
    s.m.blackHoleInstalled = true; s.m.sinkUid = "bh"; s.m.monitorUid = "hp";
    s.apply();

    s.m.status = "Error: microphone disconnected"; s.m.listenMode = ListenMode::On;
    s.apply();
    w.select(NodeCanvas::sourceEntryId);        save(w, "10-input-error");

    // Meters (§5.4) with fake levels: no audio runs and the canvas timer never fires here, so nothing overwrites them.
    s.m.status = "Running"; s.m.listenMode = ListenMode::Auto;
    s.apply();
    w.canvas.setOutputNote({});
    w.select(ChainController::invalidId);
    for (int i = 0; i < f.c.size(); ++i)
    {
        auto* n = f.c.liveNode(f.c.entryId(i));
        n->inputMeter.peak = juce::Decibels::decibelsToGain(-33.f);  // 45% of the -60..0 dB bar
        n->outputMeter.peak = juce::Decibels::decibelsToGain(-24.f); // 60%
        n->gainReductionMeter.gainReduction = 6.f;                   // 25% of 24 dB
    }
    for (int i = 0; i < w.canvas.numNodeTiles(); ++i) w.canvas.nodeTile(i)->updateMeters();
    w.canvas.sourceTile()->setLevel(0.45f);
    w.canvas.sinkTile()->setLevel(0.6f);
    save(w, "16-meters");

    // Hover (tile edit column + CTA brighter), then CTA pressed (darker, no shadow). Button states stand in for the mouse.
    auto& edit = w.canvas.nodeTile(2)->editButton();
    edit.setState(juce::Button::buttonOver);
    w.canvas.addButton.setState(juce::Button::buttonOver);
    save(w, "17-hover");
    edit.setState(juce::Button::buttonNormal);
    w.canvas.addButton.setState(juce::Button::buttonDown);
    save(w, "18-add-chain-pressed");
    w.canvas.addButton.setState(juce::Button::buttonNormal);

    // Mid-drag: tile 1 grabbed by its handle and moved 50 px down (drawn on top with the drag shadow); tile 2 has slid up,
    // leaving the gap at slot 2, where the 50% landing ghost shows below the dragged tile (its lower 30 px peek out).
    w.canvas.setAnimated(false);
    auto& t = *w.canvas.nodeTile(1);
    const auto src = juce::Desktop::getInstance().getMainMouseSource();
    auto ev = [&](juce::Point<float> pos, bool dragged)
    { return juce::MouseEvent(src, pos, {}, 0.f, 0.f, 0.f, 0.f, 0.f, &t, &t, juce::Time::getCurrentTime(), { 10.f, 30.f }, juce::Time::getCurrentTime(), 1, dragged); };
    t.mouseDown(ev({ 10.f, 30.f }, false));
    t.mouseDrag(ev({ 10.f, 80.f }, true));
    w.canvas.chainView().setViewPosition(0, 0); // its edge auto-scroll reads the real mouse
    save(w, "19-drag");
    t.mouseUp(ev({ 10.f, 30.f }, true));

    // Selected tile with its edit column held down: the selection stroke stays on top.
    w.select(gain);
    w.canvas.tileForEntry(gain)->editButton().setState(juce::Button::buttonDown);
    save(w, "21-selected-edit-pressed");
    w.canvas.tileForEntry(gain)->editButton().setState(juce::Button::buttonNormal);
}

TEST_CASE("snapshot: popup menu (ticked, highlighted, disabled, separator) drawn by the LookAndFeel", "[.snapshot]")
{
    MicChainLookAndFeel lnf;
    constexpr int w = 160, itemH = 22, margin = 6;
    const char* labels[] = { "Default", "Ticked", "Highlighted", "Disabled", "", "Save as..." };
    const int h = 2 * 2 + 6 * itemH; // 2 px border inset, as PopupMenu's default
    juce::Image img(juce::Image::ARGB, w + 2 * margin, h + 2 * margin, true);
    juce::Graphics g(img);
    g.fillAll(juce::Colours::white); // what shows through the transparent popup window's corners
    g.setOrigin(margin, margin);
    lnf.drawPopupMenuBackground(g, w, h);
    for (int i = 0; i < 6; ++i)
        lnf.drawPopupMenuItem(g, { 2, 2 + i * itemH, w - 4, itemH }, i == 4, i != 3, i == 2, i == 1, false, labels[i], {}, nullptr, nullptr);
    auto f = shotsDir().getChildFile("20-popup.png");
    f.deleteFile();
    juce::FileOutputStream out(f);
    REQUIRE(out.openedOk());
    juce::PNGImageFormat().writeImageToStream(img, out);
}

TEST_CASE("snapshot: Add Chain before any scan, and a missing plugin", "[.snapshot]")
{
    Scene s;
    auto& f = s.f;
    juce::AudioPluginFormatManager formats;
    f.r.setFallback(makePluginFallback(f.known, formats));
    juce::ValueTree st("Plugin");
    st.setProperty("description", "<PLUGIN name=\"FabFilter Pro-Q 3\"/>", nullptr);
    f.c.loadEntries({ { "gain", false, {} }, { "plugin:AudioUnit-nosuch-deadbeef-appl", false, st } });
    auto& w = f.build();
    s.apply();
    w.select(NodeCanvas::addChainEntryId);      save(w, "11-add-chain-no-plugins");
    w.addPanel.setScanStatus(true, juce::String::fromUTF8("Scanning\xe2\x80\xa6 3/40"));
    save(w, "12-add-chain-scanning");
    w.select(f.c.entryId(1));                   save(w, "13-missing-plugin");
}

TEST_CASE("snapshot: preset Save dialog (AlertWindow + text editor) and a tooltip", "[.snapshot]")
{
    MicChainLookAndFeel lnf;
    juce::LookAndFeel::setDefaultLookAndFeel(&lnf);
    {
        juce::AlertWindow w("Save preset", "Preset name:", juce::MessageBoxIconType::NoIcon);
        w.addTextEditor("name", "My preset");
        w.addButton("Save", 1);
        w.addButton("Cancel", 0);
        w.setVisible(true);
        save(w, "14-alert-save");
        juce::TooltipWindow tip;
        tip.setSize(300, 24);
        juce::Image img(juce::Image::ARGB, 300, 24, true);
        juce::Graphics g(img);
        lnf.drawTooltip(g, "Buffers 2 x 64 + input 10 + output 10 samples", 300, 24);
        auto f = shotsDir().getChildFile("15-tooltip.png");
        f.deleteFile();
        juce::FileOutputStream out(f);
        juce::PNGImageFormat().writeImageToStream(img, out);
        // the "?" help tooltips, at the size the LookAndFeel gives them
        const std::pair<const char*, juce::String> tips[] = { { "22-tip-plugins", AddChainPanel::pluginsHelpText() },
                                                              { "23-tip-latency", NodeCanvas::latencyHelpText() },
                                                              { "24-tip-channels", Inspector().channelHelp().getTooltip() },
                                                              { "25-tip-buffer", Inspector().bufferHelp().getTooltip() },
                                                              { "26-tip-testing", Inspector().monitorHelp().getTooltip() },
                                                              { "27-tip-blackhole", Inspector().blackHoleHelp().getTooltip() } };
        for (auto& [name, text] : tips)
        {
            const auto b = lnf.getTooltipBounds(text, {}, { 0, 0, 2000, 2000 });
            juce::Image ti(juce::Image::ARGB, b.getWidth(), b.getHeight(), true);
            juce::Graphics tg(ti);
            lnf.drawTooltip(tg, text, b.getWidth(), b.getHeight());
            auto tf = shotsDir().getChildFile(juce::String(name) + ".png");
            tf.deleteFile();
            juce::FileOutputStream to(tf);
            juce::PNGImageFormat().writeImageToStream(ti, to);
        }
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// README images (docs/screenshots/), rendered at 2x: a realistic chain with plausible devices and speech-like meter levels.
TEST_CASE("snapshot: README screenshots", "[.snapshot]")
{
    Scene s;
    auto& f = s.f;
    s.m.devices = { { "mbp", "MacBook Pro Microphone", 1, 0 }, { "bh", "BlackHole 2ch", 2, 2 }, { "hp", "External Headphones", 0, 2 } };
    s.m.micUid = "mbp"; s.m.sinkUid = "bh"; s.m.monitorUid = "hp"; s.m.monitorGainDb = -18.f;
    s.m.status = "Running"; s.m.listenMode = ListenMode::Auto;
    const auto gate = f.c.insert(0, "gate");
    f.c.insert(1, "eq");
    const auto comp = f.c.insert(2, "compressor");
    f.c.insert(3, "limiter");
    auto& w = f.build();
    s.apply();

    struct Lv { float in, out, gr; };
    const Lv lv[] = { { -18.f, -18.f, 0.f }, { -18.f, -16.f, 0.f }, { -16.f, -12.f, 4.f }, { -12.f, -10.f, 1.5f } };
    for (int i = 0; i < f.c.size(); ++i)
    {
        auto* n = f.c.liveNode(f.c.entryId(i));
        n->inputMeter.peak = juce::Decibels::decibelsToGain(lv[i].in);
        n->outputMeter.peak = juce::Decibels::decibelsToGain(lv[i].out);
        n->gainReductionMeter.gainReduction = lv[i].gr;
    }
    auto meters = [&]
    {
        for (int i = 0; i < w.canvas.numNodeTiles(); ++i) w.canvas.nodeTile(i)->updateMeters();
        w.canvas.sourceTile()->setLevel(0.7f);  // -18 dB on the -60..0 bar
        w.canvas.sinkTile()->setLevel(0.83f);   // -10 dB
    };
    meters();
    w.select(comp);                             meters(); save(w, "main-window", 2.f);
    w.select(gate);                             meters(); save(w, "gate-inspector", 2.f);
    w.select(NodeCanvas::sinkEntryId);          meters(); save(w, "output-panel", 2.f);
    w.select(NodeCanvas::addChainEntryId);      meters(); save(w, "add-chain", 2.f);
}

TEST_CASE("snapshot: save warning in both themes", "[.snapshot]")
{
    Scene s;
    const auto comp = s.f.c.insert(0, "compressor");
    auto& w = s.f.build();
    s.apply();
    w.setSaveWarning("Changes are not being saved. Check the free disk space, and that the files are not locked or read-only in "
                     "/Users/firstname.lastname/Library/Application Support/MicChain");
    for (auto [name, p] : { std::pair<const char*, const theme::Palette*> { "light", &theme::light() }, { "dark", &theme::dark() } })
    {
        s.lnf->applyPalette(*p);
        w.sendLookAndFeelChange();
        w.select(ChainController::invalidId); save(w, juce::String("warning-home-") + name, 2.f);
        w.select(comp);                       save(w, juce::String("warning-node-") + name, 2.f);
        w.select(NodeCanvas::sinkEntryId);    save(w, juce::String("warning-output-") + name, 2.f);
    }
    w.setSize(826, 560);
    w.setSaveWarning("Changes are not being saved: the saved chain could not be read at launch. Fix the permissions of current.xml, "
                     "then quit and reopen MicChain. File: /Users/" + juce::String::repeatedString("averylongname", 12)
                     + "/Library/Application Support/MicChain/current.xml");
    for (auto [name, p] : { std::pair<const char*, const theme::Palette*> { "light", &theme::light() }, { "dark", &theme::dark() } })
    {
        s.lnf->applyPalette(*p);
        w.sendLookAndFeelChange();
        w.select(comp); save(w, juce::String("warning-long-") + name, 2.f);
    }
    s.lnf->applyPalette(theme::light());
}

TEST_CASE("snapshot: failed plugins and a broken scanner at the minimum window size", "[.snapshot]")
{
    for (int count : { 5, 50 })
    {
        Scene s;
        s.f.addPlugin("AUFilter", "Apple");
        for (int i = 0; i < count; ++i)
            s.f.known.addToBlacklist("/x/Very Long Vintage Channel Strip Plugin Name With Every Module Included Edition " + juce::String(i) + ".vst3");
        auto& w = s.f.build();
        s.apply();
        w.setSize(826, 560);
        w.setSaveWarning("Changes are not being saved. Check the free disk space, and that the files are not locked or read-only.");
        w.select(NodeCanvas::addChainEntryId);
        w.addPanel.setScanStatus(false, "The plugin scanner could not start. Reinstall MicChain, then scan again.");
        for (auto [name, p] : { std::pair<const char*, const theme::Palette*> { "light", &theme::light() }, { "dark", &theme::dark() } })
        {
            s.lnf->applyPalette(*p);
            w.sendLookAndFeelChange();
            save(w, "scan-failed-" + juce::String(count) + "-" + name, 2.f);
            auto* vp = w.addPanel.scanResult().findParentComponentOfClass<juce::Viewport>();
            vp->setViewPosition(0, vp->getViewedComponent()->getHeight());
            save(w, "scan-failed-" + juce::String(count) + "-end-" + name, 2.f);
            vp->setViewPosition(0, 0);
        }
        s.lnf->applyPalette(theme::light());
    }
}
