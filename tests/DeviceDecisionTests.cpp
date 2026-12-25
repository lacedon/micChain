#include <catch2/catch_test_macros.hpp>
#include "engine/DeviceDecision.h"

using namespace micchain;
using Kind = Action::Kind;

static mac::DeviceInfo dev(const char* uid, const char* name, int in = 2, int out = 0) { return { uid, name, in, out }; }

namespace
{
const auto bh = dev("bh", "BlackHole 2ch", 2, 2);
const auto micA = dev("A", "Mic A");
const auto micB = dev("B", "Mic B");
const auto spk = dev("spk", "Speakers", 0, 2);

struct Row { const char* name; DeviceSnapshot now; const char* preferred; Active active; Kind kind; const char* in; const char* sink; const char* err; };
}

TEST_CASE("decideDevices: table")
{
    const Active none {};
    const Active onA { "A", "bh", true }, onB { "B", "bh", true }, deadA { "A", "bh", false };
    const std::vector<Row> rows {
        { "preferred present, nothing running -> rebuild", { { bh, micA, micB }, "B" }, "A", none, Kind::Rebuild, "A", "bh", "" },
        { "preferred wins over default", { { bh, micA, micB }, "B" }, "A", onB, Kind::Rebuild, "A", "bh", "" },
        { "preferred missing -> fallback default", { { bh, micB }, "B" }, "A", none, Kind::Rebuild, "B", "bh", "" },
        { "no preference -> default", { { bh, micA }, "A" }, "", none, Kind::Rebuild, "A", "bh", "" },
        { "preferred is BlackHole is not usable -> default", { { bh, micB }, "B" }, "bh", none, Kind::Rebuild, "B", "bh", "" },
        { "default is BlackHole -> no fallback", { { bh, micA }, "bh" }, "", none, Kind::Stop, "", "", "the Mac's default input is MicChain's output" },
        { "default has no inputs -> no fallback", { { bh, spk }, "spk" }, "", none, Kind::Stop, "", "", "No microphone" },
        { "no default, preferred gone -> no mic", { { bh, spk }, "" }, "A", none, Kind::Stop, "", "", "No microphone" },
        { "BlackHole missing -> stop", { { micA }, "A" }, "A", onA, Kind::Stop, "", "", "No output device" },
        { "BlackHole missing wins over no mic", { { spk }, "spk" }, "A", none, Kind::Stop, "", "", "No output device" },
        { "same pair, alive -> none", { { bh, micA }, "A" }, "A", onA, Kind::None, "", "", "" },
        { "same pair, aggregate dead -> rebuild", { { bh, micA }, "A" }, "A", deadA, Kind::Rebuild, "A", "bh", "" },
        { "on fallback, still fallback -> none", { { bh, micB }, "B" }, "A", onB, Kind::None, "", "", "" },
        { "preferred returns while on fallback -> rebuild to preferred", { { bh, micA, micB }, "B" }, "A", onB, Kind::Rebuild, "A", "bh", "" },
        { "active mic unplugged -> rebuild to default", { { bh, micB }, "B" }, "", onA, Kind::Rebuild, "B", "bh", "" },
        { "BlackHole uid changed -> rebuild", { { dev("bh2", "BlackHole 16ch", 16, 16), micA }, "A" }, "A", onA, Kind::Rebuild, "A", "bh2", "" },
        { "empty device list -> BlackHole not found", { {}, "" }, "A", none, Kind::Stop, "", "", "No output device" },
    };
    for (auto& r : rows)
    {
        INFO(r.name);
        auto a = decideDevices(r.now, { r.preferred }, r.active);
        CHECK(a.kind == r.kind);
        CHECK(a.inputUid == r.in);
        CHECK(a.sinkUid == r.sink);
        CHECK(a.errorText == r.err);
    }
}

TEST_CASE("decideDevices: optional monitor")
{
    const auto hp = dev("hp", "Headphones", 0, 2);
    const auto btHp = dev("bt", "AirPods", 1, 2);
    struct MRow { const char* name; DeviceSnapshot now; const char* mon; Active active; Kind kind; const char* in; const char* sink; const char* monOut; };
    const std::vector<MRow> rows {
        { "monitor present -> rebuild includes it", { { bh, micA, hp }, "A" }, "hp", {}, Kind::Rebuild, "A", "bh", "hp" },
        { "monitor missing -> rebuild without (not stop)", { { bh, micA }, "A" }, "hp", {}, Kind::Rebuild, "A", "bh", "" },
        { "monitor missing while running with it -> rebuild without", { { bh, micA }, "A" }, "hp", { "A", "bh", true, "hp" }, Kind::Rebuild, "A", "bh", "" },
        { "monitor == input device -> ignored", { { bh, micA, hp }, "A" }, "A", {}, Kind::Rebuild, "A", "bh", "" },
        { "monitor == BlackHole -> ignored", { { bh, micA }, "A" }, "bh", {}, Kind::Rebuild, "A", "bh", "" },
        { "monitor == fallback input -> ignored", { { bh, micB, hp }, "B" }, "B", {}, Kind::Rebuild, "B", "bh", "" },
        { "monitor needs no inputs (output-only device ok)", { { bh, micA, hp }, "A" }, "hp", {}, Kind::Rebuild, "A", "bh", "hp" },
        { "same incl. monitor, alive -> none", { { bh, micA, hp }, "A" }, "hp", { "A", "bh", true, "hp" }, Kind::None, "", "", "" },
        { "monitor newly wanted while running -> rebuild", { { bh, micA, hp }, "A" }, "hp", { "A", "bh", true, "" }, Kind::Rebuild, "A", "bh", "hp" },
        { "monitor changed -> rebuild", { { bh, micA, hp, btHp }, "A" }, "bt", { "A", "bh", true, "hp" }, Kind::Rebuild, "A", "bh", "bt" },
        { "monitor removed from wanted -> rebuild without", { { bh, micA, hp }, "A" }, "", { "A", "bh", true, "hp" }, Kind::Rebuild, "A", "bh", "" },
        { "ignored monitor, nothing else changed -> none", { { bh, micA }, "A" }, "bh", { "A", "bh", true, "" }, Kind::None, "", "", "" },
        { "BlackHole missing still stops", { { micA, hp }, "A" }, "hp", {}, Kind::Stop, "", "", "" },
    };
    for (auto& r : rows)
    {
        INFO(r.name);
        auto a = decideDevices(r.now, { "", r.mon }, r.active);
        CHECK(a.kind == r.kind);
        CHECK(a.inputUid == r.in);
        CHECK(a.sinkUid == r.sink);
        CHECK(a.monitorUid == r.monOut);
    }
}

TEST_CASE("listen mode: only On brings devices up; saved flag defaults to On")
{
    CHECK(shouldBringUp(ListenMode::On));
    CHECK_FALSE(shouldBringUp(ListenMode::Off));
    juce::ValueTree t("Preset");
    CHECK(listenModeFromSaved(t) == ListenMode::On);
    t.setProperty("processingEnabled", false, nullptr);
    CHECK(listenModeFromSaved(t) == ListenMode::Off);
    t.setProperty("processingEnabled", true, nullptr);
    CHECK(listenModeFromSaved(t) == ListenMode::On);
    CHECK(listenModeFromSaved({}) == ListenMode::On);
}

TEST_CASE("listenModeFromSaved: listenMode wins; legacy processingEnabled still read; unknown value falls back")
{
    juce::ValueTree t("Root");
    t.setProperty("listenMode", "auto", nullptr);
    CHECK(listenModeFromSaved(t) == ListenMode::Auto);
    t.setProperty("listenMode", "off", nullptr);
    t.setProperty("processingEnabled", true, nullptr);
    CHECK(listenModeFromSaved(t) == ListenMode::Off);       // listenMode overrides legacy
    t.setProperty("listenMode", "bogus", nullptr);
    t.setProperty("processingEnabled", false, nullptr);
    CHECK(listenModeFromSaved(t) == ListenMode::Off);       // legacy fallback
    CHECK_FALSE(shouldBringUp(ListenMode::Auto));           // Auto waits for a consumer
}

TEST_CASE("decideDevices: user-selectable sink")
{
    const auto hp = dev("hp", "Headphones", 0, 2);
    const auto bhMic = dev("bh", "BlackHole 2ch", 2, 2);
    const auto mon = dev("mon", "Monitor", 0, 2);
    struct SRow { const char* name; DeviceSnapshot now; Wanted w; Active active; Kind kind; const char* in; const char* sink; const char* monOut; const char* err; };
    const std::vector<SRow> rows {
        { "preferred sink used", { { bh, micA, hp }, "A" }, { "", "", "hp" }, {}, Kind::Rebuild, "A", "hp", "", "" },
        { "preferred sink missing -> BlackHole", { { bh, micA }, "A" }, { "", "", "hp" }, {}, Kind::Rebuild, "A", "bh", "", "" },
        { "preferred sink has no outputs -> BlackHole", { { bh, micA }, "A" }, { "", "", "A" }, {}, Kind::Rebuild, "A", "bh", "", "" },
        { "preferred sink == only mic -> BlackHole", { { bh, micA }, "A" }, { "A", "", "A" }, {}, Kind::Rebuild, "A", "bh", "", "" },
        { "no sink at all -> stop", { { micA }, "A" }, { "", "", "" }, {}, Kind::Stop, "", "", "", "No output device" },
        { "BlackHole may be the mic when sink is other", { { bhMic, hp }, "bh" }, { "", "", "hp" }, {}, Kind::Rebuild, "bh", "hp", "", "" },
        { "BlackHole default mic, BlackHole is sink -> no mic", { { bhMic }, "bh" }, { "", "", "" }, {}, Kind::Stop, "", "", "", "the Mac's default input is MicChain's output" },
        { "Default never moves the output", { { bh, dev("io", "Interface", 2, 2) }, "io" }, { "", "", "io" }, {}, Kind::Stop, "", "", "", "the Mac's default input is MicChain's output" },
        { "a chosen mic with the output as default input", { { bh, micA, dev("io", "Interface", 2, 2) }, "io" }, { "A", "", "io" }, {}, Kind::Rebuild, "A", "io", "", "" },
        { "chosen mic missing, default input is the output", { { bh }, "bh" }, { "A", "", "" }, {}, Kind::Stop, "", "", "", "No microphone" },
        { "monitor == sink dropped", { { bh, micA, hp }, "A" }, { "", "hp", "hp" }, {}, Kind::Rebuild, "A", "hp", "", "" },
        { "monitor distinct kept", { { bh, micA, hp, mon }, "A" }, { "", "mon", "hp" }, {}, Kind::Rebuild, "A", "hp", "mon", "" },
        { "same pair alive -> none", { { bh, micA, hp }, "A" }, { "", "", "hp" }, { "A", "hp", true, "" }, Kind::None, "", "", "", "" },
        { "preferred returns while on fallback -> rebuild", { { bh, micA, hp }, "A" }, { "", "", "hp" }, { "A", "bh", true, "" }, Kind::Rebuild, "A", "hp", "", "" },
        { "on fallback, preferred still gone -> none", { { bh, micA }, "A" }, { "", "", "hp" }, { "A", "bh", true, "" }, Kind::None, "", "", "", "" },
    };
    for (auto& r : rows)
    {
        INFO(r.name);
        auto a = decideDevices(r.now, r.w, r.active);
        CHECK(a.kind == r.kind);
        CHECK(a.inputUid == r.in);
        CHECK(a.sinkUid == r.sink);
        CHECK(a.monitorUid == r.monOut);
        CHECK(a.errorText == r.err);
    }
}

TEST_CASE("sinkCandidates / channelPairLabels")
{
    const auto hp = dev("hp", "Headphones", 0, 2);
    const auto uids = [](const std::vector<mac::DeviceInfo>& v) { std::vector<juce::String> u; for (auto& d : v) u.push_back(d.uid); return u; };
    CHECK(uids(sinkCandidates({ bh, micA, hp }, "A")) == std::vector<juce::String>{ "bh", "hp" }); // micA has no outputs
    CHECK(uids(sinkCandidates({ bh, hp }, "hp")) == std::vector<juce::String>{ "bh" });
    CHECK(sinkCandidates({}, "").empty());
    CHECK(channelPairLabels(0).isEmpty());
    CHECK(channelPairLabels(1) == juce::StringArray{ "1" });
    CHECK(channelPairLabels(2) == juce::StringArray{ "1-2" });
    CHECK(channelPairLabels(5) == juce::StringArray{ "1-2", "3-4", "5" });
    CHECK(channelPairLabels(16).size() == 8);
}

TEST_CASE("autoAvailable / sinkWarning / resolveSink")
{
    const auto hp = dev("hp", "Headphones", 0, 2);
    const std::vector<mac::DeviceInfo> all { bh, micA, hp };
    CHECK(autoAvailable(all, "bh"));            // has inputs: other apps can read it
    CHECK_FALSE(autoAvailable(all, "hp"));      // real output
    CHECK_FALSE(autoAvailable(all, "gone"));
    CHECK_FALSE(autoAvailable(all, ""));

    CHECK(sinkWarning(all, "bh", false).isEmpty());
    CHECK(sinkWarning(all, "hp", false) == "Output goes to a real device - watch for feedback if the mic can hear it");
    CHECK(sinkWarning(all, "bh", true) == "Bluetooth output adds latency to the main path");
    const auto both = sinkWarning(all, "hp", true);
    CHECK(both.contains("feedback")); CHECK(both.contains("Bluetooth"));
    CHECK(sinkWarning(all, "gone", false).isEmpty());

    CHECK(resolveSink(all, "hp", "A") == "hp");
    CHECK(resolveSink(all, "", "A") == "bh");
    CHECK(resolveSink(all, "gone", "A") == "bh");
    CHECK(resolveSink(all, "A", "A") == "bh");      // no outputs
    CHECK(resolveSink(all, "hp", "hp") == "bh");    // is the mic
    CHECK(resolveSink({ micA }, "", "A").isEmpty());
    CHECK(hasBlackHole(all));
    CHECK_FALSE(hasBlackHole({ micA }));
}

TEST_CASE("mic access: system status values map to MicAccess")
{
    using mac::MicAccess;
    CHECK(mac::micAccessFromStatus(0) == MicAccess::notDetermined);
    CHECK(mac::micAccessFromStatus(1) == MicAccess::restricted);
    CHECK(mac::micAccessFromStatus(2) == MicAccess::denied);
    CHECK(mac::micAccessFromStatus(3) == MicAccess::authorized);
    CHECK(mac::micAccessFromStatus(99) == MicAccess::authorized);
}

TEST_CASE("mic access: gate decides whether to open, ask or explain")
{
    using mac::MicAccess;
    auto is = [](MicAccess a, bool ask, const char* status)
    {
        const auto g = micGate(a);
        CHECK(g.ask == ask);
        CHECK(g.status == status);
    };
    is(MicAccess::authorized, false, "");
    is(MicAccess::notDetermined, true, "Waiting for microphone access");
    is(MicAccess::denied, false, "Error: microphone access is off");
    is(MicAccess::restricted, false, "Error: microphone access is restricted on this Mac");
}

TEST_CASE("mic watch: allowed access is not read while audio runs with a signal")
{
    MicWatch w;
    CHECK_FALSE(w.due(10000, true, 0.001f)); // signal: access works
    CHECK(w.due(10000, true, 0.f));
    CHECK_FALSE(w.due(13999, true, 0.f));
    CHECK(w.due(14000, true, 0.f));
}

TEST_CASE("mic watch: allowed access is read every few seconds while no audio runs")
{
    MicWatch w; // Auto waiting for an app: the meter may still hold the last block's peak
    CHECK(w.due(10000, false, 0.5f));
    CHECK_FALSE(w.due(13999, false, 0.5f));
    CHECK(w.due(14000, false, 0.f));
    CHECK_FALSE(w.poll(mac::MicAccess::denied));
    CHECK(w.due(15000, false, 0.f));
    CHECK(w.poll(mac::MicAccess::denied));
}

TEST_CASE("mic watch: missing access is read every second")
{
    using mac::MicAccess;
    for (auto a : { MicAccess::notDetermined, MicAccess::denied, MicAccess::restricted })
    {
        MicWatch w;
        w.set(a);
        CHECK(w.due(1000, false, 0.f));
        CHECK_FALSE(w.due(1999, false, 0.f));
        CHECK(w.due(2000, false, 0.f));
        CHECK(w.poll(MicAccess::authorized)); // gaining access applies at once
    }
}

TEST_CASE("mic watch: losing access needs a second reading")
{
    using mac::MicAccess;
    MicWatch w;
    REQUIRE(w.due(10000, true, 0.f));
    CHECK_FALSE(w.poll(MicAccess::denied));
    CHECK(w.access == MicAccess::authorized);
    CHECK(w.due(11000, true, 0.5f)); // confirms after 1 s, whatever the input does
    CHECK(w.poll(MicAccess::denied));
    CHECK(w.access == MicAccess::denied);

    MicWatch one;
    CHECK_FALSE(one.poll(MicAccess::denied));
    CHECK_FALSE(one.poll(MicAccess::authorized)); // a single odd reading is dropped
    CHECK_FALSE(one.poll(MicAccess::denied));     // and does not count towards the next
    CHECK(one.access == MicAccess::authorized);
}

TEST_CASE("mic watch: asks once, and again only after a mode change")
{
    using mac::MicAccess;
    MicWatch w;
    CHECK_FALSE(w.ask());
    w.set(MicAccess::notDetermined);
    CHECK(w.ask());
    CHECK_FALSE(w.ask());
    w.set(MicAccess::notDetermined);
    CHECK_FALSE(w.ask());
    w.askAgain();
    CHECK(w.ask());
    CHECK_FALSE(w.ask());
    w.set(MicAccess::denied);
    w.askAgain();
    CHECK_FALSE(w.ask());
}

TEST_CASE("restart limit: stops after 5 failures with the same devices")
{
    RestartLimit limit;
    CHECK(limit.allows("a"));
    for (int i = 0; i < 4; ++i) limit.failed("a");
    CHECK(limit.allows("a"));
    limit.failed("a");
    CHECK_FALSE(limit.allows("a"));
    limit.reset();
    CHECK(limit.allows("a"));
    for (int i = 0; i < 5; ++i) limit.failed("a");
    CHECK(limit.allows("b")); // the devices changed
    CHECK(limit.allows("a")); // and changed back: that is a change too
}

TEST_CASE("device key: changes with the devices, the default input and the wanted devices only")
{
    const DeviceSnapshot s { { bh, micA, micB }, "A" };
    const Wanted w { "A", "", "bh" };
    const auto key = deviceKey(s, w);
    CHECK(deviceKey({ { micB, bh, micA }, "A" }, w) == key);
    // MicChain's own aggregate is listed to this process while audio runs: a start must not count as a change.
    CHECK(deviceKey({ { bh, micA, micB, dev("com.micchain.aggregate.1", "MicChain Aggregate 1", 2, 2) }, "A" }, w) == key);
    CHECK(deviceKey({ { bh, micA }, "A" }, w) != key);
    // Only whether it has inputs and outputs: a count that flips on every failed start (a headset) must not reset the limit.
    CHECK(deviceKey({ { bh, micA, dev("B", "Mic B", 1) }, "A" }, w) == key);
    CHECK(deviceKey({ { bh, micA, dev("B", "Mic B", 0) }, "A" }, w) != key);
    CHECK(deviceKey({ { bh, micA, dev("B", "Mic B", 1, 1) }, "A" }, w) == deviceKey({ { bh, micA, dev("B", "Mic B", 1, 2) }, "A" }, w));
    CHECK(deviceKey({ { bh, micA, dev("B", "Mic B", 2, 2) }, "A" }, w) != key);
    CHECK(deviceKey({ { bh, micA, micB }, "B" }, w) != key);
    CHECK(deviceKey(s, { "", "", "bh" }) != key);
    CHECK(deviceKey(s, { "A", "B", "bh" }) != key);
    CHECK(deviceKey(s, { "A", "", "" }) != key);
}

TEST_CASE("saved device id: one of MicChain's own aggregates counts as not set")
{
    CHECK(savedDeviceUid(juce::String(mac::aggregateUidPrefix) + "1234").isEmpty());
    CHECK(savedDeviceUid(juce::var()).isEmpty());
    CHECK(savedDeviceUid("mic") == "mic"); // connected or not, any other id is kept
}
