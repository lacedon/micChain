#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include "AllocHook.h"
#include "ChainHarness.h"
#include "engine/ChainController.h"
#include "engine/PlaceholderNode.h"
#include "engine/PluginNode.h"
#include "nodes/BuiltInNodes.h"
#include "persistence/ChainSerializer.h"
using namespace micchain;
using namespace micchain::test;

namespace
{
// Real built-in Apple AUDelay, found in-process (no helper). Message thread (Catch main thread) is fine for synchronous creation.
struct Host
{
    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList list;
    juce::PluginDescription delay;
    Host()
    {
        formats.addFormat(new juce::AudioUnitPluginFormat());
        juce::OwnedArray<juce::PluginDescription> found;
        formats.getFormat(0)->findAllTypesForFile(found, "AudioUnit:Delays/aufx,dely,appl");
        REQUIRE(found.size() >= 1);
        delay = *found[0];
        INFO(delay.createIdentifierString().toStdString() + " | " + delay.fileOrIdentifier.toStdString());
        REQUIRE(delay.manufacturerName == "Apple");
        list.addType(delay);
    }
    std::unique_ptr<PluginNode> make()
    {
        juce::String err;
        auto n = PluginNode::create(delay, formats, err);
        INFO(err.toStdString());
        REQUIRE(n != nullptr);
        return n;
    }
};

// Fake instances: stereo-only (gain 2 both channels) or mono (gain 2), latency 37.
struct Fake : juce::AudioPluginInstance
{
    bool stereoOnly; int channelsSeen = 0;
    bool acceptsBoth = false, active = false; mutable int layoutCallsWhileActive = 0; int prepares = 0;
    bool refusesBusOff = false; float sidePeak = 0.f;
    static BusesProperties buses(juce::AudioChannelSet main, int sideChannels, bool secondOutput)
    {
        auto b = BusesProperties().withInput("In", main, true).withOutput("Out", main, true);
        if (sideChannels > 0) b = b.withInput("Side", juce::AudioChannelSet::canonicalChannelSet(sideChannels), true);
        if (secondOutput) b = b.withOutput("Aux", juce::AudioChannelSet::stereo(), true);
        return b;
    }
    explicit Fake(bool stereo, juce::AudioChannelSet cs = {}, int sideChannels = 0, bool secondOutput = false)
        : juce::AudioPluginInstance(buses(!cs.isDisabled() ? cs : stereo ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::mono(),
                                          sideChannels, secondOutput)),
          stereoOnly(stereo) {}
    void fillInPluginDescription(juce::PluginDescription& d) const override { d.name = "Fake"; d.pluginFormatName = "Fake"; d.fileOrIdentifier = "fake"; d.uniqueId = d.deprecatedUid = 7; }
    const juce::String getName() const override { return "Fake"; }
    void prepareToPlay(double, int) override { setLatencySamples(37); active = true; ++prepares; }
    void releaseResources() override { active = false; }
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        channelsSeen = b.getNumChannels();
        for (int c = 0; c < b.getNumChannels(); ++c) b.applyGain(c, 0, b.getNumSamples(), 2.f);
        // Then dirties every extra channel: the next block must get silence there again, and none of it may reach the output.
        const int in = getMainBusNumInputChannels();
        for (int c = in; c < getTotalNumInputChannels(); ++c) sidePeak = juce::jmax(sidePeak, b.getMagnitude(c, 0, b.getNumSamples()));
        for (int c = getMainBusNumOutputChannels(); c < b.getNumChannels(); ++c)
            juce::FloatVectorOperations::fill(b.getWritePointer(c), 0.9f, b.getNumSamples());
    }
    bool isBusesLayoutSupported(const BusesLayout& l) const override
    {
        if (active) ++layoutCallsWhileActive; // a live, processing plugin must never be probed
        if (refusesBusOff) // like an Audio Unit: no bus can be switched off
            for (auto* side : { &l.inputBuses, &l.outputBuses })
                for (auto& set : *side)
                    if (set.isDisabled()) return false;
        if (acceptsBoth) return l.getMainInputChannelSet() == l.getMainOutputChannelSet() && l.getMainInputChannelSet().size() <= 2 && l.getMainInputChannelSet().size() > 0;
        auto want = stereoOnly ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::mono();
        return l.getMainInputChannelSet() == want && l.getMainOutputChannelSet() == want;
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 0; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
};

std::vector<float> sine(int n) { std::vector<float> v((size_t) n); for (int i = 0; i < n; ++i) v[(size_t) i] = 0.5f * std::sin(0.1f * (float) i); return v; }

void run(NodeBase& n, std::vector<float>& x)
{
    float* ch[1] = { x.data() };
    juce::AudioBuffer<float> b(ch, 1, (int) x.size());
    juce::MidiBuffer m;
    n.processBlock(b, m);
}

juce::AudioProcessorParameter* firstParam(PluginNode& n)
{
    auto& ps = n.plugin()->getParameters();
    REQUIRE(ps.size() > 0);
    return ps[0];
}

const juce::String kUnknown = "plugin:AudioUnit-nosuch-deadbeef-appl";
juce::ValueTree fakeState()
{
    juce::ValueTree t("Plugin");
    t.setProperty("description", "<PLUGIN name=\"Gone\"/>", nullptr);
    t.setProperty("state", "QUJDRA==", nullptr);
    return t;
}
}

TEST_CASE("PluginNode: typeId is plugin: + identifier string and plugin() is exposed", "[plugin][node]")
{
    Host h; auto n = h.make();
    CHECK(n->getTypeId() == "plugin:" + h.delay.createIdentifierString());
    CHECK(n->plugin() != nullptr);
    CHECK(n->getTypeId().startsWith("plugin:"));
}

TEST_CASE("PluginNode: real AUDelay processes a sine to finite output", "[plugin][node]")
{
    Host h; auto n = h.make();
    n->setPlayConfigDetails(1, 1, kSr, kBlock);
    n->prepareToPlay(kSr, kBlock);
    auto x = sine(kBlock);
    for (int i = 0; i < 50; ++i) { x = sine(kBlock); run(*n, x); }
    for (float v : x) REQUIRE(std::isfinite(v));
    CHECK(n->inputMeter.peak.load() > 0.f); // meters are inherited and updated
}

TEST_CASE("PluginNode: bypass passes the input untouched", "[plugin][node]")
{
    Host h; auto n = h.make();
    n->setPlayConfigDetails(1, 1, kSr, kBlock);
    n->prepareToPlay(kSr, kBlock);
    n->setBypassed(true);
    auto x = sine(kBlock), ref = x;
    run(*n, x);
    CHECK(x == ref);
}

TEST_CASE("PluginNode: wet/dry mix 0 of the AUDelay passes the signal (dry only)", "[plugin][node]")
{
    Host h; auto n = h.make();
    n->setPlayConfigDetails(1, 1, kSr, kBlock);
    n->prepareToPlay(kSr, kBlock);
    bool set = false;
    for (auto* p : n->plugin()->getParameters())
        if (p->getName(64).containsIgnoreCase("Wet")) { p->setValue(0.f); set = true; }
    REQUIRE(set);
    auto x = sine(kBlock), ref = x;
    for (int i = 0; i < 20; ++i) { x = ref; run(*n, x); }
    for (size_t i = 0; i < x.size(); ++i) REQUIRE(x[i] == Catch::Approx(ref[i]).margin(1e-3));
}

TEST_CASE("PluginNode: latency follows the plugin after prepare (mono and stereo fakes)", "[plugin][node]")
{
    for (bool stereo : { false, true })
    {
        PluginNode n(std::make_unique<Fake>(stereo), juce::PluginDescription());
        n.setPlayConfigDetails(1, 1, kSr, kBlock);
        n.prepareToPlay(kSr, kBlock);
        CHECK(n.getLatencySamples() == 37);
    }
}

TEST_CASE("PluginNode: mono-capable plugin gets 1 channel; stereo-only gets 2 with mono duplicated and outputs averaged", "[plugin][node]")
{
    SECTION("mono layout")
    {
        auto f = std::make_unique<Fake>(false); auto* fp = f.get();
        PluginNode n(std::move(f), juce::PluginDescription());
        n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock);
        std::vector<float> x(kBlock, 0.25f); run(n, x);
        CHECK(fp->channelsSeen == 1);
        for (float v : x) CHECK(v == Catch::Approx(0.5f));
    }
    SECTION("stereo fallback")
    {
        auto f = std::make_unique<Fake>(true); auto* fp = f.get();
        PluginNode n(std::move(f), juce::PluginDescription());
        n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock);
        std::vector<float> x(kBlock, 0.25f); run(n, x);
        CHECK(fp->channelsSeen == 2);
        for (float v : x) CHECK(v == Catch::Approx(0.5f)); // both channels 0.5 -> average 0.5
    }
}

TEST_CASE("PluginNode: re-prepare never touches the layout of an active instance", "[plugin][node]")
{
    for (bool stereo : { false, true })
    {
        auto f = std::make_unique<Fake>(stereo); auto* fp = f.get();
        PluginNode n(std::move(f), juce::PluginDescription());
        n.setPlayConfigDetails(1, 1, kSr, kBlock);
        n.prepareToPlay(kSr, kBlock);
        n.prepareToPlay(kSr, kBlock);
        n.prepareToPlay(kSr, kBlock * 2);
        CHECK(fp->layoutCallsWhileActive == 0);
        CHECK(fp->prepares == 3);
        std::vector<float> x(kBlock, 0.25f); run(n, x);
        CHECK(fp->channelsSeen == (stereo ? 2 : 1));
        CHECK(x[0] == Catch::Approx(0.5f));
    }
}

TEST_CASE("PluginNode: plugin whose default is stereo and also accepts mono gets stereo", "[plugin][node]")
{
    auto f = std::make_unique<Fake>(true); auto* fp = f.get(); fp->acceptsBoth = true;
    PluginNode n(std::move(f), juce::PluginDescription());
    n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock);
    std::vector<float> x(kBlock, 0.25f); run(n, x);
    CHECK(fp->channelsSeen == 2);
}

TEST_CASE("PluginNode: plugin that refuses to switch its sidechain off gets silence there", "[plugin][node]")
{
    for (bool stereo : { false, true })
    {
        auto f = std::make_unique<Fake>(stereo, juce::AudioChannelSet(), 2); auto* fp = f.get(); fp->refusesBusOff = true;
        PluginNode n(std::move(f), juce::PluginDescription());
        REQUIRE(n.configureLayout());
        n.setPlayConfigDetails(1, 1, kSr, kBlock);
        for (int block : { kBlock, 16 }) // re-prepare with another block size
        {
            n.prepareToPlay(kSr, block);
            for (int i = 0; i < 3; ++i)
            {
                std::vector<float> x(kBlock, 0.25f); run(n, x);
                for (float v : x) REQUIRE(v == Catch::Approx(0.5f));
            }
        }
        CHECK(fp->channelsSeen == (stereo ? 4 : 3));
        CHECK(fp->sidePeak == 0.f);
        CHECK(n.getLatencySamples() == 37);
    }
}

TEST_CASE("PluginNode: only the main output of a plugin with a second output is used", "[plugin][node]")
{
    for (bool stereo : { false, true })
    {
        auto f = std::make_unique<Fake>(stereo, juce::AudioChannelSet(), 0, true); auto* fp = f.get(); fp->refusesBusOff = true;
        PluginNode n(std::move(f), juce::PluginDescription());
        REQUIRE(n.configureLayout());
        n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock);
        for (int i = 0; i < 3; ++i)
        {
            std::vector<float> x(kBlock, 0.25f); run(n, x);
            for (float v : x) REQUIRE(v == Catch::Approx(0.5f));
        }
        CHECK(fp->channelsSeen == (stereo ? 4 : 3));
    }
}

TEST_CASE("PluginNode: extra buses that can be switched off are switched off", "[plugin][node]")
{
    for (bool stereo : { false, true })
    {
        auto f = std::make_unique<Fake>(stereo, juce::AudioChannelSet(), 2, true); auto* fp = f.get();
        PluginNode n(std::move(f), juce::PluginDescription());
        n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock);
        std::vector<float> x(kBlock, 0.25f); run(n, x);
        CHECK(fp->channelsSeen == (stereo ? 2 : 1));
        CHECK(fp->getTotalNumOutputChannels() == (stereo ? 2 : 1));
    }
}

TEST_CASE("PluginNode: an Audio Unit that is not an effect keeps being refused if it cannot switch buses off", "[plugin][node]")
{
    auto configures = [](const char* format, const char* category, bool refuses)
    {
        auto f = std::make_unique<Fake>(true, juce::AudioChannelSet(), 2); f->refusesBusOff = refuses;
        juce::PluginDescription d; d.pluginFormatName = format; d.category = category;
        PluginNode n(std::move(f), d);
        return n.configureLayout();
    };
    CHECK(configures("AudioUnit", "Effect", true));
    CHECK(configures("VST3", "Fx|Dynamics", true));
    CHECK_FALSE(configures("AudioUnit", "Mixer", true));
    CHECK_FALSE(configures("AudioUnit", "", true)); // format converters: splitters, mergers
    CHECK(configures("AudioUnit", "Mixer", false)); // as before
}

TEST_CASE("PluginNode: a layout that no longer fits at prepare time passes audio through", "[plugin][node]")
{
    // {bus to change after negotiation, its new channel count, still processed}
    for (auto [bus, channels, processed] : { std::tuple { 0, 1, false }, std::tuple { 1, 29, true }, std::tuple { 1, 30, false } })
    {
        auto f = std::make_unique<Fake>(true, juce::AudioChannelSet(), 2); auto* fp = f.get(); fp->refusesBusOff = true;
        PluginNode n(std::move(f), juce::PluginDescription());
        REQUIRE(n.configureLayout());
        auto l = fp->getBusesLayout();
        l.inputBuses.set(bus, juce::AudioChannelSet::canonicalChannelSet(channels));
        if (bus == 0) { l.outputBuses.set(0, l.inputBuses[0]); fp->stereoOnly = false; }
        REQUIRE(fp->setBusesLayout(l));
        n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock);
        std::vector<float> x(kBlock, 0.25f); run(n, x);
        INFO("bus " << bus << ", " << channels << " channels");
        CHECK(x[0] == Catch::Approx(processed ? 0.5f : 0.25f));
    }
}

TEST_CASE("PluginNode: 32 or more channels with buses that cannot be switched off is refused", "[plugin][node]")
{
    for (int side : { 29, 30, 32 }) // stereo main: 31, 32, 34 channels in total
    {
        auto f = std::make_unique<Fake>(true, juce::AudioChannelSet(), side); f->refusesBusOff = true;
        PluginNode n(std::move(f), juce::PluginDescription());
        CHECK(n.configureLayout() == (side == 29));
    }
}

TEST_CASE("PluginNode: processBlock does not allocate after prepare (wrapper path, fake plugin)", "[plugin][node][rt]")
{
    // The real AU may allocate internally; this asserts only our wrapper's path (mono and stereo-duplicate).
    for (bool stereo : { false, true })
    for (int side : { 0, 2 })
    {
        auto f = std::make_unique<Fake>(stereo, juce::AudioChannelSet(), side); f->refusesBusOff = true;
        PluginNode n(std::move(f), juce::PluginDescription());
        n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock);
        std::vector<float> x(kBlock, 0.25f);
        run(n, x); // warm-up
        long viol;
        { allochook::NoAlloc g; for (int i = 0; i < 20; ++i) { std::fill(x.begin(), x.end(), 0.25f); run(n, x); } viol = g.count(); }
        CHECK(viol == 0);
        CHECK(x[0] == Catch::Approx(0.5f)); // and it actually processed
    }
}

TEST_CASE("PluginNode: state tree holds description XML + base64 state and round-trips a parameter", "[plugin][node][state]")
{
    Host h; auto a = h.make();
    a->setPlayConfigDetails(1, 1, kSr, kBlock); a->prepareToPlay(kSr, kBlock);
    auto* p = firstParam(*a);
    const float target = p->getValue() > 0.5f ? 0.2f : 0.8f;
    p->setValue(target);
    auto t = a->getStateTree();
    REQUIRE(t.isValid());
    CHECK(t["description"].toString().isNotEmpty());
    CHECK(juce::XmlDocument::parse(t["description"].toString()) != nullptr);
    CHECK(t["state"].toString().isNotEmpty());

    auto b = h.make();
    b->setPlayConfigDetails(1, 1, kSr, kBlock); b->prepareToPlay(kSr, kBlock);
    REQUIRE(b->setStateTree(t));
    CHECK(firstParam(*b)->getValue() == Catch::Approx(target).margin(0.02));
}

TEST_CASE("PluginNode: setStateTree rejects a foreign tree", "[plugin][node][state]")
{
    Host h; auto n = h.make();
    CHECK_FALSE(n->setStateTree(juce::ValueTree("Nope")));
}

TEST_CASE("PluginNode: create fails cleanly for a bogus description", "[plugin][node]")
{
    Host h;
    juce::PluginDescription d; d.pluginFormatName = "AudioUnit"; d.fileOrIdentifier = "AudioUnit:Effects/aufx,zzzz,zzzz"; d.name = "x";
    juce::String err;
    CHECK(PluginNode::create(d, h.formats, err) == nullptr);
    CHECK(err.isNotEmpty());
}

TEST_CASE("PlaceholderNode: pass-through, keeps typeId and state verbatim", "[plugin][placeholder]")
{
    PlaceholderNode n(kUnknown);
    CHECK(n.getTypeId() == kUnknown);
    CHECK(n.isPlaceholder());
    auto s = fakeState();
    CHECK(n.setStateTree(s));
    CHECK(n.getStateTree().isEquivalentTo(s));
    n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock);
    auto x = sine(kBlock), ref = x; run(n, x);
    CHECK(x == ref);
}

TEST_CASE("registry fallback: unknown plugin id -> PlaceholderNode, known id -> PluginNode, built-ins unaffected", "[plugin][registry]")
{
    Host h;
    NodeRegistry r; registerBuiltInNodes(r);
    r.setFallback(makePluginFallback(h.list, h.formats));
    CHECK(r.has(kUnknown));
    CHECK_FALSE(r.has("nonsense"));
    CHECK(r.create("nonsense") == nullptr);
    CHECK(r.create("gain")->getTypeId() == "gain");
    auto u = r.create(kUnknown);
    REQUIRE(u != nullptr);
    CHECK(u->getTypeId() == kUnknown);
    CHECK(dynamic_cast<PlaceholderNode*>(u.get()) != nullptr);
    auto k = r.create("plugin:" + h.delay.createIdentifierString());
    REQUIRE(k != nullptr);
    CHECK(dynamic_cast<PluginNode*>(k.get()) != nullptr);
}

TEST_CASE("ChainController: inserts a plugin typeId and keeps its state across a structural rebuild", "[plugin][controller]")
{
    Host h;
    NodeRegistry r; registerBuiltInNodes(r); r.setFallback(makePluginFallback(h.list, h.formats));
    Rig rig { 1.f }; ChainController c { rig.e, r };
    const auto type = "plugin:" + h.delay.createIdentifierString();
    CHECK(c.isKnownType(type));
    auto id = c.insert(0, type);
    REQUIRE(id != ChainController::invalidId);
    CHECK(c.typeId(0) == type);
    auto* pn = dynamic_cast<PluginNode*>(c.liveNode(id));
    REQUIRE(pn != nullptr);
    auto* p = firstParam(*pn);
    const float target = p->getValue() > 0.5f ? 0.2f : 0.8f;
    p->setValue(target);
    c.setBypassed(id, true);

    c.insert(0, "gain"); // rebuild: plugin is re-created, state restored
    auto* pn2 = dynamic_cast<PluginNode*>(c.liveNode(id));
    REQUIRE(pn2 != nullptr);
    CHECK(c.liveNode(id)->isBypassed());
    CHECK(firstParam(*pn2)->getValue() == Catch::Approx(target).margin(0.02));
    // shortcut under test: instance is re-created on each rebuild (v1)
}

TEST_CASE("ChainController: unknown plugin id loads as placeholder and is never dropped", "[plugin][controller]")
{
    Host h;
    NodeRegistry r; registerBuiltInNodes(r); r.setFallback(makePluginFallback(h.list, h.formats));
    Rig rig { 1.f }; ChainController c { rig.e, r };
    auto s = fakeState();
    CHECK(c.loadEntries({ { "gain", false, {} }, { kUnknown, true, s } }) == 2);
    auto* ph = dynamic_cast<PlaceholderNode*>(c.liveNode(c.entryId(1)));
    REQUIRE(ph != nullptr);
    CHECK(ph->isBypassed());
    CHECK(ph->getStateTree().isEquivalentTo(s));
    c.insert(0, "limiter"); // rebuild keeps the placeholder state
    ph = dynamic_cast<PlaceholderNode*>(c.liveNode(c.entryId(2)));
    REQUIRE(ph != nullptr);
    CHECK(ph->getStateTree().isEquivalentTo(s));
    CHECK(c.typeId(2) == kUnknown);
}

TEST_CASE("ChainSerializer: missing plugin round-trips verbatim; real plugin round-trips descriptor + state", "[plugin][persistence]")
{
    Host h;
    NodeRegistry r; registerBuiltInNodes(r); r.setFallback(makePluginFallback(h.list, h.formats));
    Rig rig { 1.f }; ChainController c { rig.e, r };
    const auto type = "plugin:" + h.delay.createIdentifierString();
    auto s = fakeState();
    c.loadEntries({ { "gain", false, {} }, { type, false, {} }, { kUnknown, false, s } });
    auto* pn = dynamic_cast<PluginNode*>(c.liveNode(c.entryId(1)));
    REQUIRE(pn != nullptr);
    auto* p = firstParam(*pn);
    const float target = p->getValue() > 0.5f ? 0.2f : 0.8f;
    p->setValue(target);

    auto xml = toValueTree(c).toXmlString();
    auto parsed = juce::ValueTree::fromXml(xml);
    Rig rig2 { 1.f }; ChainController c2 { rig2.e, r };
    juce::StringArray warnings;
    REQUIRE(restore(c2, parsed, warnings));
    REQUIRE(c2.size() == 3);
    CHECK(c2.typeId(1) == type);
    CHECK(c2.typeId(2) == kUnknown);
    CHECK(warnings.isEmpty());
    auto* pn2 = dynamic_cast<PluginNode*>(c2.liveNode(c2.entryId(1)));
    REQUIRE(pn2 != nullptr);
    CHECK(firstParam(*pn2)->getValue() == Catch::Approx(target).margin(0.02));
    auto* ph = dynamic_cast<PlaceholderNode*>(c2.liveNode(c2.entryId(2)));
    REQUIRE(ph != nullptr);
    CHECK(ph->getStateTree().isEquivalentTo(s));
    // re-serialize: the placeholder's Node subtree is identical to the original
    auto again = toValueTree(c2).getChildWithName("Chain").getChild(2);
    CHECK(again["typeId"].toString() == kUnknown);
    CHECK(again.getChild(0).isEquivalentTo(s));
}

namespace
{
juce::PluginDescription fakeDesc(const juce::String& name = "A")
{ juce::PluginDescription d; d.name = name; d.pluginFormatName = "Fake"; d.fileOrIdentifier = name; d.uniqueId = d.deprecatedUid = name.hashCode(); return d; }
struct Odd : Fake { Odd() : Fake(false, juce::AudioChannelSet::quadraphonic()) {} bool isBusesLayoutSupported(const BusesLayout&) const override { return false; } };
struct Counting : Fake { int* released; Counting(int* r) : Fake(false), released(r) {} void releaseResources() override { ++*released; } };
}

TEST_CASE("PluginNode: isUsableEffect rejects instruments and plugins without inputs; create() reports it", "[plugin][node]")
{
    juce::PluginDescription d; d.numInputChannels = 2;
    CHECK(isUsableEffect(d));
    d.isInstrument = true; CHECK_FALSE(isUsableEffect(d));
    d.isInstrument = false; d.numInputChannels = 0; CHECK_FALSE(isUsableEffect(d));
    juce::AudioPluginFormatManager f; juce::String err;
    CHECK(PluginNode::create(d, f, err) == nullptr);
    CHECK(err.isNotEmpty());
}

TEST_CASE("PluginNode: unsupported layout -> configureLayout false and audio passes through", "[plugin][node]")
{
    PluginNode n(std::make_unique<Odd>(), fakeDesc());
    CHECK_FALSE(n.configureLayout());
    n.prepareToPlay(kSr, kBlock);
    auto x = sine(kBlock), ref = x; run(n, x);
    CHECK(x == ref);
}

TEST_CASE("PluginNode: maxBlock 0 does not hang; larger blocks are chunked", "[plugin][node]")
{
    for (bool stereo : { false, true })
    {
        PluginNode n(std::make_unique<Fake>(stereo), fakeDesc());
        n.prepareToPlay(kSr, 0);
        std::vector<float> x(kBlock, 0.25f); run(n, x);
        CHECK(x[0] == 0.25f);
        n.prepareToPlay(kSr, 16);
        run(n, x);
        for (float v : x) CHECK(v == Catch::Approx(0.5f));
    }
}

TEST_CASE("PluginNode: destructor releases the plugin", "[plugin][node]")
{
    int released = 0;
    { PluginNode n(std::make_unique<Counting>(&released), fakeDesc()); }
    CHECK(released >= 1);
}

TEST_CASE("PluginNode: setStateTree rejects mismatched description and bad base64", "[plugin][node][state]")
{
    PluginNode a(std::make_unique<Fake>(false), fakeDesc("A")), b(std::make_unique<Fake>(false), fakeDesc("B"));
    auto t = a.getStateTree();
    CHECK(a.setStateTree(t));
    CHECK_FALSE(b.setStateTree(t));
    t.setProperty("state", "!!not base64!!", nullptr);
    CHECK_FALSE(a.setStateTree(t));
    CHECK_FALSE(a.setStateTree(fakeState())); // description names a different plugin
}

TEST_CASE("PlaceholderNode: empty state tree is valid; fallback records the reason", "[plugin][placeholder]")
{
    PlaceholderNode n(kUnknown, "why");
    CHECK(n.getStateTree().isValid());
    CHECK(n.reason() == "why");
    juce::AudioPluginFormatManager f; juce::KnownPluginList l;
    auto p = makePluginFallback(l, f)(kUnknown);
    auto* ph = dynamic_cast<PlaceholderNode*>(p.get());
    REQUIRE(ph != nullptr);
    CHECK(ph->reason().isNotEmpty());
}

TEST_CASE("PluginNode: enabling after a bypass does not call the plugin's reset()", "[plugin][node]")
{
    struct Counting : Fake { Counting() : Fake(false) {} void reset() override { ++resets; } int resets = 0; };
    auto owned = std::make_unique<Counting>();
    auto* fake = owned.get();
    PluginNode node(std::move(owned), {});
    node.prepareToPlay(48000.0, 64);
    juce::AudioBuffer<float> b(1, 64); b.clear(); juce::MidiBuffer m;
    node.setBypassed(true); node.processBlock(b, m);
    node.setBypassed(false); node.processBlock(b, m);
    CHECK(fake->resets == 0);
}

namespace
{
// Holds one block of audio, and runs a hook while it is prepared or processes, as a plugin with a message loop would.
struct Holding : Fake
{
    std::function<void()> onPrepare, onProcess;
    float held = 0.f;
    bool* destroyed = nullptr;
    explicit Holding(bool stereo = false) : Fake(stereo) {}
    ~Holding() override { if (destroyed != nullptr) *destroyed = true; }
    void prepareToPlay(double sr, int n) override { Fake::prepareToPlay(sr, n); held = 0.f; if (auto h = std::exchange(onPrepare, nullptr)) h(); }
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        if (auto h = std::exchange(onProcess, nullptr)) h();
        const float next = b.getSample(0, 0);
        b.clear();
        for (int c = 0; c < getMainBusNumOutputChannels(); ++c) b.setSample(c, 0, held);
        held = next;
    }
};
// Twice the input, `delay` samples late.
struct Late : Holding
{
    explicit Late(int delay) : line((size_t) delay) {}
    void prepareToPlay(double sr, int n) override { std::fill(line.begin(), line.end(), 0.f); at = 0; Holding::prepareToPlay(sr, n); setLatencySamples((int) line.size()); }
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override
    {
        Fake::processBlock(b, m);
        if (line.empty()) return;
        for (int i = 0; i < b.getNumSamples(); ++i) { std::swap(b.getWritePointer(0)[i], line[at]); at = (at + 1) % line.size(); }
    }
    std::vector<float> line;
    size_t at = 0;
};
}

TEST_CASE("PluginNode: enabling a bypassed plugin plays nothing it heard before", "[plugin][node]")
{
    Host h;
    auto n = h.make(); // AUDelay: 1 s of echo
    firstParam(*n)->setValueNotifyingHost(0.5f);
    n->prepareToPlay(kSr, kBlock);
    for (int k = 0; k < 400; ++k) { auto x = sine(kBlock); run(*n, x); }
    n->setBypassed(true);
    std::vector<float> x(kBlock, 0.f); run(*n, x);
    n->setBypassed(false);
    float peak = 0.f;
    for (int k = 0; k < 3000; ++k) { x.assign(kBlock, 0.f); run(*n, x); for (float v : x) peak = std::max(peak, std::abs(v)); }
    CHECK(peak == 0.f);
    CHECK(firstParam(*n)->getValue() == Catch::Approx(0.5f)); // settings survive the restart
}

TEST_CASE("PluginNode: enabling after a bypass makes no step", "[plugin][node]")
{
    for (int latency : { 0, 337 })
        for (bool audioDuringRestart : { false, true })
        {
            auto owned = std::make_unique<Late>(latency); auto& p = *owned;
            auto c = chainOf(std::make_unique<PluginNode>(std::move(owned), fakeDesc()));
            c->prepare(kSr, kBlock);
            Tone t { *c };
            t.run(4800);
            const float steady = steepest(t.out, 2400);
            const auto from = t.out.size();
            INFO("latency " << latency << ", audio during the restart: " << audioDuringRestart);
            for (int k = 0; k < 20; ++k)
            {
                c->node(0)->setBypassed(true); t.run(4801);
                const auto enabled = t.out.size();
                if (audioDuringRestart) p.onPrepare = [&] { t.run(10 * kBlock); };
                c->node(0)->setBypassed(false); t.run(4801);
                const auto quiet = (std::ptrdiff_t) (enabled + (size_t) latency + (audioDuringRestart ? 10 * kBlock : 0));
                CHECK(std::equal(t.in.begin() + (std::ptrdiff_t) enabled, t.in.begin() + quiet, t.out.begin() + (std::ptrdiff_t) enabled));
                CHECK(t.out.back() == 2.f * t.in[t.in.size() - 1 - (size_t) latency]);
            }
            CHECK(p.prepares == 21);
            CHECK(steepest(t.out, from) <= 1.3f * steady);
        }
}

TEST_CASE("PluginNode: a plugin that is still heard is not restarted when it is enabled again", "[plugin][node]")
{
    auto owned = std::make_unique<Late>(337); auto& p = *owned;
    auto c = chainOf(std::make_unique<PluginNode>(std::move(owned), fakeDesc()));
    auto& n = *c->node(0);
    c->prepare(kSr, kBlock);
    Tone t { *c };
    t.run(4800);
    const float steady = steepest(t.out, 2400);
    for (int gap : { 0, 1, 64, 200 }) // samples; the crossfade takes 240
    {
        n.setBypassed(true); t.run(gap);
        n.setBypassed(false); t.run(4801);
        INFO("off for " << gap << " samples");
        CHECK(p.prepares == 1);
        CHECK(steepest(t.out, 4800) <= 1.05f * steady);
    }
    n.setBypassed(true); t.run(256 + kBlock); // one block without it
    n.setBypassed(false);
    CHECK(p.prepares == 2);
}

TEST_CASE("PluginNode: a plugin restarts when it is enabled after a bypass, and only then", "[plugin][node]")
{
    auto owned = std::make_unique<Holding>(); auto& p = *owned;
    PluginNode n(std::move(owned), fakeDesc());
    n.setBypassed(true); n.setBypassed(false);
    CHECK(p.prepares == 0); // not prepared yet: the chain does that
    n.prepareToPlay(kSr, kBlock);
    std::vector<float> x(kBlock, 0.25f); run(n, x);
    n.setBypassed(false);
    n.setBypassed(true);
    CHECK(p.prepares == 1);

    std::vector<float> during(kBlock, 0.5f);
    p.onPrepare = [&] { run(n, during); }; // the audio thread comes by during the restart
    n.setBypassed(false);
    CHECK(p.prepares == 2);
    CHECK(during == std::vector<float>(kBlock, 0.5f));
    CHECK(p.getSampleRate() == kSr);
    CHECK(n.getLatencySamples() == 37);
    x.assign(kBlock, 0.f); run(n, x);
    CHECK(x == std::vector<float>(kBlock, 0.f));

    n.setBypassed(true);
    p.onPrepare = [&] { n.setBypassed(true); }; // clicked again while the plugin runs a message loop
    n.setBypassed(false);
    CHECK(n.isBypassed());
}

TEST_CASE("PluginNode: enabling does not wait for or restart a plugin that is still processing", "[plugin][node]")
{
    auto owned = std::make_unique<Holding>(); auto& p = *owned;
    PluginNode n(std::move(owned), fakeDesc());
    n.prepareToPlay(kSr, kBlock);
    p.onProcess = [&] { n.setBypassed(true); n.setBypassed(false); };
    std::vector<float> x(kBlock, 0.25f); run(n, x);
    CHECK(p.prepares == 1);
    CHECK_FALSE(n.isBypassed());
}

TEST_CASE("PluginNode: a device start during the restart wins", "[plugin][node][reentrant]")
{
    auto owned = std::make_unique<Holding>(true); auto& p = *owned; // stereo: goes through the scratch buffer
    PluginNode n(std::move(owned), fakeDesc());
    n.prepareToPlay(kSr, kBlock);
    n.setBypassed(true);
    p.onPrepare = [&] { n.prepareToPlay(2 * kSr, 4 * kBlock); };
    n.setBypassed(false);
    CHECK(p.getSampleRate() == 2 * kSr);
    CHECK(p.getBlockSize() == 4 * kBlock);
    CHECK(p.prepares == 4); // start, restart, device start, and the restart again with the new values
    std::vector<float> x(4 * kBlock, 0.25f); run(n, x); // ASan: the scratch buffer fits the new block size
}

TEST_CASE("PluginNode: enabling does not restart a plugin that is being prepared", "[plugin][node][reentrant]")
{
    auto owned = std::make_unique<Holding>(); auto& p = *owned;
    PluginNode n(std::move(owned), fakeDesc());
    n.prepareToPlay(kSr, kBlock);
    n.setBypassed(true);
    p.onPrepare = [&] { n.setBypassed(false); }; // clicked while a device start runs a message loop in the plugin
    n.prepareToPlay(kSr, kBlock);
    CHECK(p.prepares == 2);
    CHECK_FALSE(n.isBypassed());
}

TEST_CASE("ChainController: a plugin removed while it restarts stays alive until the restart ends", "[plugin][controller][reentrant]")
{
    bool destroyed = false, during = true; // outlives the rig, whose plugins write to it when destroyed
    Rig rig; NodeRegistry r;
    Holding* p = nullptr;
    const auto type = "plugin:" + fakeDesc().createIdentifierString();
    r.registerNode(type, "Holding", [&] { auto o = std::make_unique<Holding>(); p = o.get(); return std::make_unique<PluginNode>(std::move(o), fakeDesc()); });
    ChainController c(rig.e, r);
    const auto id = c.insert(0, type);
    c.setBypassed(id, true);
    rig.blocks(10); // the crossfade ends: from now on the plugin misses audio
    p->destroyed = &destroyed;
    p->onPrepare = [&] { c.remove(id); rig.e.collectGarbage(); during = destroyed; };
    CHECK(c.setBypassed(id, false));
    CHECK_FALSE(during);
    CHECK(c.size() == 0);
}
