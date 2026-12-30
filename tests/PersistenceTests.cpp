#include <chrono>
#include <utility>
#include <sys/stat.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "ChainHarness.h"
#include "FakePlugin.h"
#include "FileSizeLimit.h"
#include "engine/ChainController.h"
#include "engine/PluginNode.h"
#include "engine/PlaceholderNode.h"
#include "nodes/BuiltInNodes.h"
#include "persistence/AutoSaver.h"
#include "persistence/ChainSerializer.h"
#include "persistence/PresetStore.h"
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
    static void setParam(NodeBase* n, const juce::String& id, float real)
    {
        auto* p = n->apvts.getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(real));
    }
    static float param(NodeBase* n, const juce::String& id) { return n->apvts.getRawParameterValue(id)->load(); }
};

struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::String::fromUTF8("micchain_t14_\xc3\xa9\xd0\x96_") + juce::Uuid().toString()); // non-ASCII on purpose
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
};

juce::ValueTree sample(const juce::String& marker = "x")
{
    juce::ValueTree t("MicChain");
    t.setProperty("version", 1, nullptr);
    t.setProperty("marker", marker, nullptr);
    return t;
}
}

// ---------------- ChainController::loadEntries ----------------
TEST_CASE("loadEntries: loads typeIds/bypass/state in one rebuild (one notify), skips unknown ids")
{
    Fix f;
    f.c.loadDefault();
    Listener l; f.c.addChangeListener(&l);
    f.c.sendSynchronousChangeMessage(); l.n = 0;

    std::vector<ChainController::EntrySpec> specs(3);
    specs[0].typeId = "limiter";
    specs[1].typeId = "nope";
    specs[2].typeId = "gain"; specs[2].bypassed = true;
    CHECK(f.c.loadEntries(specs) == 2);
    CHECK(l.n == 1);
    CHECK(f.ids() == std::vector<juce::String> { "limiter", "gain" });
    CHECK(f.c.liveNode(f.c.entryId(1))->isBypassed());
    CHECK_FALSE(f.c.liveNode(f.c.entryId(0))->isBypassed());
    f.c.removeChangeListener(&l);
}

// ---------------- ChainSerializer ----------------
TEST_CASE("serializer: round-trip keeps order, params and bypass")
{
    Fix a;
    a.c.loadDefault();
    Fix::setParam(a.c.liveNode(a.c.entryId(0)), "gain", 6.f);              // gain
    Fix::setParam(a.c.liveNode(a.c.entryId(1)), "threshold", -40.f);       // gate
    Fix::setParam(a.c.liveNode(a.c.entryId(4)), "ceiling", -3.f);          // limiter
    a.c.setBypassed(a.c.entryId(3), true);                                 // compressor
    a.c.move(a.c.entryId(4), 0);                                           // limiter first

    const auto tree = toValueTree(a.c);
    Fix b;
    juce::StringArray warnings;
    REQUIRE(restore(b.c, tree, warnings));
    CHECK(warnings.isEmpty());
    REQUIRE(b.ids() == a.ids());
    for (int i = 0; i < a.c.size(); ++i)
    {
        auto* na = a.c.liveNode(a.c.entryId(i));
        auto* nb = b.c.liveNode(b.c.entryId(i));
        CHECK(nb->isBypassed() == na->isBypassed());
        for (auto* p : na->getParameters())
            if (auto* pp = dynamic_cast<juce::AudioProcessorParameterWithID*>(p))
                CHECK(Fix::param(nb, pp->paramID) == Catch::Approx(Fix::param(na, pp->paramID)));
    }
    CHECK(Fix::param(b.c.liveNode(b.c.entryId(1)), "gain") == Catch::Approx(6.f));
    CHECK(Fix::param(b.c.liveNode(b.c.entryId(0)), "ceiling") == Catch::Approx(-3.f));
    CHECK(b.c.liveNode(b.c.entryId(4))->isBypassed());
}

TEST_CASE("serializer: de-esser params and bypass round-trip")
{
    Fix a;
    a.c.insert(0, "deesser");
    REQUIRE(a.c.size() == 1);
    auto* n = a.c.liveNode(a.c.entryId(0));
    Fix::setParam(n, "frequency", 7000.f);
    Fix::setParam(n, "threshold", -25.f);
    Fix::setParam(n, "range", 10.f);
    a.c.setBypassed(a.c.entryId(0), true);
    Fix b;
    juce::StringArray warnings;
    REQUIRE(restore(b.c, toValueTree(a.c), warnings));
    CHECK(warnings.isEmpty());
    REQUIRE(b.ids() == a.ids());
    auto* m = b.c.liveNode(b.c.entryId(0));
    CHECK(Fix::param(m, "frequency") == Catch::Approx(7000.f));
    CHECK(Fix::param(m, "threshold") == Catch::Approx(-25.f));
    CHECK(Fix::param(m, "range") == Catch::Approx(10.f));
    CHECK(m->isBypassed());
}

TEST_CASE("serializer: pitch shift params and bypass round-trip")
{
    Fix a;
    a.c.insert(0, "pitch");
    REQUIRE(a.c.size() == 1);
    auto* n = a.c.liveNode(a.c.entryId(0));
    Fix::setParam(n, "pitch", -2.f);
    Fix::setParam(n, "formant", -1.f);
    a.c.setBypassed(a.c.entryId(0), true);
    Fix b;
    juce::StringArray warnings;
    REQUIRE(restore(b.c, toValueTree(a.c), warnings));
    CHECK(warnings.isEmpty());
    REQUIRE(b.ids() == a.ids());
    auto* m = b.c.liveNode(b.c.entryId(0));
    CHECK(Fix::param(m, "pitch") == Catch::Approx(-2.f));
    CHECK(Fix::param(m, "formant") == Catch::Approx(-1.f));
    CHECK(m->isBypassed());
}

TEST_CASE("serializer: tree layout (root MicChain v1, Chain > Node typeId/bypassed) and readable XML")
{
    Fix a;
    a.c.loadDefault();
    a.c.setBypassed(a.c.entryId(2), true);
    const auto tree = toValueTree(a.c);
    REQUIRE(tree.hasType("MicChain"));
    CHECK((int) tree["version"] == 1);
    auto chain = tree.getChildWithName("Chain");
    REQUIRE(chain.isValid());
    REQUIRE(chain.getNumChildren() == 5);
    CHECK(chain.getChild(0).hasType("Node"));
    CHECK(chain.getChild(0)["typeId"].toString() == "gain");
    CHECK((bool) chain.getChild(2)["bypassed"]);
    CHECK_FALSE((bool) chain.getChild(0)["bypassed"]);
    const auto xml = tree.toXmlString();
    CHECK(xml.contains("typeId=\"gate\""));
    CHECK(xml.contains("\"gain\""));       // gain node's param id appears as plain text
    CHECK(xml.contains("threshold"));      // gate param id
    CHECK(xml.contains("ceiling"));        // limiter param id
}

TEST_CASE("serializer: unknown typeId is skipped with a warning, the rest loads")
{
    Fix a;
    a.c.loadDefault();
    auto tree = toValueTree(a.c);
    juce::ValueTree bogus("Node");
    bogus.setProperty("typeId", "vst3:Whatever", nullptr);
    bogus.setProperty("bypassed", false, nullptr);
    tree.getChildWithName("Chain").addChild(bogus, 2, nullptr);

    Fix b;
    juce::StringArray w;
    REQUIRE(restore(b.c, tree, w));
    CHECK(w.size() == 1);
    CHECK(w[0].contains("vst3:Whatever"));
    CHECK(b.ids() == a.ids());
}

TEST_CASE("serializer: restore replaces existing chain and notifies exactly once")
{
    Fix a; a.c.loadDefault();
    const auto tree = toValueTree(a.c);
    Fix b;
    b.c.insert(0, "limiter");
    Listener l; b.c.addChangeListener(&l);
    b.c.sendSynchronousChangeMessage(); l.n = 0;
    juce::StringArray w;
    REQUIRE(restore(b.c, tree, w));
    CHECK(l.n == 1);
    CHECK(b.ids() == a.ids());
    b.c.removeChangeListener(&l);
}

TEST_CASE("serializer: invalid or wrong-root tree returns false and leaves the chain untouched")
{
    Fix b; b.c.loadDefault();
    juce::StringArray w;
    CHECK_FALSE(restore(b.c, juce::ValueTree(), w));
    CHECK_FALSE(restore(b.c, juce::ValueTree("Other"), w));
    CHECK(b.c.size() == 5);
}

TEST_CASE("serializer: inputDeviceUid on the root survives (restore ignores it, tree keeps it)")
{
    Fix a; a.c.loadDefault();
    auto tree = toValueTree(a.c);
    CHECK_FALSE(tree.hasProperty("inputDeviceUid"));
    tree.setProperty("inputDeviceUid", "AppleUSBAudio:123", nullptr);
    Fix b; juce::StringArray w;
    CHECK(restore(b.c, tree, w));
    CHECK(tree["inputDeviceUid"].toString() == "AppleUSBAudio:123");
}

// ---------------- PresetStore ----------------
TEST_CASE("store: paths")
{
    TempDir t; PresetStore s(t.dir);
    CHECK(s.currentFile() == t.dir.getChildFile("current.xml"));
    CHECK(s.presetsDir() == t.dir.getChildFile("presets"));
    CHECK(PresetStore::defaultBaseDir() == juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Application Support/MicChain"));
}

TEST_CASE("migrateLegacyDir: moves legacy incl. presets/ when target missing")
{
    TempDir t; auto legacy = t.dir.getChildFile("MicChain"), target = t.dir.getChildFile("Application Support/MicChain");
    legacy.getChildFile("presets").createDirectory();
    legacy.getChildFile("current.xml").replaceWithText("<a/>");
    legacy.getChildFile("presets/p.xml").replaceWithText("<p/>");
    CHECK(PresetStore::migrateLegacyDir(legacy, target));
    CHECK_FALSE(legacy.exists());
    CHECK(target.getChildFile("current.xml").loadFileAsString() == "<a/>");
    CHECK(target.getChildFile("presets/p.xml").loadFileAsString() == "<p/>");
}

TEST_CASE("migrateLegacyDir: moves into an existing empty target")
{
    TempDir t; auto legacy = t.dir.getChildFile("L"), target = t.dir.getChildFile("T");
    legacy.createDirectory(); legacy.getChildFile("x.xml").replaceWithText("<x/>"); target.createDirectory();
    CHECK(PresetStore::migrateLegacyDir(legacy, target));
    CHECK(target.getChildFile("x.xml").existsAsFile());
}

TEST_CASE("migrateLegacyDir: no-op when target has data; legacy intact")
{
    TempDir t; auto legacy = t.dir.getChildFile("L"), target = t.dir.getChildFile("T");
    legacy.createDirectory(); legacy.getChildFile("x.xml").replaceWithText("<old/>");
    target.createDirectory(); target.getChildFile("x.xml").replaceWithText("<new/>");
    CHECK_FALSE(PresetStore::migrateLegacyDir(legacy, target));
    CHECK(legacy.getChildFile("x.xml").loadFileAsString() == "<old/>");
    CHECK(target.getChildFile("x.xml").loadFileAsString() == "<new/>");
}

TEST_CASE("migrateLegacyDir: no-op when legacy missing")
{
    TempDir t; auto target = t.dir.getChildFile("T");
    CHECK_FALSE(PresetStore::migrateLegacyDir(t.dir.getChildFile("L"), target));
    CHECK_FALSE(target.exists());
}

TEST_CASE("store: current save/load round-trip creates missing dirs; file is XML")
{
    TempDir t; PresetStore s(t.dir.getChildFile("deep/er"));
    CHECK_FALSE(s.loadCurrent().isValid());
    REQUIRE(s.saveCurrent(sample("a")));
    CHECK(s.currentFile().existsAsFile());
    CHECK(s.currentFile().loadFileAsString().contains("<MicChain"));
    CHECK(s.loadCurrent()["marker"].toString() == "a");
}

TEST_CASE("store: presets save/load/list sorted/delete")
{
    TempDir t; PresetStore s(t.dir);
    CHECK(s.presetNames().isEmpty());
    REQUIRE(s.savePreset("Zoom", sample("z")));
    REQUIRE(s.savePreset("Alpha", sample("a")));
    REQUIRE(s.savePreset("Mid", sample("m")));
    CHECK(s.presetNames() == juce::StringArray { "Alpha", "Mid", "Zoom" });
    CHECK(s.presetsDir().getChildFile("Alpha.xml").existsAsFile());
    CHECK(s.loadPreset("Mid")["marker"].toString() == "m");
    CHECK(s.deletePreset("Mid"));
    CHECK_FALSE(s.deletePreset("Mid"));
    CHECK(s.presetNames() == juce::StringArray { "Alpha", "Zoom" });
    CHECK_FALSE(s.loadPreset("Mid").isValid());
    s.savePreset("Alpha", sample("a2")); // overwrite
    CHECK(s.loadPreset("Alpha")["marker"].toString() == "a2");
}

TEST_CASE("store: illegal names are rejected and never write outside presetsDir")
{
    TempDir t; PresetStore s(t.dir.getChildFile("base"));
    for (auto bad : { "", "   ", "../x", "..", ".", ".hidden" })
    {
        CAPTURE(bad);
        CHECK_FALSE(s.savePreset(bad, sample()));
        CHECK_FALSE(s.loadPreset(bad).isValid());
        CHECK_FALSE(s.deletePreset(bad));
    }
    CHECK_FALSE(t.dir.getChildFile("base/x.xml").existsAsFile());
    CHECK_FALSE(t.dir.getChildFile("x.xml").existsAsFile());
    CHECK(s.presetNames().isEmpty());
    REQUIRE(s.savePreset("a/b", sample())); // '/' is replaced, so it stays inside presetsDir
    CHECK(s.presetsDir().getChildFile("a_b.xml").existsAsFile());
}

TEST_CASE("store: awkward-but-legal names are sanitized to a loadable file")
{
    TempDir t; PresetStore s(t.dir);
    REQUIRE(s.savePreset("My: preset?*", sample("q")));
    REQUIRE(s.presetNames().size() == 1);
    CHECK(s.loadPreset("My: preset?*")["marker"].toString() == "q");
    for (auto& f : t.dir.findChildFiles(juce::File::findFilesAndDirectories, true))
        CHECK(f.getFileName().containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ._-"));
}

TEST_CASE("store: sanitize keeps Unicode, is deterministic, rejects leading dot / too long")
{
    CHECK(PresetStore::sanitizeName(juce::CharPointer_UTF8("  Café Микрофон 声  ")) == juce::CharPointer_UTF8("Café Микрофон 声"));
    CHECK(PresetStore::sanitizeName("a?b") == "a_b");
    CHECK(PresetStore::sanitizeName("a*b") == "a_b");
    CHECK(PresetStore::sanitizeName("a?b") == PresetStore::sanitizeName("a?b"));
    CHECK(PresetStore::sanitizeName("x\"<>|\\:y") == "x______y");
    CHECK(PresetStore::sanitizeName(".hidden").isEmpty());
    CHECK(PresetStore::sanitizeName("~root").isEmpty()); // juce::File would take it for a home folder
    CHECK(PresetStore::sanitizeName("a~b") == "a~b");
    CHECK(PresetStore::sanitizeName(juce::String::repeatedString("a", 201)).isEmpty());
    CHECK(PresetStore::sanitizeName(juce::String::repeatedString("a", 200)).isNotEmpty());
    CHECK(PresetStore::sanitizeName(juce::String::repeatedString(juce::CharPointer_UTF8("声"), 70)).isEmpty()); // 210 bytes
}

TEST_CASE("store: Unicode names round-trip; colliding names overwrite; temp files are not listed")
{
    TempDir t; PresetStore s(t.dir);
    const juce::String u = juce::CharPointer_UTF8("Café 声");
    REQUIRE(s.savePreset(u, sample("u")));
    CHECK(s.loadPreset(u)["marker"].toString() == "u");
    CHECK(s.presetNames() == juce::StringArray { u });
    REQUIRE(s.savePreset("a?b", sample("1")));
    REQUIRE(s.savePreset("a*b", sample("2")));
    CHECK(s.presetNames().size() == 2);
    CHECK(s.loadPreset("a?b")["marker"].toString() == "2");
    s.presetsDir().getChildFile("zzz.xml.tmp").replaceWithText("x");
    CHECK(s.presetNames().size() == 2);
}

TEST_CASE("store: backupCurrent copies current.xml to current.bad-*.xml")
{
    TempDir t; PresetStore s(t.dir);
    REQUIRE(s.saveCurrent(sample("keep")));
    REQUIRE(s.backupCurrent());
    CHECK(s.loadCurrent()["marker"].toString() == "keep"); // the original stays until a save replaces it
    auto bad = t.dir.findChildFiles(juce::File::findFiles, false, "current.bad-*.xml");
    REQUIRE(bad.size() == 1);
    CHECK(bad[0].loadFileAsString().contains("keep"));
    s.currentFile().deleteFile();
    CHECK(s.backupCurrent()); // nothing to keep, so saving is not blocked
    CHECK(s.saveCurrent(sample("new")));
}

TEST_CASE("serializer: missing node state warns and loads defaults")
{
    Fix a; a.c.loadDefault();
    auto tree = toValueTree(a.c);
    auto node = tree.getChildWithName("Chain").getChild(0);
    node.removeChild(0, nullptr);
    Fix b; juce::StringArray w;
    REQUIRE(restore(b.c, tree, w));
    CHECK(w.size() == 1);
    CHECK(b.c.size() == 5);
}

TEST_CASE("store: corrupt file yields an invalid tree, no crash")
{
    TempDir t; PresetStore s(t.dir);
    s.currentFile().getParentDirectory().createDirectory();
    s.currentFile().replaceWithText("<MicChain version=\"1\"><Chain>   <not closed");
    CHECK_FALSE(s.loadCurrent().isValid());
    s.presetsDir().createDirectory();
    s.presetsDir().getChildFile("bad.xml").replaceWithText("garbage \x01\x02");
    CHECK_FALSE(s.loadPreset("bad").isValid());
}

TEST_CASE("store: atomic write leaves no temp files and replaces content")
{
    TempDir t; PresetStore s(t.dir);
    REQUIRE(s.saveCurrent(sample("1")));
    REQUIRE(s.saveCurrent(sample("2")));
    REQUIRE(s.savePreset("p", sample("1")));
    REQUIRE(s.savePreset("p", sample("2")));
    CHECK(s.loadCurrent()["marker"].toString() == "2");
    CHECK(t.dir.findChildFiles(juce::File::findFiles, false).size() == 1);   // only current.xml
    CHECK(s.presetsDir().findChildFiles(juce::File::findFiles, false).size() == 1); // only p.xml
}

// ---------------- AutoSaver ----------------
namespace
{
struct AsFix
{
    Fix f; TempDir t; PresetStore store { t.dir };
    AsFix() { f.c.loadDefault(); }
};
}

TEST_CASE("autosaver: nothing changed -> never saves")
{
    AsFix a; AutoSaver s(a.f.c, a.store, 1000);
    s.tick(0); s.tick(5000); s.tick(10000);
    CHECK_FALSE(a.store.currentFile().existsAsFile());
}

TEST_CASE("autosaver: saves only after the debounce has elapsed since the change, then not again")
{
    AsFix a; AutoSaver s(a.f.c, a.store, 1000);
    s.tick(0);
    a.f.c.remove(a.f.c.entryId(0));              // structural change
    s.tick(100);
    s.tick(1099);
    CHECK_FALSE(a.store.currentFile().existsAsFile());
    s.tick(1100);
    REQUIRE(a.store.currentFile().existsAsFile());
    CHECK(a.store.loadCurrent().getChildWithName("Chain").getNumChildren() == 4);
    a.store.currentFile().deleteFile();
    s.tick(5000);
    CHECK_FALSE(a.store.currentFile().existsAsFile()); // unchanged -> no re-save
}

TEST_CASE("autosaver: continued changes restart the debounce")
{
    AsFix a; AutoSaver s(a.f.c, a.store, 1000);
    s.tick(0);
    a.f.c.remove(a.f.c.entryId(0)); s.tick(100);
    a.f.c.remove(a.f.c.entryId(0)); s.tick(900);
    s.tick(1200);                                   // only 300 ms stable
    CHECK_FALSE(a.store.currentFile().existsAsFile());
    s.tick(1900);
    REQUIRE(a.store.currentFile().existsAsFile());
    CHECK(a.store.loadCurrent().getChildWithName("Chain").getNumChildren() == 3);
}

namespace
{
// Permissions are restored even when a REQUIRE throws, so TempDir can always be deleted.
struct Mode
{
    juce::File f;
    Mode(juce::File file, mode_t m) : f(std::move(file)) { ::chmod(f.getFullPathName().toRawUTF8(), m); }
    ~Mode() { ::chmod(f.getFullPathName().toRawUTF8(), 0700); }
};
}

namespace
{
// A plugin whose state differs on every read, so the chain never looks unchanged.
struct Restless : Fake
{
    int reads = 0;
    void getStateInformation(juce::MemoryBlock& b) override { ++reads; b.append(&reads, sizeof(reads)); }
};

void addRestless(Fix& f, AutoSaver& s) // inserted after the AutoSaver took its baseline
{
    f.r.registerNode("restless", "Restless", [] { return std::make_unique<PluginNode>(std::make_unique<Restless>(), desc("Restless", "Test")); });
    f.c.insert(0, "restless");
    s.tick(0);
}
}

TEST_CASE("autosaver: a state that never settles is saved every 30 s")
{
    Fix f; TempDir t; PresetStore store(t.dir); AutoSaver s(f.c, store, 1000);
    f.c.insert(0, "limiter");
    addRestless(f, s);
    std::vector<int> times;
    for (int now = 250; now <= 95000; now += 250)
    {
        s.tick(now);
        if (!store.currentFile().existsAsFile()) continue;
        times.push_back(now);
        CHECK(store.loadCurrent().getChildWithName("Chain").getNumChildren() == 2);
        store.currentFile().deleteFile();
    }
    CHECK(times == std::vector<int> { 30000, 60250, 90500 });
}

TEST_CASE("autosaver: a failed save of a state that never settles is reported until a save works")
{
    Fix f; TempDir t; PresetStore store(t.dir); AutoSaver s(f.c, store, 1000);
    addRestless(f, s);
    int now = 250;
    {
        Mode readOnly(t.dir, 0500);
        for (; now < 30000; now += 250) s.tick(now);
        CHECK(s.problem().isEmpty());
        for (; now < 60250; now += 250) { s.tick(now); REQUIRE(s.problem().isNotEmpty()); }
    }
    s.tick(now);
    CHECK(s.problem().isEmpty());
    CHECK(store.currentFile().existsAsFile());
}

TEST_CASE("autosaver: the 30 s limit counts from the first unsaved change, not from the last save")
{
    AsFix a; AutoSaver s(a.f.c, a.store, 1000);
    a.f.c.remove(a.f.c.entryId(0)); s.tick(0); s.tick(1000);
    REQUIRE(a.store.currentFile().deleteFile());
    a.f.c.remove(a.f.c.entryId(0)); s.tick(100000); s.tick(100250);
    CHECK_FALSE(a.store.currentFile().existsAsFile());
    s.tick(101000);
    CHECK(a.store.currentFile().existsAsFile());
}

TEST_CASE("autosaver: a parameter-only change is saved")
{
    AsFix a; AutoSaver s(a.f.c, a.store, 1000);
    s.tick(0);
    Fix::setParam(a.f.c.liveNode(a.f.c.entryId(0)), "gain", 9.f);
    s.tick(10); s.tick(1010);
    REQUIRE(a.store.currentFile().existsAsFile());
    CHECK(a.store.currentFile().loadFileAsString().contains("9"));
    Fix b; juce::StringArray w;
    REQUIRE(restore(b.c, a.store.loadCurrent(), w));
    CHECK(Fix::param(b.c.liveNode(b.c.entryId(0)), "gain") == Catch::Approx(9.f));
}

TEST_CASE("autosaver: a bypass-only change is saved")
{
    AsFix a; AutoSaver s(a.f.c, a.store, 500);
    s.tick(0);
    a.f.c.setBypassed(a.f.c.entryId(1), true);
    s.tick(10); s.tick(510);
    REQUIRE(a.store.currentFile().existsAsFile());
    CHECK((bool) a.store.loadCurrent().getChildWithName("Chain").getChild(1)["bypassed"]);
}

TEST_CASE("autosaver: inputDeviceUid is written to the saved root")
{
    AsFix a; AutoSaver s(a.f.c, a.store, 1000);
    s.tick(0);
    s.setInputDeviceUid("UID-42");
    s.tick(10); s.tick(1010);
    REQUIRE(a.store.currentFile().existsAsFile());
    CHECK(a.store.loadCurrent()["inputDeviceUid"].toString() == "UID-42");
    // later chain change keeps the uid
    a.f.c.remove(a.f.c.entryId(0));
    s.tick(2000); s.tick(3000);
    CHECK(a.store.loadCurrent()["inputDeviceUid"].toString() == "UID-42");
    CHECK(a.store.loadCurrent().getChildWithName("Chain").getNumChildren() == 4);
}

TEST_CASE("autosaver: monitorDeviceUid and monitorGainDb are written to the root and round-trip")
{
    AsFix a;
    {
        AutoSaver s(a.f.c, a.store, 1000);
        s.tick(0);
        s.setMonitorDeviceUid("HP-1");
        s.setMonitorGainDb(-12.5f);
        s.tick(10); s.tick(1010);
        REQUIRE(a.store.currentFile().existsAsFile());
        auto t = a.store.loadCurrent();
        CHECK(t["monitorDeviceUid"].toString() == "HP-1");
        CHECK((float) t["monitorGainDb"] == Catch::Approx(-12.5f));
        // later chain change keeps both, and inputDeviceUid coexists
        s.setInputDeviceUid("IN-1");
        a.f.c.remove(a.f.c.entryId(0));
        s.tick(2000); s.tick(3000);
        t = a.store.loadCurrent();
        CHECK(t["monitorDeviceUid"].toString() == "HP-1");
        CHECK((float) t["monitorGainDb"] == Catch::Approx(-12.5f));
        CHECK(t["inputDeviceUid"].toString() == "IN-1");
    }
    // restore still accepts the extra root properties
    Fix b; juce::StringArray w;
    REQUIRE(restore(b.c, a.store.loadCurrent(), w));
}
TEST_CASE("autosaver: sinkDeviceUid and sinkChannel round-trip; legacy saves read as empty/0")
{
    {
        AsFix a; AutoSaver s(a.f.c, a.store, 500);
        s.tick(0); a.f.c.remove(a.f.c.entryId(0)); s.tick(10); s.tick(510);
        const auto t = a.store.loadCurrent();
        CHECK(t["sinkDeviceUid"].toString().isEmpty());
        CHECK((int) t["sinkChannel"] == 0);
    }
    AsFix a; AutoSaver s(a.f.c, a.store, 500);
    s.tick(0); s.setSinkDeviceUid("SINK-1"); s.setSinkChannel(2); s.tick(10); s.tick(510);
    const auto t = a.store.loadCurrent();
    CHECK(t["sinkDeviceUid"].toString() == "SINK-1");
    CHECK((int) t["sinkChannel"] == 2);
}
TEST_CASE("autosaver: a monitor-gain-only change is saved")
{
    AsFix a; AutoSaver s(a.f.c, a.store, 500);
    s.tick(0);
    s.setMonitorGainDb(-6.f);
    s.tick(10); s.tick(510);
    REQUIRE(a.store.currentFile().existsAsFile());
    CHECK((float) a.store.loadCurrent()["monitorGainDb"] == Catch::Approx(-6.f));
}
TEST_CASE("autosaver: no monitor settings -> properties absent")
{
    AsFix a; AutoSaver s(a.f.c, a.store, 500);
    s.tick(0); a.f.c.remove(a.f.c.entryId(0)); s.tick(10); s.tick(510);
    REQUIRE(a.store.currentFile().existsAsFile());
    CHECK_FALSE(a.store.loadCurrent().hasProperty("monitorDeviceUid"));
    CHECK_FALSE(a.store.loadCurrent().hasProperty("monitorGainDb"));
}

TEST_CASE("autosaver: bufferSize is written to the root and round-trips; omitted until set")
{
    {
        AsFix a; AutoSaver s(a.f.c, a.store, 500);
        s.tick(0); s.setMonitorGainDb(-6.f); s.tick(10); s.tick(600);
        REQUIRE(a.store.currentFile().existsAsFile());
        CHECK_FALSE(a.store.loadCurrent().hasProperty("bufferSize"));
    }
    AsFix a;
    {
        AutoSaver s(a.f.c, a.store, 500);
        s.tick(0);
        s.setBufferSize(128);
        s.tick(10); s.tick(600);
        REQUIRE(a.store.currentFile().existsAsFile());
        CHECK((int) a.store.loadCurrent()["bufferSize"] == 128);
        a.f.c.remove(a.f.c.entryId(0)); // later chain change keeps it
        s.tick(1000); s.tick(1600);
        CHECK((int) a.store.loadCurrent()["bufferSize"] == 128);
    }
    Fix b; juce::StringArray w;
    CHECK(restore(b.c, a.store.loadCurrent(), w)); // extra root property is accepted
}

TEST_CASE("autosaver: processingEnabled round-trips; omitted until set")
{
    AsFix a;
    {
        AutoSaver s(a.f.c, a.store, 500);
        s.tick(0); s.setBufferSize(64); s.tick(10); s.tick(600);
        CHECK_FALSE(a.store.loadCurrent().hasProperty("processingEnabled"));
        s.setProcessingEnabled(false); s.tick(700); s.tick(1300);
        CHECK_FALSE((bool) a.store.loadCurrent()["processingEnabled"]);
        s.setProcessingEnabled(true); s.tick(1400); s.tick(2000);
        CHECK((bool) a.store.loadCurrent()["processingEnabled"]);
    }
}

TEST_CASE("autosaver: listenMode round-trips as off/on/auto strings")
{
    AsFix a;
    AutoSaver s(a.f.c, a.store, 500);
    s.tick(0); s.setBufferSize(64); s.tick(10); s.tick(600);
    CHECK_FALSE(a.store.loadCurrent().hasProperty("listenMode"));
    juce::int64 t = 700;
    for (auto [mode, text] : { std::pair { ListenMode::Auto, "auto" }, { ListenMode::Off, "off" }, { ListenMode::On, "on" } })
    {
        s.setListenMode(mode); s.tick(t); s.tick(t + 600); t += 1300;
        auto saved = a.store.loadCurrent();
        CHECK(saved["listenMode"].toString() == text);
        CHECK(listenModeFromSaved(saved) == mode);
    }
}

// ---------------- restoreCurrent (launch) ----------------
namespace
{
juce::Array<juce::File> badFiles(const TempDir& t) { return t.dir.findChildFiles(juce::File::findFiles, false, "current.bad-*.xml"); }
juce::ValueTree node(const juce::String& type) { juce::ValueTree n("Node"); n.setProperty("typeId", type, nullptr); n.setProperty("bypassed", false, nullptr); return n; }
juce::ValueTree savedWith(std::initializer_list<const char*> types)
{
    auto t = sample("keep"); juce::ValueTree chain("Chain");
    for (auto* x : types) chain.addChild(node(x), -1, nullptr);
    t.addChild(chain, -1, nullptr);
    return t;
}
using Ids = std::vector<juce::String>;
const Ids defaults { "gain", "gate", "eq", "compressor", "limiter" };
}

TEST_CASE("restoreCurrent: loads the saved chain and leaves current.xml untouched")
{
    Fix a; a.c.insert(0, "limiter"); a.c.insert(1, "gain"); Fix::setParam(a.c.liveNode(a.c.entryId(1)), "gain", -6.f);
    Fix f; TempDir t; PresetStore s(t.dir);
    REQUIRE(s.saveCurrent(toValueTree(a.c)));
    const auto before = s.currentFile().loadFileAsString();
    restoreCurrent(f.c, s, s.loadCurrent());
    AutoSaver as(f.c, s); as.flush();
    CHECK(f.ids() == Ids { "limiter", "gain" });
    CHECK(s.currentFile().loadFileAsString() == before);
    CHECK(badFiles(t).isEmpty());
}

TEST_CASE("restoreCurrent: first launch loads the default chain and writes nothing")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    restoreCurrent(f.c, s, s.loadCurrent());
    AutoSaver as(f.c, s); as.flush();
    CHECK(f.ids() == defaults);
    CHECK(t.dir.getNumberOfChildFiles(juce::File::findFiles) == 0);
}

TEST_CASE("restoreCurrent: a current.xml that cannot be loaded is set aside before the default chain can be saved")
{
    const juce::String content = GENERATE("<MicChain version=\"1\"><Chain> precious",
                                          "<MicChain version=\"2\"><Chain><Node typeId=\"precious\"/></Chain></MicChain>");
    Fix f; TempDir t; PresetStore s(t.dir);
    s.currentFile().replaceWithText(content);
    restoreCurrent(f.c, s, s.loadCurrent());
    AutoSaver as(f.c, s); f.c.remove(f.c.entryId(0)); as.flush();
    REQUIRE(badFiles(t).size() == 1);
    CHECK(badFiles(t)[0].loadFileAsString() == content);
}

TEST_CASE("restoreCurrent: unknown nodes are kept in a backup; settings and known nodes stay in current.xml")
{
    const bool allUnknown = GENERATE(false, true);
    Fix f; TempDir t; PresetStore s(t.dir);
    REQUIRE(s.saveCurrent(allUnknown ? savedWith({ "future" }) : savedWith({ "gate", "future" })));
    const auto original = s.currentFile().loadFileAsString();
    restoreCurrent(f.c, s, s.loadCurrent());
    CHECK(f.ids() == (allUnknown ? defaults : Ids { "gate" }));
    REQUIRE(badFiles(t).size() == 1);
    CHECK(badFiles(t)[0].loadFileAsString() == original);
    CHECK(s.currentFile().loadFileAsString() == original);
    Fix again; restoreCurrent(again.c, s, s.loadCurrent());
    CHECK(again.ids() == f.ids());
    CHECK(badFiles(t).size() == 1);
}

TEST_CASE("restoreCurrent: tells what was not loaded, but not a first launch or a replaced value")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    auto launch = [&](const juce::String& content) { s.currentFile().replaceWithText(content); return restoreCurrent(f.c, s, s.loadCurrent()); };
    CHECK(restoreCurrent(f.c, s, s.loadCurrent()).isEmpty()); // first launch
    CHECK(launch(savedWith({}).toXmlString()).isEmpty());     // an empty chain is no problem
    CHECK(launch(savedWith({ "gate" }).toXmlString()).isEmpty()); // no saved state: defaults
    const auto damagedText = launch("<MicChain version=\"1\"><Chain> x");
    CHECK(damagedText.contains("could not be opened"));
    CHECK(damagedText.contains("default chain"));
    CHECK(damagedText.contains(t.dir.getFullPathName()));
    const auto partial = launch(savedWith({ "gate", "future", "future" }).toXmlString());
    CHECK(partial.contains("left out: \"future\"."));
    CHECK_FALSE(partial.contains("default chain"));
    CHECK(launch(savedWith({ "future" }).toXmlString()).contains("default chain"));
    const auto text = launch(savedWith({ "future2" }).toXmlString()); // names the copy of this file, not of an earlier one
    juce::Array<juce::File> named;
    for (auto& bad : badFiles(t)) if (text.contains(bad.getFullPathName())) named.add(bad);
    REQUIRE(named.size() == 1);
    CHECK(named[0].hasIdenticalContentTo(s.currentFile()));
    CHECK(launch(s.currentFile().loadFileAsString()).contains(named[0].getFullPathName())); // the existing copy, when launched again
    {
        Mode readOnly(t.dir, 0500); // the copy cannot be made
        Fix g; const auto before = badFiles(t).size();
        juce::FileOutputStream out(s.currentFile()); // rewrite in place
        REQUIRE(out.openedOk());
        out.setPosition(0); out.truncate(); out << savedWith({ "future3" }).toXmlString(); out.flush();
        const auto notKept = restoreCurrent(g.c, s, s.loadCurrent());
        CHECK(notKept.contains("\"future3\""));
        CHECK_FALSE(notKept.contains("is kept"));
        CHECK(badFiles(t).size() == before);
    }
    Mode locked(s.currentFile(), 0000);
    CHECK(restoreCurrent(f.c, s, s.loadCurrent()).isEmpty()); // the lasting warning in the window tells it
}

TEST_CASE("unknownNodes: ids from a file are made safe to show")
{
    Fix f;
    auto listed = [&](std::initializer_list<juce::String> ids)
    {
        juce::ValueTree t("MicChain"), chain("Chain");
        for (auto& id : ids) chain.addChild(node(id), -1, nullptr);
        t.addChild(chain, -1, nullptr);
        return unknownNodes(f.c, t);
    };
    const auto x = [](int n) { return juce::String::repeatedString("x", n); };
    CHECK(listed({ x(60) }) == x(60).quoted());
    CHECK(listed({ x(100000) }) == (x(57) + "...").quoted());
    CHECK(listed({ " !~" + juce::String("\n\r\t\x7f") }) == "\" !~????\"");
    // combining accent, zero-width space, right-to-left override, soft hyphen: JUCE's alert layout never returns for some of these
    for (juce::juce_wchar c : { 0x301, 0x200b, 0x202e, 0xad, 0x2028, 0x85, 0x4e2d, 0xe9, 0x1f3a4 })
        CHECK(listed({ "a" + juce::String::charToString(c) + "b" }) == "\"a?b\"");
    CHECK(listed({ "", "gate", "f" }) == "a node without a name, \"f\"");
    CHECK(listed({ x(60) + "a", x(60) + "b", x(60) + "a" }) == (x(57) + "...").quoted() + ", " + (x(57) + "...").quoted());
    juce::StringArray same;
    for (int i = 0; i < 10; ++i) same.add((x(57) + "...").quoted());
    CHECK(listed({ x(61) + "0", x(61) + "1", x(61) + "2", x(61) + "3", x(61) + "4", x(61) + "5", x(61) + "6", x(61) + "7", x(61) + "8",
                   x(61) + "9", x(61) + "a", x(61) + "b" }) == same.joinIntoString(", ") + " and 2 more");
    juce::String ten;
    for (int i = 0; i < 10; ++i) ten << (i ? ", " : "") << juce::String(i).quoted();
    CHECK(listed({ "0", "1", "2", "3", "4", "5", "6", "7", "8", "9" }) == ten);
    CHECK(listed({ "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "a", "b", "b" }) == ten + " and 2 more");
}

TEST_CASE("store: a chain file cut off anywhere loads completely or not at all")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    f.c.loadDefault();
    REQUIRE(s.savePreset("p", toValueTree(f.c)));
    const auto file = s.presetsDir().getChildFile("p.xml");
    const auto whole = file.loadFileAsString();
    for (int length = 0; length < whole.length(); ++length)
    {
        REQUIRE(file.replaceWithText(whole.substring(0, length)));
        juce::StringArray w;
        if (restore(f.c, s.loadPreset("p"), w)) { INFO(whole.substring(0, length)); CHECK(f.ids() == defaults); }
    }
}

TEST_CASE("store: hand-edited chain files still load")
{
    TempDir t; PresetStore s(t.dir);
    s.presetsDir().createDirectory();
    const auto text = savedWith({ "gate" }).toXmlString().trim();
    for (auto& edited : { text, text + "\r\n\r\n", text + "\n<!-- a > b, a < b -->\n", text + "\nnote", juce::String::charToString(0xfeff) + text })
    {
        INFO(edited);
        REQUIRE(s.presetsDir().getChildFile("p.xml").replaceWithText(edited));
        CHECK(s.loadPreset("p").getChildWithName("Chain").getNumChildren() == 1);
    }
}

// The plugin data check must refuse nothing that MicChain has written, in any version.
TEST_CASE("store: every kind of plugin data MicChain has written loads unchanged", "[plugin]")
{
    TempDir t; PresetStore s(t.dir);
    const auto loads = [&](const juce::String& name, const juce::String& state)
    {
        const auto d = test::desc(name, name);
        auto root = savedWith({});
        auto n = node(test::typeOf(d));
        juce::ValueTree plugin("Plugin");
        plugin.setProperty("description", d.createXml()->toString(), nullptr);
        plugin.setProperty("state", state, nullptr);
        n.addChild(plugin, -1, nullptr);
        root.getChildWithName("Chain").addChild(n, -1, nullptr);
        REQUIRE(s.saveCurrent(root));
        CHECK(s.loadCurrent().toXmlString() == root.toXmlString());
    };

    juce::String every;
    for (juce::juce_wchar c = 1; c <= 0xffff; ++c)
        if (c < 0xd800 || c > 0xdfff) every << juce::String::charToString(c);
    for (auto& name : { juce::String(), juce::String("a < b > c </PLUGIN> & \"d\" 'e' ]]> <!-- f"), juce::String("line\r\nbreak\ttab "),
                        juce::String::charToString(0x1f399), juce::String::charToString(0xd800), every })
    {
        INFO(name.substring(0, 60));
        loads(name, "0."); // a plugin without a state, up to v0.4.11
    }

    juce::Random random(62);
    juce::MemoryBlock bytes(8 * 1024 * 1024 + 2);
    random.fillBitsRandomly(bytes.getData(), bytes.getSize());
    loads("Plugin", bytes.toBase64Encoding()); // very large
    for (size_t size = 0; size <= 12; ++size)
    {
        INFO(size);
        loads("Plugin", juce::MemoryBlock(bytes.getData(), size).toBase64Encoding());
    }
    loads("Plugin", {}); // a plugin without a state, since v0.4.12
}

TEST_CASE("restoreCurrent: a chain cut off inside a closing tag is reported and kept in a backup")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    f.c.insert(0, "gate"); f.c.insert(1, "gain");
    REQUIRE(s.saveCurrent(toValueTree(f.c)));
    const auto text = s.currentFile().loadFileAsString();
    const auto cut = text.substring(0, text.indexOf("</") + 4);
    REQUIRE(s.currentFile().replaceWithText(cut));
    CHECK(restoreCurrent(f.c, s, s.loadCurrent()).contains("could not be opened"));
    CHECK(f.ids() == defaults);
    REQUIRE(badFiles(t).size() == 1);
    CHECK(badFiles(t)[0].loadFileAsString() == cut);
}

TEST_CASE("restoreCurrent: a chain with damaged plugin data is reported and kept in a backup", "[plugin]")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    const auto d = test::desc("State", "Acme");
    const auto type = test::typeOf(d);
    f.r.registerNode(type, "State", [&] { return std::make_unique<PluginNode>(std::make_unique<test::Fake>("State"), d); });
    const auto launch = [&](const juce::String& state, const juce::String& description)
    {
        juce::ValueTree root("MicChain"), chain("Chain"), n("Node"), plugin("Plugin");
        root.setProperty("version", 1, nullptr);
        n.setProperty("typeId", type, nullptr);
        plugin.setProperty("description", description, nullptr);
        plugin.setProperty("state", state, nullptr);
        n.addChild(plugin, -1, nullptr); chain.addChild(n, -1, nullptr); root.addChild(chain, -1, nullptr);
        REQUIRE(s.saveCurrent(root));
        return restoreCurrent(f.c, s, s.loadCurrent());
    };
    const auto good = d.createXml()->toString();
    const auto state = juce::MemoryBlock("mine", 4).toBase64Encoding();
    const auto three = juce::MemoryBlock("abc", 3).toBase64Encoding();

    for (auto& whole : { state, juce::MemoryBlock().toBase64Encoding(), juce::String() }) // the last two: a plugin without a state
    {
        INFO(whole);
        CHECK(launch(whole, good).isEmpty());
        CHECK(f.ids() == Ids { type });
    }
    CHECK(badFiles(t).isEmpty());

    int copies = 0;
    const auto damaged = [&](const juce::String& st, const juce::String& description)
    {
        INFO(st << " / " << description);
        CHECK(launch(st, description).contains("could not be opened"));
        CHECK(f.ids() == defaults);
        CHECK(badFiles(t).size() == ++copies);
    };
    damaged(state.removeCharacters("."), good);
    damaged(state.dropLastCharacters(1), good);
    damaged(three + "A", good); // one too many, which 3/4 of the length alone does not show
    damaged("-1.", good); // a size below 0 must not reach JUCE's decoder
    damaged("abc", good); // no '.', and no size either
    damaged(state, good.replace("<PLUGIN", "PLUGIN"));
    damaged(state, good.upToFirstOccurrenceOf("?>", true, false)); // only the declaration line
    damaged(state, good.upToFirstOccurrenceOf("<PLUGIN", true, false));

    for (int length = 0; length < good.trimEnd().length(); ++length)
    {
        INFO(good.substring(0, length));
        juce::ValueTree root = savedWith({ "plugin:x" }), plugin("Plugin");
        plugin.setProperty("description", good.substring(0, length), nullptr);
        root.getChildWithName("Chain").getChild(0).addChild(plugin, -1, nullptr);
        REQUIRE(s.savePreset("cut", root));
        CHECK_FALSE(s.loadPreset("cut").isValid());
    }
}

TEST_CASE("restoreCurrent: edits made before audio starts are saved and survive the start")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    REQUIRE(s.saveCurrent(savedWith({ "gate" })));
    restoreCurrent(f.c, s, s.loadCurrent());
    AutoSaver as(f.c, s);
    const auto id = f.c.insert(1, "gain"); Fix::setParam(f.c.liveNode(id), "gain", -6.f);
    as.flush();
    f.rig.e.prepare(44100.0, 128); f.rig.blocks(4); // what a device start does to the engine
    CHECK(f.ids() == Ids { "gate", "gain" });
    CHECK(Fix::param(f.c.liveNode(id), "gain") == Catch::Approx(-6.f).margin(0.1));
    Fix next; restoreCurrent(next.c, s, s.loadCurrent());
    CHECK(next.ids() == Ids { "gate", "gain" });
    CHECK(Fix::param(next.c.liveNode(next.c.entryId(1)), "gain") == Catch::Approx(-6.f).margin(0.1));
}

TEST_CASE("store: a second backup in the same second keeps the first backup")
{
    TempDir t; PresetStore s(t.dir);
    for (auto* content : { "first", "second", "third" })
    {
        s.currentFile().replaceWithText(content);
        REQUIRE(s.backupCurrent());
    }
    CHECK(badFiles(t).size() == 3);
}

// ---------------- current.xml under failures ----------------
namespace
{
const juce::String damaged = "<MicChain version=\"1\"><Chain> precious";
juce::String unknownNodeFile() { return savedWith({ "gate", "future" }).toXmlString(); }
void edit(Fix& f) { f.c.insert(0, "limiter"); }
int tmpFiles(const TempDir& t) { return t.dir.findChildFiles(juce::File::findFiles, false, "*.tmp").size(); }
}

TEST_CASE("current.xml: nothing is written while the backup fails; it is retried before the first save")
{
    const auto content = GENERATE(damaged, unknownNodeFile());
    Fix f; TempDir t; PresetStore s(t.dir);
    s.currentFile().replaceWithText(content);
    const auto original = s.currentFile().loadFileAsString();
    std::unique_ptr<AutoSaver> as;
    {
        Mode readOnly(t.dir, 0500);
        restoreCurrent(f.c, s, s.loadCurrent());
        as = std::make_unique<AutoSaver>(f.c, s);
        edit(f); as->flush();
        CHECK(s.currentFile().loadFileAsString() == original);
    }
    as->flush();
    REQUIRE(badFiles(t).size() == 1);
    CHECK(badFiles(t)[0].loadFileAsString() == original);
    CHECK(s.currentFile().loadFileAsString() != original);
}

TEST_CASE("current.xml: a save that runs out of space leaves the original, and a later save succeeds")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    s.currentFile().replaceWithText(unknownNodeFile());
    const auto original = s.currentFile().loadFileAsString();
    std::unique_ptr<AutoSaver> as;
    {
        FileSizeLimit full(s.currentFile().getSize()); // room for the backup, not for the bigger replacement
        restoreCurrent(f.c, s, s.loadCurrent());
        as = std::make_unique<AutoSaver>(f.c, s);
        edit(f); as->flush();
    }
    CHECK(s.currentFile().loadFileAsString() == original);
    REQUIRE(badFiles(t).size() == 1);
    CHECK(badFiles(t)[0].loadFileAsString() == original);
    CHECK(tmpFiles(t) == 0);
    as->flush();
    CHECK(s.currentFile().loadFileAsString() != original);
    CHECK(badFiles(t).size() == 1);
}

TEST_CASE("current.xml: a partial copy is not a backup and is not left behind")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    s.currentFile().replaceWithText(unknownNodeFile());
    const auto original = s.currentFile().loadFileAsString();
    std::unique_ptr<AutoSaver> as;
    {
        FileSizeLimit full(20);
        restoreCurrent(f.c, s, s.loadCurrent());
        as = std::make_unique<AutoSaver>(f.c, s);
        edit(f); as->flush();
    }
    CHECK(s.currentFile().loadFileAsString() == original);
    CHECK(badFiles(t).isEmpty());
    CHECK(tmpFiles(t) == 0);
    as->flush();
    REQUIRE(badFiles(t).size() == 1);
    CHECK(badFiles(t)[0].loadFileAsString() == original);
}

TEST_CASE("current.xml: a file that could not be read at launch is never written over")
{
    const bool wholeFolder = GENERATE(true, false);
    Fix f; TempDir t; PresetStore s(t.dir);
    REQUIRE(s.saveCurrent(savedWith({ "gate" })));
    const auto original = s.currentFile().loadFileAsString();
    std::unique_ptr<AutoSaver> as;
    {
        Mode locked(wholeFolder ? t.dir : s.currentFile(), 0000);
        restoreCurrent(f.c, s, s.loadCurrent());
        as = std::make_unique<AutoSaver>(f.c, s);
    }
    edit(f); as->flush();
    CHECK(f.ids().size() == defaults.size() + 1);
    CHECK(s.currentFile().loadFileAsString() == original);
}

TEST_CASE("store: a preset save that fails keeps the old preset")
{
    TempDir t; PresetStore s(t.dir);
    REQUIRE(s.savePreset("p", sample("old")));
    bool saved = true;
    {
        FileSizeLimit full(20);
        saved = s.savePreset("p", sample("new"));
    }
    CHECK_FALSE(saved);
    CHECK(s.loadPreset("p")["marker"].toString() == "old");
    CHECK(s.presetsDir().getNumberOfChildFiles(juce::File::findFiles) == 1);
}

TEST_CASE("current.xml: a temp file left by a crash does not block saving")
{
    TempDir t; PresetStore s(t.dir);
    t.dir.getChildFile("current.xml.tmp").replaceWithText("leftover");
    REQUIRE(s.saveCurrent(sample("new")));
    CHECK(s.loadCurrent()["marker"].toString() == "new");
}

TEST_CASE("autosaver: Default is saved as no microphone")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    restoreCurrent(f.c, s, s.loadCurrent());
    AutoSaver as(f.c, s);
    as.setInputDeviceUid("chosen"); as.flush();
    CHECK(s.loadCurrent()["inputDeviceUid"].toString() == "chosen");
    as.setInputDeviceUid({}); as.flush();
    CHECK_FALSE(s.loadCurrent().hasProperty("inputDeviceUid"));
}

// ---------------- issue #27: a save that fails ----------------
TEST_CASE("store: a save over a locked file fails at once and leaves it intact")
{
    TempDir t; PresetStore s(t.dir);
    REQUIRE(s.saveCurrent(sample("old")));
    const auto path = s.currentFile().getFullPathName();
    const auto before = s.currentFile().loadFileAsString();
    REQUIRE(::chflags(path.toRawUTF8(), UF_IMMUTABLE) == 0);
    const auto start = std::chrono::steady_clock::now();
    const bool saved = s.saveCurrent(sample("new"));
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    ::chflags(path.toRawUTF8(), 0); // before any check, so TempDir can be deleted
    CHECK_FALSE(saved);
    CHECK(took.count() < 250);
    CHECK(s.currentFile().loadFileAsString() == before);
    CHECK(tmpFiles(t) == 0);
}

TEST_CASE("autosaver: problem() is set by a failed save and cleared by the next one that works")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    AutoSaver as(f.c, s);
    CHECK(as.problem().isEmpty());
    {
        Mode readOnly(t.dir, 0500);
        edit(f); as.tick(0); as.tick(1000);
        CHECK(as.problem().contains(t.dir.getFullPathName()));
        as.tick(1250);
        CHECK(as.problem().isNotEmpty());
    }
    as.tick(2250);
    CHECK(as.problem().isEmpty());
    CHECK(s.currentFile().existsAsFile());
}

TEST_CASE("autosaver: problem() is cleared when the unsaved change is undone")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    AutoSaver as(f.c, s);
    Mode readOnly(t.dir, 0500);
    edit(f); as.flush();
    REQUIRE(as.problem().isNotEmpty());
    f.c.remove(f.c.entryId(0));
    as.tick(0);
    CHECK(as.problem().isEmpty());
}

TEST_CASE("autosaver: an unreadable current.xml is reported from launch until a relaunch that can read it")
{
    Fix f; TempDir t; PresetStore s(t.dir);
    REQUIRE(s.saveCurrent(sample("old")));
    {
        Mode noRead(s.currentFile(), 0000);
        restoreCurrent(f.c, s, s.loadCurrent());
    }
    AutoSaver as(f.c, s);
    CHECK(as.problem().contains("quit and reopen"));
    CHECK(as.problem().contains(s.currentFile().getFullPathName()));
    edit(f); as.flush();
    CHECK(as.problem().contains("quit and reopen"));
    PresetStore next(t.dir);
    next.loadCurrent();
    CHECK(AutoSaver(f.c, next).problem().isEmpty());
}

TEST_CASE("store: a temp file that cannot be removed fails the save at once, without growing it")
{
    TempDir t; PresetStore s(t.dir);
    REQUIRE(s.saveCurrent(sample("old")));
    const auto before = s.currentFile().loadFileAsString();
    const auto tmp = t.dir.getChildFile("current.xml.tmp");
    const int kind = GENERATE(0, 1, 2); // read-only folder, locked leftover, append-only folder
    CAPTURE(kind);
    REQUIRE(tmp.replaceWithText("leftover"));
    const auto locked = (kind == 1 ? tmp : t.dir).getFullPathName();
    if (kind == 0) REQUIRE(::chmod(locked.toRawUTF8(), 0500) == 0);
    else REQUIRE(::chflags(locked.toRawUTF8(), kind == 1 ? UF_IMMUTABLE : UF_APPEND) == 0);
    const auto start = std::chrono::steady_clock::now();
    const bool saved = s.saveCurrent(sample("new"));
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    ::chflags(locked.toRawUTF8(), 0); // before any check, so TempDir can be deleted
    ::chmod(t.dir.getFullPathName().toRawUTF8(), 0700);
    CHECK_FALSE(saved);
    CHECK(took.count() < 40);
    CHECK(s.currentFile().loadFileAsString() == before);
    CHECK(tmp.loadFileAsString() == "leftover");
    REQUIRE(s.saveCurrent(sample("new")));
    CHECK(tmpFiles(t) == 0);
}

// ---------------- invalid values in a saved file (#37) ----------------
namespace
{
// A chain with every built-in node at its default settings; each parameter value is then replaced by `value`.
juce::ValueTree everyValue(const char* value)
{
    Fix a; a.c.loadDefault();
    auto t = juce::ValueTree::fromXml(toValueTree(a.c).toXmlString());
    for (auto n : t.getChildWithName("Chain"))
        for (auto p : n.getChild(0)) p.setProperty("value", value, nullptr);
    return t;
}
template <typename Fn> void forEachParam(Fix& f, Fn&& fn)
{
    for (int i = 0; i < f.c.size(); ++i)
        for (auto* p : f.c.liveNode(f.c.entryId(i))->getParameters()) fn(*p);
}
}

TEST_CASE("serializer: a parameter value that is not a number is replaced by the default, with a warning")
{
    const auto* bad = GENERATE("nan", "NaN", "-nan", "inf", "-inf", "1e999", "abc", "", "3,5");
    CAPTURE(bad);
    const auto t = everyValue(bad);
    const auto before = t.toXmlString();
    Fix f; juce::StringArray w;
    REQUIRE(restore(f.c, t, w));
    int params = 0;
    forEachParam(f, [&](auto& p) { ++params; CHECK(p.getValue() == Catch::Approx(p.getDefaultValue()).margin(1e-4)); });
    CHECK(w.size() == params);
    CHECK(w[0].contains("gain"));
    CHECK(t.toXmlString() == before); // the caller's tree is not edited
    const auto saved = toValueTree(f.c);
    for (auto n : saved.getChildWithName("Chain"))
        for (auto p : n.getChild(0)) CHECK((! p.hasProperty("value") || p["value"].toString() != bad));

    Fix clean; clean.c.loadDefault();
    f.rig.blocks(200); clean.rig.blocks(200);
    CHECK(f.rig.out1 == clean.rig.out1);
}

TEST_CASE("serializer: a number outside the range is still limited to it, without a warning")
{
    const bool high = GENERATE(true, false);
    Fix f; juce::StringArray w;
    REQUIRE(restore(f.c, everyValue(high ? "1e6" : "-1e6"), w));
    forEachParam(f, [&](auto& p) { CHECK(p.getValue() == (high ? 1.f : 0.f)); });
    CHECK(w.isEmpty());
}

TEST_CASE("restoreCurrent: a file with an invalid value is kept in one backup before it is saved over")
{
    TempDir t; PresetStore s(t.dir);
    REQUIRE(s.saveCurrent(everyValue("nan")));
    const auto original = s.currentFile().loadFileAsString();
    for (int launch = 0; launch < 2; ++launch) { Fix f; restoreCurrent(f.c, s, s.loadCurrent()); AutoSaver as(f.c, s); as.flush(); }
    REQUIRE(badFiles(t).size() == 1);
    CHECK(s.currentFile().loadFileAsString() == original);
    Fix f; restoreCurrent(f.c, s, s.loadCurrent());
    AutoSaver as(f.c, s); f.c.remove(f.c.entryId(0)); as.flush();
    REQUIRE(badFiles(t).size() == 1);
    CHECK(badFiles(t)[0].loadFileAsString() == original);
    CHECK_FALSE(s.currentFile().loadFileAsString().contains("\"nan\""));
}

TEST_CASE("serializer: spaces around a saved number are accepted (#37)")
{
    Fix f; juce::StringArray w;
    REQUIRE(restore(f.c, everyValue(" 3 "), w));
    CHECK(w.isEmpty());
    CHECK(f.c.liveNode(f.c.entryId(0))->apvts.getRawParameterValue("gain")->load() == 3.f);
    auto t = sample(); t.setProperty("monitorGainDb", " -12.5 ", nullptr);
    CHECK(savedMonitorGainDb(t) == -12.5f);
    for (auto* bad : { "  ", "\t3", "3\n", "- 3", "1 2" })
    {
        CAPTURE(bad);
        t.setProperty("monitorGainDb", bad, nullptr);
        CHECK(savedMonitorGainDb(t) == -100.f);
    }
}

TEST_CASE("savedMonitorGainDb: never above 0 dB, muted when missing or not a number")
{
    const auto with = [](const char* v) { auto t = sample(); t.setProperty("monitorGainDb", v, nullptr); return savedMonitorGainDb(t); };
    CHECK(with("-12.5") == -12.5f);
    CHECK(with("-1.25e1") == -12.5f);
    CHECK(with("300") == 0.f);
    CHECK(with("-300") == -100.f);
    for (auto* bad : { "nan", "inf", "-inf", "abc", "", "e5", ".", "-", "--12", "1-2", "1e", "- 12" }) CHECK(with(bad) == -100.f);
    CHECK(savedMonitorGainDb(sample()) == -100.f);
    CHECK(savedMonitorGainDb({}) == -100.f);
}

TEST_CASE("restoreCurrent: a skipped plugin's saved state is kept verbatim, without a warning or a backup (#37)")
{
    TempDir t; PresetStore s(t.dir);
    juce::ValueTree plugin("Plugin"); plugin.setProperty("description", "<PLUGIN/>", nullptr); plugin.setProperty("state", "3.abcd", nullptr);
    juce::ValueTree inner("PARAM"); inner.setProperty("value", "nan", nullptr); // where the built-in check looks
    plugin.addChild(inner, -1, nullptr);
    auto saved = savedWith({ "plugin:missing" });
    saved.getChildWithName("Chain").getChild(0).addChild(plugin, -1, nullptr);
    REQUIRE(s.saveCurrent(saved));
    NodeRegistry r = reg();
    r.setFallback([](const juce::String& id) { return std::make_unique<PlaceholderNode>(id); });
    Rig rig { 1.f }; ChainController c(rig.e, r);
    CHECK(restoreCurrent(c, s, s.loadCurrent()).isEmpty());
    CHECK(unknownNodes(c, saved).isEmpty()); // a missing plugin stays in the chain, so it is not "left out"
    CHECK(c.liveNode(c.entryId(0))->getStateTree().isEquivalentTo(plugin));
    CHECK(badFiles(t).isEmpty());
}

// ---------------- chain edited while a plugin's state is read ----------------
namespace
{
struct StateFake : test::Fake // its next getStateInformation() first runs `action` once, as a message loop in there would
{
    std::function<void()>& action;
    explicit StateFake(std::function<void()>& a) : Fake("State"), action(a) {}
    void getStateInformation(juce::MemoryBlock& mb) override
    {
        if (auto f = std::exchange(action, nullptr)) f();
        mb.append(name.toRawUTF8(), name.getNumBytesAsUTF8()); // touches the plugin after the loop
    }
};
}

TEST_CASE("toValueTree: a chain edited while a plugin's state is read gives the chain as it was", "[reentrant]")
{
    std::function<void()> action;
    Fix f; TempDir t; PresetStore s(t.dir);
    const auto d = test::desc("State", "Acme");
    const auto type = test::typeOf(d);
    f.r.registerNode(type, "State", [&] { return std::make_unique<PluginNode>(std::make_unique<StateFake>(action), d); });
    const auto gain = f.c.insert(0, "gain");
    const auto p = f.c.insert(1, type);
    f.c.insert(2, "eq");
    AutoSaver as(f.c, s, 0);
    // The edit, then the app's garbage collection timer.
    const auto during = [&](std::function<void()> edit) { action = [&f, edit] { edit(); f.rig.e.collectGarbage(); }; };
    const auto typesIn = [](const juce::ValueTree& v) { std::vector<juce::String> r; for (auto n : v.getChildWithName("Chain")) r.push_back(n["typeId"].toString()); return r; };
    const std::vector<juce::String> before { "gain", type, "eq" };
    SECTION("moved") { during([&] { f.c.move(p, 0); }); CHECK(typesIn(toValueTree(f.c)) == before); }
    SECTION("removed") { during([&] { f.c.remove(gain); }); CHECK(typesIn(toValueTree(f.c)) == before); }
    SECTION("replaced, as a preset load does") { during([&] { f.c.loadEntries({ { "limiter" }, { "gate" } }); }); CHECK(typesIn(toValueTree(f.c)) == before); }
    SECTION("moved during an autosave, which then saves the new chain") { during([&] { f.c.move(p, 0); }); as.tick(0); }
    SECTION("replaced during the read that is written") { during([&] { f.c.loadEntries({ { "limiter" }, { "gate" } }); }); f.c.setBypassed(gain, true); as.flush(); CHECK(typesIn(s.loadCurrent()) == before); }
    CHECK(action == nullptr);
    as.tick(1);
    as.tick(2);
    CHECK(typesIn(s.loadCurrent()) == f.ids());
}

namespace
{
struct DyingFake : test::Fake // its destructor runs `action` once, as a message loop in there would
{
    std::function<void()>& action;
    explicit DyingFake(std::function<void()>& a) : Fake("Dying"), action(a) {}
    ~DyingFake() override { if (auto f = std::exchange(action, nullptr)) f(); }
};
}

// Taking the hold collects garbage, so toValueTree() must take it before it lists the nodes.
TEST_CASE("toValueTree: a chain edited while a removed plugin is destroyed is saved as it is after that", "[reentrant]")
{
    std::function<void()> action;
    Fix f;
    const auto d = test::desc("Dying", "Acme");
    const auto type = test::typeOf(d);
    f.r.registerNode(type, "Dying", [&] { return std::make_unique<PluginNode>(std::make_unique<DyingFake>(action), d); });
    f.c.insert(0, type);
    f.c.insert(1, "gain"); // the chain before this one is now garbage
    action = [&] { f.c.loadEntries({ { "limiter" }, { "gate" } }); f.rig.e.collectGarbage(); };
    const auto saved = toValueTree(f.c);
    CHECK(action == nullptr);
    std::vector<juce::String> types;
    for (auto n : saved.getChildWithName("Chain")) types.push_back(n["typeId"].toString());
    CHECK(types == f.ids());
}

// ---------------- a plugin whose state cannot be read ----------------
namespace
{
enum class Read { ok, throws, throwsInt, empty }; // empty: what JUCE's Audio Unit host returns when the plugin reports an error
struct UnreadableFake : test::Fake
{
    Read& read; juce::String state { "default" };
    explicit UnreadableFake(Read& r) : Fake("State"), read(r) {}
    void getStateInformation(juce::MemoryBlock& mb) override
    {
        if (read == Read::throws) { mb.append("half", 4); throw std::runtime_error("state"); } // what was written so far is not a state
        if (read == Read::throwsInt) throw 1; // a plugin may throw anything, not only a std::exception
        if (read == Read::ok) mb.append(state.toRawUTF8(), state.getNumBytesAsUTF8());
    }
    void setStateInformation(const void* data, int size) override { state = juce::String::fromUTF8((const char*) data, size); }
};
}

TEST_CASE("a plugin whose state cannot be read keeps its last known state, and the rest is saved", "[plugin][persistence]")
{
    auto read = Read::ok;
    Fix f; TempDir t; PresetStore s(t.dir);
    const auto d = test::desc("State", "Acme");
    const auto type = test::typeOf(d);
    f.r.registerNode(type, "State", [&] { return std::make_unique<PluginNode>(std::make_unique<UnreadableFake>(read), d); });
    const auto live = [&](ChainController::EntryId id) { return dynamic_cast<UnreadableFake*>(dynamic_cast<PluginNode*>(f.c.liveNode(id))->plugin()); };
    const auto savedState = [&]
    {
        juce::MemoryBlock mb;
        mb.fromBase64Encoding(s.loadCurrent().getChildWithName("Chain").getChild(1).getChild(0)["state"].toString());
        return mb.toString();
    };
    const auto gain = f.c.insert(0, "gain");
    const auto p = f.c.insert(1, type);
    live(p)->state = "mine";
    const auto failure = GENERATE(Read::throws, Read::throwsInt, Read::empty);

    SECTION("read before")
    {
        AutoSaver as(f.c, s, 0);
        read = failure;
        f.c.setBypassed(gain, true);
        SECTION("autosave") { REQUIRE_NOTHROW(as.tick(0)); }
        SECTION("quit") { REQUIRE_NOTHROW(as.flush()); }
        CHECK((bool) s.loadCurrent().getChildWithName("Chain").getChild(0)["bypassed"]);
        CHECK(savedState() == "mine");
    }
    SECTION("only restored before, then the chain is edited")
    {
        const auto tree = toValueTree(f.c);
        read = failure;
        juce::StringArray warnings;
        REQUIRE(restore(f.c, tree, warnings));
        const auto id = f.c.entryId(1);
        REQUIRE_NOTHROW(f.c.move(f.c.entryId(0), 0)); // re-creates the plugin
        CHECK(live(id)->state == "mine");
        s.saveCurrent(toValueTree(f.c));
        CHECK(savedState() == "mine");
    }
    SECTION("never read and nothing restored: saved empty, and it starts with its defaults")
    {
        read = failure;
        REQUIRE_NOTHROW(f.c.move(p, 0));
        CHECK(live(p)->state == "default");
        s.saveCurrent(toValueTree(f.c));
        CHECK(s.loadCurrent().getChildWithName("Chain").getChild(0).getChild(0)["state"].toString().isEmpty());
    }
}

TEST_CASE("PresetStore: JUCE's limits for XML files are in place (8.0.17 and later)")
{
    TempDir t; PresetStore s(t.dir);
    REQUIRE(s.presetsDir().createDirectory());
    const auto preset = [&](const juce::String& text) { REQUIRE(s.presetsDir().getChildFile("p.xml").replaceWithText(text)); return s.loadPreset("p"); };
    const auto nested = [](int n) { return juce::String("<MicChain>") + juce::String::repeatedString("<a>", n) + juce::String::repeatedString("</a>", n) + "</MicChain>"; };

    CHECK(preset(nested(20)).isValid());
    CHECK_FALSE(preset(nested(300)).isValid()); // the reader calls itself for each level

    REQUIRE(s.presetsDir().getChildFile("other.txt").replaceWithText("<!ENTITY e \"from another file\">"));
    CHECK(preset("<!DOCTYPE MicChain SYSTEM \"other.txt\"><MicChain marker=\"&e;\"/>")["marker"].toString() != "from another file");
}

TEST_CASE("a chosen file: a disk without room leaves it alone, and a write that stops part way is told", "[persistence]")
{
    TempDir t;
    const auto file = t.dir.getChildFile("out.json");
    REQUIRE(file.replaceWithText("old"));
    const auto noRoom = (size_t) file.getBytesFreeOnVolume() + 1024 * 1024 * 1024;
    CHECK(writeInto(file, "new", noRoom) == Written::nothing); // nothing of "new" is read
    CHECK(file.loadFileAsString() == "old");
    // small and large writes go different ways in JUCE, and neither reports a partial one
    for (const size_t size : { size_t (100), size_t (100000) })
    {
        const std::vector<char> data(size, 'x');
        Written got;
        {
            const FileSizeLimit full(10);
            got = writeInto(file, data.data(), data.size());
        }
        CHECK(got == Written::part);
    }
    CHECK(writeInto(file, "new", 3) == Written::all);
    CHECK(file.loadFileAsString() == "new");
}
