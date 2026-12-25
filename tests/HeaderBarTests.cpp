#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "ChainHarness.h"
#include "engine/ChainController.h"
#include "nodes/BuiltInNodes.h"
#include "ui/HeaderBar.h"
using namespace micchain;
using micchain::mac::DeviceInfo;

namespace
{
struct Calls
{
    std::vector<juce::String> mic, mon; std::vector<float> gain; std::vector<int> buf; std::vector<bool> listen;
    std::vector<juce::String> sink; std::vector<int> ch;
    int total() const { return (int) (mic.size() + mon.size() + gain.size() + buf.size() + listen.size() + sink.size() + ch.size()); }
};
struct Fix
{
    HeaderBar bar; Calls c; HeaderBar::Model m; std::vector<ListenMode> listenModes;
    Fix()
    {
        bar.onMicChanged = [this](juce::String u) { c.mic.push_back(u); };
        bar.onSinkChanged = [this](juce::String u) { c.sink.push_back(u); };
        bar.onSinkChannelChanged = [this](int n) { c.ch.push_back(n); };
        bar.onMonitorChanged = [this](juce::String u) { c.mon.push_back(u); };
        bar.onMonitorGainChanged = [this](float d) { c.gain.push_back(d); };
        bar.onBufferSizeChanged = [this](int n) { c.buf.push_back(n); };
        bar.onListenModeChanged = [this](ListenMode lm) { listenModes.push_back(lm); };
        m.devices = { { "MIC-1", "USB Mic", 1, 0 }, { "BH", "BlackHole 2ch", 2, 2 }, { "SPK", "Speakers", 0, 2 },
                      { "HP-BT", "AirPods", 1, 2 }, { "MIC-2", "Scarlett", 2, 2 } };
        m.bluetoothUids = { "HP-BT" };
        m.micUid = "MIC-1"; m.sinkUid = "BH"; m.defaultInputUid = "MIC-1";
    }
    static juce::StringArray items(const juce::ComboBox& b)
    {
        juce::StringArray s; for (int i = 0; i < b.getNumItems(); ++i) s.add(b.getItemText(i)); return s;
    }
};
LatencyInputs base()
{
    LatencyInputs l; l.bufferSize = 128;
    l.inputDeviceLatency = 48; l.inputSafetyOffset = 48; l.outputDeviceLatency = 24; l.outputSafetyOffset = 24; // 256+144 = 400 smp = 8.33 ms
    return l;
}
}

TEST_CASE("header: mic picker lists input-capable devices except the sink")
{
    Fix f; f.bar.setModel(f.m);
    CHECK(Fix::items(f.bar.micPicker) == juce::StringArray { "Default (USB Mic)", "USB Mic", "AirPods", "Scarlett" });
    CHECK(f.bar.micPicker.getText() == "USB Mic");
}
TEST_CASE("header: Default comes first, names the macOS input and saves as an empty uid")
{
    Fix f; f.m.micFollowsDefault = true; f.bar.setModel(f.m);
    auto& box = f.bar.micPicker;
    CHECK(box.getSelectedItemIndex() == 0);
    CHECK(box.getText() == "Default (USB Mic)");
    CHECK(box.getTooltip() == "Default (USB Mic)"); // a long name is cut off in the list
    f.m.micFollowsDefault = false; f.bar.setModel(f.m);
    CHECK(box.getSelectedItemIndex() == 1);
    f.m.micUid = "gone"; f.bar.setModel(f.m); // a missing chosen microphone is not Default
    CHECK(box.getSelectedItemIndex() == -1);
    f.m.micUid = {}; f.bar.setModel(f.m);
    CHECK(box.getSelectedItemIndex() == -1);
    CHECK(f.c.total() == 0);
    f.bar.setModel(f.m);
    box.setSelectedItemIndex(1, juce::sendNotificationSync);
    box.setSelectedItemIndex(0, juce::sendNotificationSync);
    CHECK(f.c.mic == std::vector<juce::String> { "MIC-1", "" });
    f.m.defaultInputUid = {}; f.bar.setModel(f.m);
    CHECK(box.getItemText(0) == "Default (no microphone)");
    f.m.defaultInputUid = "BH"; f.bar.setModel(f.m); // named even when it is the output, which is not in the list
    CHECK(box.getItemText(0) == "Default (BlackHole 2ch)");
}
TEST_CASE("header: monitor picker = None first, output-capable, no sink, no mic, Bluetooth suffixed")
{
    Fix f; f.bar.setModel(f.m);
    CHECK(Fix::items(f.bar.monitorPicker) == juce::StringArray { "None", "Speakers", "AirPods (Bluetooth)", "Scarlett" });
    CHECK(f.bar.monitorPicker.getSelectedItemIndex() == 0);
    f.m.micUid = "MIC-2"; f.m.monitorUid = "HP-BT"; f.bar.setModel(f.m);
    CHECK(Fix::items(f.bar.monitorPicker) == juce::StringArray { "None", "Speakers", "AirPods (Bluetooth)" });
    CHECK(f.bar.monitorPicker.getText() == "AirPods (Bluetooth)");
}
TEST_CASE("header: user selections fire callbacks with UIDs")
{
    Fix f; f.bar.setModel(f.m);
    f.bar.micPicker.setSelectedItemIndex(3, juce::sendNotificationSync);
    REQUIRE(f.c.mic.size() == 1); CHECK(f.c.mic[0] == "MIC-2");
    f.bar.monitorPicker.setSelectedItemIndex(2, juce::sendNotificationSync); // list as of last setModel: None, Speakers, AirPods
    REQUIRE(f.c.mon.size() == 1); CHECK(f.c.mon[0] == "HP-BT");
    f.bar.monitorPicker.setSelectedItemIndex(0, juce::sendNotificationSync);
    REQUIRE(f.c.mon.size() == 2); CHECK(f.c.mon[1] == "");
    f.bar.monitorSlider.setValue(-12.0, juce::sendNotificationSync);
    REQUIRE(f.c.gain.size() == 1); CHECK(f.c.gain[0] == Catch::Approx(-12.f));
    f.bar.bufferPicker.setSelectedItemIndex(1, juce::sendNotificationSync);
    REQUIRE(f.c.buf.size() == 1); CHECK(f.c.buf[0] == 128);
    f.bar.bufferPicker.setSelectedItemIndex(0, juce::sendNotificationSync);
    REQUIRE(f.c.buf.size() == 2); CHECK(f.c.buf[1] == 64);
}
TEST_CASE("header: setModel updates controls without firing any callback")
{
    Fix f;
    f.m.micUid = "MIC-2"; f.m.monitorUid = "SPK"; f.m.monitorGainDb = -18.f; f.m.bufferSize = 128; f.m.status = "Running";
    f.bar.setModel(f.m);
    CHECK(f.c.total() == 0);
    CHECK(f.bar.micPicker.getText() == "Scarlett");
    CHECK(f.bar.monitorPicker.getText() == "Speakers");
    CHECK(f.bar.monitorSlider.getValue() == Catch::Approx(-18.0));
    CHECK(f.bar.bufferPicker.getText() == "128");
    CHECK(f.bar.currentModel().status == "Running");
    f.m.bufferSize = 64; f.m.monitorUid = ""; f.bar.setModel(f.m);
    CHECK(f.c.total() == 0);
    CHECK(f.bar.bufferPicker.getText() == "64");
}
TEST_CASE("header: formatLatency text and over-budget flag")
{
    auto r = formatLatency(base());
    CHECK(r.text == "8.3ms"); CHECK_FALSE(r.overBudget);
    LatencyInputs l; l.bufferSize = 64; // 2.67 ms
    CHECK(formatLatency(l).text == "2.7ms");
    auto o = base(); o.nodeLatencySamples = 144; // limiter 3 ms lookahead -> 11.33 ms
    r = formatLatency(o);
    CHECK(r.text == "11.3ms"); CHECK(r.overBudget);
    CHECK(latencyBreakdown(o) == "Buffers 2 x 128 + input 96 + output 48 + chain 144 samples @ 48.0 kHz");
}
TEST_CASE("header: CPU format")
{
    CHECK(formatCpu(0.003) == "0.3%");
    CHECK(formatCpu(0.028) == "2.8%");
    CHECK(formatCpu(0.25) == "25.0%");
}
TEST_CASE("header: refresh pulls pollModel into the controls without callbacks")
{
    Fix f; f.bar.setModel(f.m);
    f.bar.pollModel = [&] { auto m = f.m; m.cpu = 0.5; m.status = "Polled"; return m; };
    f.bar.refresh();
    CHECK(f.bar.currentModel().cpu == 0.5);
    CHECK(f.bar.currentModel().status == "Polled");
    CHECK(f.c.total() == 0);
}
TEST_CASE("chain controller: totalLatencySamples reflects limiter lookahead after prepare")
{
    NodeRegistry r; registerBuiltInNodes(r);
    test::Rig rig { 1.f };
    ChainController c { rig.e, r };
    c.insert(0, "gain");
    const auto id = c.insert(1, "limiter");
    CHECK(c.totalLatencySamples() == 0);
    for (auto* p : c.liveNode(id)->getParameters())
        if (p->getName(64) == "Lookahead") p->setValueNotifyingHost(1.f); // 3 ms
    rig.e.prepare(test::kSr, test::kBlock);
    CHECK(c.totalLatencySamples() == 144);
}
TEST_CASE("header: latency readout drops when the limiter is bypassed (poll path)")
{
    NodeRegistry r; registerBuiltInNodes(r);
    test::Rig rig { 1.f };
    ChainController c { rig.e, r };
    const auto id = c.insert(0, "limiter");
    for (auto* p : c.liveNode(id)->getParameters())
        if (p->getName(64) == "Lookahead") p->setValueNotifyingHost(1.f);
    rig.e.prepare(test::kSr, test::kBlock);
    Fix f; f.bar.setModel(f.m);
    f.bar.pollModel = [&] { auto m = f.m; m.latency.nodeLatencySamples = c.totalLatencySamples(); return m; };
    auto text = [&] { f.bar.refresh(); return formatLatency(f.bar.currentModel().latency).text; };
    const auto before = text();
    c.setBypassed(id, true);
    CHECK(text() != before);
    c.setBypassed(id, false);
    CHECK(text() == before);
}

TEST_CASE("chain controller: pitch shift adds 10 ms, none when bypassed")
{
    auto& r = NodeRegistry::builtIn();
    test::Rig rig { 1.f };
    ChainController c { rig.e, r };
    c.insert(0, "pitch");
    rig.e.prepare(test::kSr, test::kBlock);
    CHECK(c.totalLatencySamples() == juce::roundToInt(0.010 * test::kSr));
    c.setBypassed(c.entryId(0), true);
    CHECK(c.totalLatencySamples() == 0);
}

TEST_CASE("header: listen picker offers Off/On/Auto, mirrors the model silently")
{
    Fix f;
    CHECK(Fix::items(f.bar.listenPicker) == juce::StringArray { "Off", "On", "Auto" });
    CHECK(f.bar.listenPicker.getTitle().isNotEmpty());
    for (auto mode : { ListenMode::Auto, ListenMode::Off, ListenMode::On })
    {
        f.m.listenMode = mode; f.bar.setModel(f.m);
        CHECK(f.bar.listenPicker.getSelectedId() == (int) mode + 1);
    }
    CHECK(f.listenModes.empty());   // setModel never fires callbacks
}

TEST_CASE("header: user picking a listen mode fires onListenModeChanged with that mode")
{
    Fix f;
    f.m.listenMode = ListenMode::On; f.bar.setModel(f.m);
    f.bar.listenPicker.setSelectedId(3, juce::sendNotificationSync);
    f.bar.listenPicker.setSelectedId(1, juce::sendNotificationSync);
    REQUIRE(f.listenModes.size() == 2);
    CHECK(f.listenModes[0] == ListenMode::Auto);
    CHECK(f.listenModes[1] == ListenMode::Off);
}

TEST_CASE("header: BlackHole may be the mic when the sink is another device; mic and sink exclude each other")
{
    Fix f; f.m.sinkUid = "SPK"; f.m.micUid = "BH"; f.bar.setModel(f.m);
    CHECK(Fix::items(f.bar.micPicker) == juce::StringArray { "Default (USB Mic)", "USB Mic", "BlackHole 2ch", "AirPods", "Scarlett" });
    CHECK(f.bar.micPicker.getText() == "BlackHole 2ch");
    CHECK(Fix::items(f.bar.outputPicker) == juce::StringArray { "Speakers", "AirPods (Bluetooth)", "Scarlett" }); // excludes the mic BH
    f.m.micUid = "MIC-1"; f.bar.setModel(f.m);
    CHECK(Fix::items(f.bar.outputPicker) == juce::StringArray { "BlackHole 2ch", "Speakers", "AirPods (Bluetooth)", "Scarlett" });
    CHECK(f.bar.outputPicker.getText() == "Speakers");
    CHECK(Fix::items(f.bar.monitorPicker) == juce::StringArray { "None", "BlackHole 2ch", "AirPods (Bluetooth)", "Scarlett" });
}
TEST_CASE("header: output and channel pickers fire callbacks (0-based first channel); setModel is silent")
{
    Fix f; f.m.sinkChannel = 2; f.bar.setModel(f.m);
    CHECK(Fix::items(f.bar.channelPicker) == juce::StringArray { "1-2" });   // BlackHole 2 ch; stale channel 2 -> pair 0
    f.m.sinkUid = "MIC-2"; f.m.micUid = "MIC-1"; f.bar.setModel(f.m);
    CHECK(f.bar.outputPicker.getText() == "Scarlett");
    CHECK(f.c.total() == 0);
    f.bar.outputPicker.setSelectedItemIndex(0, juce::sendNotificationSync);
    REQUIRE(f.c.sink.size() == 1); CHECK(f.c.sink[0] == "BH");
    f.m.devices.push_back({ "BIG", "Interface", 0, 4 }); f.m.sinkUid = "BIG"; f.m.sinkChannel = 0; f.bar.setModel(f.m);
    f.bar.channelPicker.setSelectedItemIndex(1, juce::sendNotificationSync);
    REQUIRE(f.c.ch.size() == 1); CHECK(f.c.ch[0] == 2);
}
TEST_CASE("header: channel picker labels follow the sink's channel count")
{
    Fix f; f.m.devices.push_back({ "BIG", "Interface", 0, 16 }); f.m.devices.push_back({ "MONO", "Mono Out", 0, 1 });
    f.m.sinkUid = "BIG"; f.m.sinkChannel = 6; f.bar.setModel(f.m);
    CHECK(f.bar.channelPicker.getNumItems() == 8);
    CHECK(f.bar.channelPicker.getItemText(0) == "1-2"); CHECK(f.bar.channelPicker.getItemText(7) == "15-16");
    CHECK(f.bar.channelPicker.getText() == "7-8");
    f.bar.channelPicker.setSelectedItemIndex(7, juce::sendNotificationSync);
    REQUIRE(f.c.ch.size() == 1); CHECK(f.c.ch[0] == 14);
    f.m.sinkUid = "MONO"; f.bar.setModel(f.m);
    CHECK(Fix::items(f.bar.channelPicker) == juce::StringArray { "1" });
    f.m.sinkUid = "BH"; f.bar.setModel(f.m);
    CHECK(Fix::items(f.bar.channelPicker) == juce::StringArray { "1-2" });
}
TEST_CASE("header: refresh keeps output/channel pickers in sync without callbacks")
{
    Fix f; f.bar.setModel(f.m);
    f.bar.pollModel = [&] { auto m = f.m; m.sinkUid = "SPK"; m.sinkChannel = 0; return m; };
    f.bar.refresh();
    CHECK(f.bar.outputPicker.getText() == "Speakers");
    CHECK(f.c.total() == 0);
}

TEST_CASE("header: Auto item greyed with a tooltip when the sink has no inputs")
{
    Fix f;
    f.bar.setModel(f.m);
    CHECK(f.bar.listenPicker.isItemEnabled(3));
    f.m.autoAvailable = false; f.bar.setModel(f.m);
    CHECK_FALSE(f.bar.listenPicker.isItemEnabled(3));
    CHECK(f.bar.listenPicker.getTooltip().contains("Auto needs a virtual output like BlackHole"));
    f.m.autoAvailable = true; f.bar.setModel(f.m);
    CHECK(f.bar.listenPicker.isItemEnabled(3));
}


TEST_CASE("listenItemLabels: the current mode carries the status, the others only the name")
{
    auto labels = [](ListenMode m, const juce::String& st, bool ok)
    {
        juce::StringArray out; for (auto& i : listenItemLabels(m, st, ok)) out.add(i.label); return out;
    };
    CHECK(labels(ListenMode::Off, "Stopped (mic released)", true) == juce::StringArray { "Off: microphone released", "On", "Auto" });
    CHECK(labels(ListenMode::On, "Running: mic -> BlackHole 2ch, 48.0 kHz", true) == juce::StringArray { "Off", "On: running", "Auto" });
    CHECK(labels(ListenMode::On, "Error: no microphone", true) == juce::StringArray { "Off", "On: Error: no microphone", "Auto" });
    CHECK(labels(ListenMode::Auto, "Auto: waiting for an app to use BlackHole", true)
          == juce::StringArray { "Off", "On", "Auto: waiting for an app to use BlackHole" });
    CHECK(labels(ListenMode::Auto, "Auto: running (used by Zoom)", true) == juce::StringArray { "Off", "On", "Auto: running (used by Zoom)" });
    for (auto m : { ListenMode::Off, ListenMode::On, ListenMode::Auto })
        for (auto& i : listenItemLabels(m, "x", true)) CHECK(i.enabled);
}

TEST_CASE("listenItemLabels: Auto unavailable is disabled and explains why")
{
    auto off = listenItemLabels(ListenMode::On, "Running", false);
    CHECK(off[2].label == "Auto (needs a virtual output)");
    CHECK_FALSE(off[2].enabled);
    CHECK(off[0].enabled); CHECK(off[1].enabled);
    auto cur = listenItemLabels(ListenMode::Auto, "Running", false);
    CHECK(cur[2].label == "Auto: needs a virtual output like BlackHole, running as On");
    CHECK_FALSE(cur[2].enabled);
}
