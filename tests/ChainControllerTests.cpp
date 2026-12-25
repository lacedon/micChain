#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <utility>
#include "ChainHarness.h"
#include "engine/ChainController.h"
#include "engine/DeviceSetup.h"
#include "nodes/BuiltInNodes.h"
using namespace micchain;
using namespace micchain::test;

namespace
{
NodeRegistry reg() { NodeRegistry r; registerBuiltInNodes(r); return r; }

struct Listener : juce::ChangeListener
{
    int n = 0;
    void changeListenerCallback(juce::ChangeBroadcaster*) override { ++n; }
};

struct Fix
{
    NodeRegistry r = reg();
    Rig rig { 1.f };
    ChainController c { rig.e, r };
    std::vector<juce::String> ids()
    {
        std::vector<juce::String> v;
        for (int i = 0; i < c.size(); ++i) v.push_back(c.typeId(i));
        return v;
    }
    static void setGainDb(NodeBase* n, float db)
    {
        auto* p = n->apvts.getParameter("gain");
        p->setValueNotifyingHost(p->convertTo0to1(db));
    }
    static float gainDb(NodeBase* n) { return n->apvts.getRawParameterValue("gain")->load(); }
};
using V = std::vector<juce::String>;
}

TEST_CASE("controller: starts empty")
{
    Fix f;
    CHECK(f.c.size() == 0);
    CHECK(f.c.entryId(0) == ChainController::invalidId);
    CHECK(f.c.liveNode(42) == nullptr);
}
TEST_CASE("controller: insert places typeIds at the requested index, ids are unique")
{
    Fix f;
    auto a = f.c.insert(0, "gain");
    auto b = f.c.insert(1, "limiter");
    auto m = f.c.insert(1, "gate");
    REQUIRE(a != ChainController::invalidId); REQUIRE(b != ChainController::invalidId); REQUIRE(m != ChainController::invalidId);
    CHECK(a != b); CHECK(a != m); CHECK(b != m);
    CHECK(f.ids() == V { "gain", "gate", "limiter" });
    CHECK(f.c.entryId(1) == m);
    CHECK(f.c.indexOf(b) == 2);
    CHECK(f.c.liveNode(m)->getTypeId() == "gate");
}
TEST_CASE("controller: insert with out-of-range index clamps")
{
    Fix f;
    f.c.insert(99, "gain");
    f.c.insert(-5, "gate");
    CHECK(f.ids() == V { "gate", "gain" });
}
TEST_CASE("controller: unknown typeId rejected, nothing changes or notifies")
{
    Fix f;
    f.c.insert(0, "gain");
    Listener l; f.c.addChangeListener(&l);
    auto* before = f.c.liveNode(f.c.entryId(0));
    CHECK(f.c.insert(0, "nope") == ChainController::invalidId);
    CHECK(f.c.size() == 1);
    CHECK(f.c.liveNode(f.c.entryId(0)) == before);
    CHECK(l.n == 0);
    f.c.removeChangeListener(&l);
}
TEST_CASE("controller: remove drops the entry; unknown id returns false")
{
    Fix f;
    f.c.loadDefault();
    REQUIRE(f.c.size() == 5);
    auto eq = f.c.entryId(2);
    CHECK(f.c.remove(eq));
    CHECK(f.ids() == V { "gain", "gate", "compressor", "limiter" });
    CHECK(f.c.liveNode(eq) == nullptr);
    CHECK_FALSE(f.c.remove(eq));
    CHECK(f.c.size() == 4);
}
TEST_CASE("controller: move reorders, keeps the entry id, clamps")
{
    Fix f;
    f.c.loadDefault();
    REQUIRE(f.c.size() == 5);
    auto g = f.c.entryId(0);
    CHECK(f.c.move(g, 2));
    CHECK(f.ids() == V { "gate", "eq", "gain", "compressor", "limiter" });
    CHECK(f.c.entryId(2) == g);
    CHECK(f.c.move(g, 0));
    CHECK(f.ids() == V { "gain", "gate", "eq", "compressor", "limiter" });
    CHECK(f.c.move(g, 100));
    CHECK(f.ids() == V { "gate", "eq", "compressor", "limiter", "gain" });
    CHECK_FALSE(f.c.move(12345, 0));
}
TEST_CASE("controller: loadDefault gives gain, gate, eq, compressor, limiter and replaces existing")
{
    Fix f;
    f.c.insert(0, "limiter");
    f.c.loadDefault();
    CHECK(f.ids() == V { "gain", "gate", "eq", "compressor", "limiter" });
    for (int i = 0; i < 5; ++i) CHECK(f.c.liveNode(f.c.entryId(i)) != nullptr);
}
TEST_CASE("controller: parameter value survives move, insert and remove of another node")
{
    Fix f;
    f.c.loadDefault();
    REQUIRE(f.c.size() == 5);
    auto g = f.c.entryId(0);
    REQUIRE(f.c.liveNode(g) != nullptr);
    Fix::setGainDb(f.c.liveNode(g), 6.f);
    f.c.move(g, 3);
    CHECK(Fix::gainDb(f.c.liveNode(g)) == Catch::Approx(6.f).margin(0.01));
    f.c.insert(0, "gate");
    CHECK(Fix::gainDb(f.c.liveNode(g)) == Catch::Approx(6.f).margin(0.01));
    f.c.remove(f.c.entryId(0));
    CHECK(Fix::gainDb(f.c.liveNode(g)) == Catch::Approx(6.f).margin(0.01));
}
TEST_CASE("controller: bypass survives move and insert")
{
    Fix f;
    f.c.loadDefault();
    REQUIRE(f.c.size() == 5);
    auto gate = f.c.entryId(1);
    REQUIRE(f.c.setBypassed(gate, true));
    f.c.move(gate, 4);
    CHECK(f.c.liveNode(gate)->isBypassed());
    f.c.insert(0, "gain");
    CHECK(f.c.liveNode(gate)->isBypassed());
    CHECK_FALSE(f.c.liveNode(f.c.entryId(0))->isBypassed());
    CHECK_FALSE(f.c.setBypassed(9999, true));
}
TEST_CASE("controller: setBypassed toggles the live node without rebuilding or notifying")
{
    Fix f;
    f.c.loadDefault();
    REQUIRE(f.c.size() == 5);
    auto g = f.c.entryId(0);
    auto* before = f.c.liveNode(g);
    Listener l; f.c.addChangeListener(&l);
    f.c.setBypassed(g, true);
    CHECK(f.c.liveNode(g) == before);
    CHECK(before->isBypassed());
    f.c.setBypassed(g, false);
    CHECK(f.c.liveNode(g) == before);
    CHECK_FALSE(before->isBypassed());
    CHECK(l.n == 0);
    f.c.removeChangeListener(&l);
}
TEST_CASE("controller: structural ops create new node instances, never reuse the previous chain's")
{
    Fix f;
    f.c.loadDefault();
    REQUIRE(f.c.size() == 5);
    auto g = f.c.entryId(0), gate = f.c.entryId(1);
    auto *g0 = f.c.liveNode(g), *gate0 = f.c.liveNode(gate);
    f.c.move(g, 1);
    CHECK(f.c.liveNode(g) != g0);
    CHECK(f.c.liveNode(gate) != gate0);
    auto *g1 = f.c.liveNode(g);
    f.c.insert(0, "gain");
    CHECK(f.c.liveNode(g) != g1);
    auto *g2 = f.c.liveNode(g);
    f.c.remove(f.c.entryId(0));
    CHECK(f.c.liveNode(g) != g2);
}
TEST_CASE("controller: ids stay stable across rebuilds")
{
    Fix f;
    f.c.loadDefault();
    REQUIRE(f.c.size() == 5);
    int before[5];
    for (int i = 0; i < 5; ++i) before[i] = f.c.entryId(i);
    f.c.insert(5, "gain");
    CHECK(f.c.size() == 6);
    for (int i = 0; i < 5; ++i) CHECK(f.c.entryId(i) == before[i]);
}
TEST_CASE("controller: change notification fires once per structural op")
{
    Fix f;
    Listener l; f.c.addChangeListener(&l);
    auto a = f.c.insert(0, "gain");
    CHECK(l.n == 1);
    f.c.insert(1, "gate");
    CHECK(l.n == 2);
    f.c.move(a, 1);
    CHECK(l.n == 3);
    f.c.remove(a);
    CHECK(l.n == 4);
    f.c.loadDefault();
    CHECK(l.n == 5);
    f.c.removeChangeListener(&l);
}
TEST_CASE("controller: listener sees the new structure when notified")
{
    struct L : juce::ChangeListener
    {
        ChainController* c; int seen = -1;
        void changeListenerCallback(juce::ChangeBroadcaster*) override { seen = c->size(); }
    } l;
    Fix f;
    l.c = &f.c;
    f.c.addChangeListener(&l);
    f.c.loadDefault();
    CHECK(l.seen == 5);
    f.c.removeChangeListener(&l);
}
TEST_CASE("controller: audio passes through the published chain (DC through +6 dB gain after a move)")
{
    Fix f;
    f.c.insert(0, "gain");
    auto g = f.c.entryId(0);
    REQUIRE(f.c.liveNode(g) != nullptr);
    f.c.insert(1, "gate");
    Fix::setGainDb(f.c.liveNode(g), 6.f);
    f.c.setBypassed(f.c.entryId(1), true);
    f.c.move(g, 1);
    f.rig.blocks(40); // > 5 ms crossfade + gain smoothing
    f.rig.e.collectGarbage();
    CHECK(f.rig.out1.back() == Catch::Approx(std::pow(10.f, 6.f / 20.f)).margin(0.02));
}

TEST_CASE("controller: bypassed nodes contribute no latency")
{
    Fix f;
    auto id = f.c.insert(0, "limiter");
    auto* n = f.c.liveNode(id);
    n->apvts.getParameter("lookahead")->setValueNotifyingHost(1.f); // 3 ms
    n->prepareToPlay(kSr, kBlock);
    CHECK(f.c.totalLatencySamples() == 144);
    f.c.setBypassed(id, true);
    CHECK(f.c.totalLatencySamples() == 0);
    f.c.setBypassed(id, false);
    CHECK(f.c.totalLatencySamples() == 144);
}

TEST_CASE("controller: with audio stopped the replaced nodes outlive the change notification")
{
    struct LiveCount : juce::ChangeListener
    {
        int live = 0;
        void changeListenerCallback(juce::ChangeBroadcaster*) override { live = Tracking::live; }
    };
    Tracking::reset();
    Fix f;
    for (auto id : { "gain", "gate", "eq", "compressor", "limiter" })
        f.r.registerNode(id, id, [] { return std::make_unique<test::GainNode>(1.f); });
    const auto a = f.c.insert(0, "gain");
    f.c.insert(1, "gate");
    if (GENERATE(false, true)) { f.rig.blocks(6); f.c.move(a, 1); } // audio never started / ran, then stopped
    f.rig.e.collectGarbage();
    const int before = Tracking::live;
    LiveCount l;
    f.c.addChangeListener(&l);
    SECTION("insert") { f.c.insert(0, "eq"); CHECK(l.live == before + 3); }
    SECTION("remove") { f.c.remove(a); CHECK(l.live == before + 1); }
    SECTION("move") { f.c.move(a, 0); CHECK(l.live == before + 2); }
    SECTION("loadEntries") { f.c.loadEntries({ { "gain", false, {} } }); CHECK(l.live == before + 1); }
    SECTION("loadDefault") { f.c.loadDefault(); CHECK(l.live == before + 5); }
    f.c.removeChangeListener(&l);
}

TEST_CASE("controller: garbage collected during a notification frees nothing until every listener was told")
{
    struct First : juce::ChangeListener // stands for a plugin editor whose nested message loop runs the app's timer
    {
        std::function<void()> f;
        void changeListenerCallback(juce::ChangeBroadcaster*) override { if (auto g = std::exchange(f, nullptr)) g(); }
    } first;
    struct Last : juce::ChangeListener
    {
        int live = 0;
        void changeListenerCallback(juce::ChangeBroadcaster*) override { live = Tracking::live; }
    } last;
    Tracking::reset();
    Fix f;
    for (auto id : { "gain", "gate" }) f.r.registerNode(id, id, [] { return std::make_unique<test::GainNode>(1.f); });
    const auto a = f.c.insert(0, "gain");
    f.c.insert(1, "gate");
    const bool running = GENERATE(false, true);
    if (running) f.rig.blocks(6);
    f.rig.e.collectGarbage();
    REQUIRE(Tracking::live == 2);
    f.c.addChangeListener(&first);
    f.c.addChangeListener(&last);
    const auto collect = [&] { if (running) f.rig.blocks(12); f.rig.e.collectGarbage(); };
    SECTION("move") { first.f = collect; f.c.move(a, 1); CHECK(last.live == 4); }
    SECTION("loadEntries") { first.f = collect; f.c.loadEntries({ { "gain", false, {} } }); CHECK(last.live == 3); }
    SECTION("edits made inside the notification")
    {
        first.f = [&] { for (int i = 0; i < 100; ++i) { f.c.move(a, i % 2); collect(); } }; // more than the graveyard holds
        f.c.move(a, 1);
        CHECK(last.live == 2 + 2 + 200);
    }
    f.c.removeChangeListener(&first);
    f.c.removeChangeListener(&last);
    for (int i = 0; i < 3; ++i) collect(); // normal collection resumes; a full graveyard needs more than one round
    CHECK(Tracking::live == f.c.size());
    CHECK(Tracking::destroyedElsewhere == 0);
}

TEST_CASE("controller: a chain edit made while an old node is destroyed is not overwritten by the outer edit")
{
    struct Dying : test::GainNode // stands for a plugin whose destructor runs a message loop
    {
        std::function<void()>& onDie;
        explicit Dying(std::function<void()>& f) : GainNode(1.f), onDie(f) {}
        ~Dying() override { if (auto g = std::exchange(onDie, nullptr)) g(); }
    };
    std::function<void()> onDie;
    Fix f;
    f.r.registerNode("dying", "dying", [&] { return std::make_unique<Dying>(onDie); });
    const auto a = f.c.insert(0, "dying");
    const auto b = f.c.insert(1, "eq");
    f.c.move(a, 1); // the replaced chain now waits to be freed by the next collection
    const bool timer = GENERATE(false, true); // true also frees what the nested edit replaced
    const auto nested = [&](std::function<void()> edit) { onDie = [&f, edit, timer] { edit(); if (timer) f.rig.e.collectGarbage(); }; };
    SECTION("insert") { nested([&] { f.c.insert(0, "gate"); }); f.c.insert(99, "gain"); CHECK(f.ids() == V { "gate", "eq", "dying", "gain" }); }
    SECTION("remove") { nested([&] { f.c.insert(0, "gate"); }); CHECK(f.c.remove(b)); CHECK(f.ids() == V { "gate", "dying" }); }
    SECTION("move") { nested([&] { f.c.insert(0, "gate"); }); CHECK(f.c.move(a, 0)); CHECK(f.ids() == V { "dying", "gate", "eq" }); }
    SECTION("move of a node the nested edit removed") { nested([&] { f.c.remove(b); }); CHECK_FALSE(f.c.move(b, 1)); CHECK(f.ids() == V { "dying" }); }
    SECTION("remove of a node the nested edit removed") { nested([&] { f.c.remove(b); }); CHECK_FALSE(f.c.remove(b)); CHECK(f.ids() == V { "dying" }); }
    onDie = nullptr; // the chain's last nodes die with the fixture
}

TEST_CASE("controller: after an edit made while a node is created, restored or prepared, the entries are the published chain")
{
    // Stands for a plugin that runs a message loop inside each of these calls.
    struct Busy : test::GainNode
    {
        std::function<void(const juce::String&)>& hook;
        explicit Busy(std::function<void(const juce::String&)>& h) : GainNode(1.f), hook(h) { hook("create"); }
        bool setStateTree(const juce::ValueTree& t) override { hook("state"); return GainNode::setStateTree(t); }
        void prepareToPlay(double, int) override { hook("prepare"); }
    };
    std::function<void(const juce::String&)> hook = [](const juce::String&) {};
    Fix f;
    f.r.registerNode("busy", "busy", [&] { return std::make_unique<Busy>(hook); });
    const auto busy = f.c.insert(0, "busy");
    const auto g = f.c.insert(1, "gain");
    const bool running = GENERATE(false, true);
    if (running) f.rig.blocks(12);
    const juce::String stage = GENERATE("create", "state", "prepare");
    CAPTURE(running, stage);
    bool fired = false;
    hook = [&](const juce::String& at)
    {
        if (at != stage || std::exchange(fired, true)) return;
        const auto t = f.c.insert(0, "gate");
        if (f.c.indexOf(g) >= 0) f.c.move(g, 0);
        CHECK(f.c.liveNode(t) != nullptr);
        if (running) f.rig.blocks(12);
        f.rig.e.collectGarbage(); // the app's timer
    };
    SECTION("insert") { f.c.insert(0, "gain"); CHECK(f.ids() == V { "gain", "busy", "gain" }); }
    SECTION("remove") { f.c.remove(g); CHECK(f.ids() == V { "busy" }); f.c.insert(1, "gain"); }
    SECTION("move") { f.c.move(busy, 1); CHECK(f.ids() == V { "gain", "busy" }); }
    SECTION("loadEntries")
    {
        auto st = f.c.liveNode(busy)->getStateTree();
        f.c.loadEntries({ { "busy", false, st }, { "gain", false, {} } });
        CHECK(f.ids() == V { "busy", "gain" });
    }
    REQUIRE(fired);
    int n = 0; // set the gains through the entries and hear them: the entries' nodes are the ones that process audio
    for (int i = 0; i < f.c.size(); ++i)
        if (f.c.typeId(i) == "gain") { Fix::setGainDb(f.c.liveNode(f.c.entryId(i)), 6.f); ++n; }
    f.rig.blocks(60);
    CHECK(f.rig.out1.back() == Catch::Approx(std::pow(10.f, 6.f * n / 20.f)).margin(0.03));
    f.rig.e.collectGarbage();
    for (int i = 0; i < f.c.size(); ++i) CHECK_FALSE(f.c.liveNode(f.c.entryId(i))->isBypassed()); // reads freed memory without the fix
}

TEST_CASE("controller: an edit made in beforeChange is kept")
{
    Fix f;
    const auto g = f.c.insert(0, "gain");
    bool once = false;
    f.c.beforeChange = [&] { if (!std::exchange(once, true)) { f.c.insert(0, "gate"); f.rig.e.collectGarbage(); } };
    f.c.insert(1, "eq");
    CHECK(f.ids() == V { "gate", "gain", "eq" });
    Fix::setGainDb(f.c.liveNode(g), 6.f);
    f.rig.blocks(60);
    CHECK(f.rig.out1.back() == Catch::Approx(std::pow(10.f, 6.f / 20.f)).margin(0.02));
}

TEST_CASE("engine: a chain replaced while it is being prepared again outlives that prepare")
{
    struct Busy : test::GainNode
    {
        std::function<void()>& hook; bool& dead;
        Busy(std::function<void()>& h, bool& d) : GainNode(1.f), hook(h), dead(d) {}
        ~Busy() override { dead = true; }
        void prepareToPlay(double, int) override { if (auto h = std::exchange(hook, nullptr)) h(); }
    };
    Rig rig { 1.f };
    std::function<void()> hook; bool dead = false, diedInside = false;
    std::vector<std::unique_ptr<NodeBase>> v; v.push_back(std::make_unique<Busy>(hook, dead));
    rig.e.publishChain(std::make_unique<Chain>(std::move(v)));
    hook = [&] { rig.e.publishChain(gains({ 2.f })); rig.e.collectGarbage(); diedInside = dead; };
    rig.e.prepare(kSr, kBlock);
    CHECK_FALSE(diedInside);
    rig.e.collectGarbage();
    CHECK(dead);
}

TEST_CASE("engine: a device start with other values while a chain is prepared applies to every node", "[reentrant]")
{
    struct Node : test::GainNode
    {
        std::function<void()>& hook; std::pair<double, int> got; int prepares = 0;
        explicit Node(std::function<void()>& h) : GainNode(1.f), hook(h) {}
        void prepareToPlay(double sr, int block) override { got = { sr, block }; ++prepares; if (auto h = std::exchange(hook, nullptr)) h(); }
    };
    std::function<void()> hook;
    Fix f;
    f.r.registerNode("node", "node", [&] { return std::make_unique<Node>(hook); });
    f.c.insert(0, "node");
    f.c.insert(1, "node");
    const auto node = [&](int i) { return static_cast<Node*>(f.c.liveNode(f.c.entryId(i))); };
    std::pair<double, int> want { 96000.0, 32 };
    // what a device start in a nested message loop does
    const auto start = [&] { f.rig.e.prepare(want.first, want.second); };
    SECTION("new chain") { hook = start; f.c.insert(0, "node"); }
    SECTION("new chain, only the block size changes") { want = { kSr, 32 }; hook = start; f.c.insert(0, "node"); }
    SECTION("new chain, only the rate changes") { want = { 96000.0, kBlock }; hook = start; f.c.insert(0, "node"); }
    SECTION("values change again during the repeat")
    {
        want = { 44100.0, 128 };
        int skip = 2; // the other two nodes of the new chain: the call after them is in the repeat
        std::function<void()> again = [&] { if (skip-- > 0) hook = again; else start(); };
        hook = [&] { f.rig.e.prepare(96000.0, 32); hook = again; };
        f.c.insert(0, "node");
    }
    SECTION("current chain, prepared again") { f.rig.blocks(12); hook = start; f.rig.e.prepare(44100.0, 128); }
    CHECK(hook == nullptr);
    for (int i = 0; i < f.c.size(); ++i)
        CHECK(node(i)->got == want);

    // without a change in between, one prepare per node
    const int before = node(0)->prepares;
    f.rig.e.prepare(want.first, want.second);
    CHECK(node(0)->prepares == before + 1);
}

TEST_CASE("engine: reports that it is preparing until the outermost prepare ends", "[reentrant]")
{
    struct Busy : test::GainNode
    {
        std::function<void()>& hook;
        explicit Busy(std::function<void()>& h) : GainNode(1.f), hook(h) {}
        void prepareToPlay(double, int) override { if (auto h = std::exchange(hook, nullptr)) h(); }
    };
    Rig rig { 1.f };
    std::function<void()> hook;
    std::vector<std::unique_ptr<NodeBase>> v; v.push_back(std::make_unique<Busy>(hook));
    rig.e.publishChain(std::make_unique<Chain>(std::move(v)));
    bool inside = false, afterNested = false;
    hook = [&] { inside = rig.e.isPreparing(); rig.e.prepare(kSr, kBlock); afterNested = rig.e.isPreparing(); };
    CHECK_FALSE(rig.e.isPreparing());
    rig.e.prepare(kSr, kBlock);
    CHECK(inside);
    CHECK(afterNested);
    CHECK_FALSE(rig.e.isPreparing());
}

namespace
{
// A device that runs no audio, and a manager that offers only it.
struct FakeDevice : juce::AudioIODevice
{
    FakeDevice() : AudioIODevice("Fake", "Fake") {}
    juce::StringArray getOutputChannelNames() override { return { "1", "2" }; }
    juce::StringArray getInputChannelNames() override { return { "1" }; }
    juce::Array<double> getAvailableSampleRates() override { return { 48000.0, 96000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 32, 64 }; }
    int getDefaultBufferSize() override { return 64; }
    juce::String open(const juce::BigInteger&, const juce::BigInteger&, double r, int b) override { rate = r; block = b; return {}; }
    void close() override { stop(); }
    bool isOpen() override { return true; }
    void start(juce::AudioIODeviceCallback* c) override { callback = c; if (c != nullptr) c->audioDeviceAboutToStart(this); }
    void stop() override { if (auto* c = std::exchange(callback, nullptr)) c->audioDeviceStopped(); }
    bool isPlaying() override { return callback != nullptr; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return block; }
    double getCurrentSampleRate() override { return rate; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return 3; }
    juce::BigInteger getActiveInputChannels() const override { return 1; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
    // as JUCE's CoreAudio device does from its timer
    void restart(double r, int b) { auto* c = callback; stop(); open({}, {}, r, b); start(c); }
    juce::AudioIODeviceCallback* callback = nullptr;
    double rate = 0; int block = 0;
};
struct FakeType : juce::AudioIODeviceType
{
    FakeType() : AudioIODeviceType("Fake") {}
    void scanForDevices() override {}
    juce::StringArray getDeviceNames(bool) const override { return { "Fake" }; }
    int getDefaultDeviceIndex(bool) const override { return 0; }
    int getIndexOfDevice(juce::AudioIODevice*, bool) const override { return 0; }
    bool hasSeparateInputsAndOutputs() const override { return false; }
    juce::AudioIODevice* createDevice(const juce::String&, const juce::String&) override { return new FakeDevice(); }
};
struct FakeManager : juce::AudioDeviceManager
{
    void createAudioDeviceTypes(juce::OwnedArray<juce::AudioIODeviceType>& l) override { l.add(new FakeType()); }
};
}

TEST_CASE("addCallback: the engine gets the values of a device that restarts or closes while it is added", "[reentrant]")
{
    struct Node : test::GainNode
    {
        std::function<void()>& hook; std::pair<double, int> got; int prepares = 0;
        explicit Node(std::function<void()>& h) : GainNode(1.f), hook(h) {}
        void prepareToPlay(double sr, int block) override { got = { sr, block }; ++prepares; if (auto h = std::exchange(hook, nullptr)) h(); }
    };
    juce::ScopedJuceInitialiser_GUI juceInit;
    std::function<void()> hook;
    Engine e;
    auto owned = std::make_unique<Node>(hook);
    auto& node = *owned;
    std::vector<std::unique_ptr<NodeBase>> v; v.push_back(std::move(owned));
    e.publishChain(std::make_unique<Chain>(std::move(v)));

    FakeManager dm;
    dm.initialise(1, 2, nullptr, true);
    juce::AudioDeviceManager::AudioDeviceSetup s;
    s.inputDeviceName = s.outputDeviceName = "Fake"; s.sampleRate = kSr; s.bufferSize = kBlock;
    REQUIRE(dm.setAudioDeviceSetup(s, true).isEmpty());
    auto* dev = dynamic_cast<FakeDevice*>(dm.getCurrentAudioDevice());
    REQUIRE(dev != nullptr);
    REQUIRE(dev->rate == kSr);
    REQUIRE(dev->block == kBlock);
    node.prepares = 0;

    SECTION("no restart: prepared once, and the engine says so meanwhile")
    {
        bool preparing = false;
        hook = [&] { preparing = e.isPreparing(); };
        CHECK(addCallback(dm, e) == dev);
        CHECK(preparing);
        CHECK(node.prepares == 1);
        CHECK(node.got == std::pair(kSr, kBlock));
    }
    SECTION("restart with other values")
    {
        hook = [&] { dev->restart(96000.0, 32); };
        CHECK(addCallback(dm, e) == dev);
        CHECK(node.got == std::pair(96000.0, 32));
        CHECK(e.crossfadeSamples() == 480); // the engine itself too
        dev->restart(kSr, kBlock);          // it is in JUCE's list now, and once only
        CHECK(node.prepares == 3);
        CHECK(node.got == std::pair(kSr, kBlock));
    }
    SECTION("restart again while it is added again")
    {
        hook = [&] { dev->restart(96000.0, 32); hook = [&] { dev->restart(96000.0, 64); }; };
        CHECK(addCallback(dm, e) == dev);
        CHECK(node.got == std::pair(96000.0, 64));
        CHECK(node.prepares == 3);
    }
    SECTION("closed")
    {
        hook = [&] { dm.closeAudioDevice(); };
        CHECK(addCallback(dm, e) == nullptr);
    }
    dm.removeAudioCallback(&e);
}
