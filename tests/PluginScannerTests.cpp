#include <csignal>
#include <catch2/catch_test_macros.hpp>
#include "engine/PluginScanner.h"
using namespace micchain;

namespace
{
juce::PluginDescription desc(const juce::String& id, const juce::String& name = "P", const juce::String& fmt = "AudioUnit")
{
    juce::PluginDescription d;
    d.fileOrIdentifier = id; d.name = name; d.pluginFormatName = fmt; d.manufacturerName = "Acme";
    d.uniqueId = d.deprecatedUid = id.hashCode(); d.numInputChannels = d.numOutputChannels = 2;
    return d;
}

struct Fx
{
    PluginScanner scanner{juce::File("/nonexistent"), 1000};
    juce::KnownPluginList list;
    juce::StringArray failed;
    std::vector<juce::String> ran;
    Fx(std::vector<juce::String> ids, std::function<ScanResult(const juce::String&)> behave)
    {
        scanner.setCandidateProvider([ids] { std::vector<ScanCandidate> c; for (auto& i : ids) c.push_back({"AudioUnit", i}); return c; });
        scanner.setRunner([this, behave](const juce::String&, const juce::String& id) { ran.push_back(id); return behave(id); });
    }
};
ScanResult ok(const juce::String& id) { return {ScanResult::Status::Ok, {desc(id, "N" + id)}}; }
}

TEST_CASE("scan merges successful types into the list", "[plugin][scanner]")
{
    Fx f({"a", "b"}, ok);
    f.scanner.scan(f.list, f.failed, [] { return false; });
    REQUIRE(f.list.getNumTypes() == 2);
    REQUIRE(f.failed.isEmpty());
}

TEST_CASE("crash and timeout go to failed and the blacklist, others still scan", "[plugin][scanner]")
{
    Fx f({"good", "crash", "slow"}, [](const juce::String& id) {
        if (id == "crash") return ScanResult{ScanResult::Status::Crashed, {}};
        if (id == "slow") return ScanResult{ScanResult::Status::TimedOut, {}};
        return ok(id); });
    f.scanner.scan(f.list, f.failed, [] { return false; });
    REQUIRE(f.list.getNumTypes() == 1);
    REQUIRE(f.failed.contains("crash"));
    REQUIRE(f.failed.contains("slow"));
    REQUIRE(f.list.getBlacklistedFiles().contains("crash"));
    REQUIRE(f.list.getBlacklistedFiles().contains("slow"));
    REQUIRE_FALSE(f.list.getBlacklistedFiles().contains("good"));
}

TEST_CASE("a failed plugin is tried again on the next scan and leaves the blacklist when it succeeds", "[plugin][scanner]")
{
    bool fixed = false;
    Fx f({"good", "bad"}, [&fixed](const juce::String& id) {
        return id == "bad" && !fixed ? ScanResult{ScanResult::Status::TimedOut, {}} : ok(id); });
    f.scanner.scan(f.list, f.failed, [] { return false; });
    REQUIRE(f.list.getBlacklistedFiles() == juce::StringArray{"bad"});
    f.ran.clear(); f.failed.clear();
    f.scanner.scan(f.list, f.failed, [] { return false; });
    CHECK(f.ran.size() == 2);
    CHECK(f.failed == juce::StringArray{"bad"}); // still failing: counted again
    fixed = true; f.failed.clear();
    f.scanner.scan(f.list, f.failed, [] { return false; });
    CHECK(f.failed.isEmpty());
    CHECK(f.list.getBlacklistedFiles().isEmpty());
    CHECK(f.list.getNumTypes() == 2);
}

TEST_CASE("a finished scan forgets failures of plugins that are gone; a cancelled one keeps them", "[plugin][scanner]")
{
    Fx f({"a", "b"}, ok);
    f.list.addToBlacklist("uninstalled");
    int polls = 0;
    f.scanner.scan(f.list, f.failed, [&] { return ++polls > 2; });
    CHECK(f.list.getBlacklistedFiles() == juce::StringArray{"uninstalled"});
    f.scanner.scan(f.list, f.failed, [] { return false; });
    CHECK(f.list.getBlacklistedFiles().isEmpty());
}

TEST_CASE("cancel stops the scan early", "[plugin][scanner]")
{
    Fx f({"a", "b", "c", "d"}, ok);
    int polls = 0;
    f.scanner.scan(f.list, f.failed, [&] { return ++polls > 2; });
    REQUIRE(f.ran.size() >= 1);
    REQUIRE(f.ran.size() < 4);
    REQUIRE(f.list.getNumTypes() == (int) f.ran.size());
}

TEST_CASE("KnownPluginList save/load round-trips incl. blacklist", "[plugin][scanner]")
{
    juce::KnownPluginList a;
    a.addType(desc("x", "Foo")); a.addType(desc("y", "Bar"));
    a.addToBlacklist("bad");
    auto f = juce::File::createTempFile(".xml");
    REQUIRE(saveKnownPlugins(a, f));
    juce::KnownPluginList b;
    REQUIRE(loadKnownPlugins(b, f));
    REQUIRE(b.getNumTypes() == 2);
    REQUIRE(b.getBlacklistedFiles().contains("bad"));
    REQUIRE(b.getTypes()[0].name == a.getTypes()[0].name);
    f.deleteFile();
    juce::KnownPluginList c;
    REQUIRE_FALSE(loadKnownPlugins(c, f)); // missing file
}

TEST_CASE("a failed save leaves the saved plugin list as it was", "[plugin][scanner]")
{
    juce::TemporaryFile xml(".xml");
    juce::KnownPluginList a;
    a.addType(desc("x", "Foo"));
    REQUIRE(saveKnownPlugins(a, xml.getFile()));
    const auto before = xml.getFile().loadFileAsString();
    // a non-empty folder where the temp file goes: the new content cannot be written
    const auto tmp = xml.getFile().getSiblingFile(xml.getFile().getFileName() + ".tmp");
    REQUIRE(tmp.getChildFile("x").create().wasOk());
    a.addToBlacklist("bad");
    CHECK_FALSE(saveKnownPlugins(a, xml.getFile()));
    CHECK(xml.getFile().loadFileAsString() == before);
    tmp.deleteRecursively();
}

TEST_CASE("real helper scans a built-in Apple AU", "[plugin][scanner][integration]")
{
    juce::AudioUnitPluginFormat au;
    juce::String id;
    for (auto& s : au.searchPathsForPlugins(juce::FileSearchPath(), true, true))
        if (s.endsWith(",appl")) { id = s; break; } // AU ids carry the 4-char manufacturer code, not "Apple"
    REQUIRE(id.isNotEmpty());

    PluginScanner scanner(juce::File(MICCHAIN_SCANNER_PATH), 30000);
    auto r = scanner.runHelper("AudioUnit", id);
    REQUIRE(r.status == ScanResult::Status::Ok);
    REQUIRE_FALSE(r.types.empty());
    REQUIRE(r.types[0].manufacturerName.containsIgnoreCase("Apple"));

    juce::KnownPluginList list; juce::StringArray failed;
    scanner.setCandidateProvider([id] { return std::vector<ScanCandidate>{{"AudioUnit", id}}; });
    scanner.scan(list, failed, [] { return false; });
    REQUIRE(list.getNumTypes() >= 1);
    REQUIRE(failed.isEmpty());
}

TEST_CASE("a plugin that prints a lot while it is scanned is still found", "[plugin][scanner]")
{
    juce::TemporaryFile sh(".sh"), result(".xml");
    juce::XmlElement root("PLUGINS");
    root.addChildElement(desc("x", "Chatty").createXml().release());
    REQUIRE(root.writeTo(result.getFile()));
    // more than a pipe holds, to both streams; $6 is the --out path
    sh.getFile().replaceWithText("#!/bin/sh\nhead -c 200000 /dev/zero\nhead -c 200000 /dev/zero >&2\n[ $# -eq 0 ] && exit 2\ncp '"
                                 + result.getFile().getFullPathName() + "' \"$6\"\nexit 10\n", false, false, "\n");
    sh.getFile().setExecutePermission(true);
    PluginScanner s(sh.getFile(), 5000);
    s.setCandidateProvider([] { return std::vector<ScanCandidate>{ { "AudioUnit", "x" } }; });
    juce::KnownPluginList l; juce::StringArray failed;
    CHECK(s.scan(l, failed, [] { return false; }));
    CHECK(failed.isEmpty());
    CHECK(l.getNumTypes() == 1);
}

TEST_CASE("full real scan timing", "[.scan]") // manual: micchain_tests "[.scan]"
{
    PluginScanner scanner(juce::File(MICCHAIN_SCANNER_PATH), 30000);
    juce::KnownPluginList list; juce::StringArray failed;
    auto t = juce::Time::getMillisecondCounter();
    scanner.scan(list, failed, [] { return false; });
    printf("scanned %zu candidates -> %d types, %d failed, %u ms\n", PluginScanner::defaultCandidates().size(), list.getNumTypes(), failed.size(), juce::Time::getMillisecondCounter() - t);
}

TEST_CASE("cancel kills a hanging helper promptly and does not blacklist it", "[plugin][scanner]")
{
    juce::TemporaryFile sh(".sh");
    sh.getFile().replaceWithText("#!/bin/sh\n[ $# -eq 0 ] && exit 2\nsleep 30\n", false, false, "\n");
    sh.getFile().setExecutePermission(true);
    PluginScanner s(sh.getFile(), 30000);
    s.setCandidateProvider([] { return std::vector<ScanCandidate>{ { "AudioUnit", "x" } }; });
    juce::KnownPluginList l; juce::StringArray failed;
    const auto t0 = juce::Time::getMillisecondCounter();
    s.scan(l, failed, [t0] { return juce::Time::getMillisecondCounter() - t0 > 300; });
    CHECK(juce::Time::getMillisecondCounter() - t0 < 5000);
    CHECK(failed.isEmpty());
    CHECK(l.getBlacklistedFiles().isEmpty());
}

TEST_CASE("a plugin run killed by a timeout or a cancel leaves no zombie process", "[plugin][scanner]")
{
    juce::TemporaryFile sh(".sh"), pidFile(".pid");
    // passes the check before the scan, then hangs; exec keeps the pid
    sh.getFile().replaceWithText("#!/bin/sh\n[ $# -eq 0 ] && exit 2\necho $$ > '" + pidFile.getFile().getFullPathName() + "'\nexec sleep 30\n", false, false, "\n");
    sh.getFile().setExecutePermission(true);
    const auto childPid = [&] { return pidFile.getFile().loadFileAsString().getIntValue(); };
    for (const bool cancel : { true, false })
    {
        pidFile.getFile().deleteFile();
        PluginScanner s(sh.getFile(), cancel ? 30000 : 1000);
        s.setCandidateProvider([] { return std::vector<ScanCandidate>{ { "AudioUnit", "x" } }; });
        juce::KnownPluginList l; juce::StringArray failed;
        CHECK(s.scan(l, failed, [&] { return cancel && childPid() > 0; }));
        CHECK(failed.size() == (cancel ? 0 : 1));
        const int pid = childPid();
        REQUIRE(pid > 0);
        const bool left = ::kill(pid, 0) == 0; // true for a zombie too
        CHECK_FALSE(left);
    }
}

TEST_CASE("a plugin run that writes a result and then fails or crashes is not a success", "[plugin][scanner]")
{
    juce::TemporaryFile sh(".sh"), result(".xml");
    juce::XmlElement root("PLUGINS");
    root.addChildElement(desc("x").createXml().release());
    REQUIRE(root.writeTo(result.getFile()));
    for (const char* end : { "exit 1", "kill -9 $$" })
    {
        INFO(end);
        // the sleep makes sure the scanner is already waiting when the helper ends; $6 is the --out path
        sh.getFile().replaceWithText("#!/bin/sh\n[ $# -eq 0 ] && exit 2\ncp '" + result.getFile().getFullPathName() + "' \"$6\"\nsleep 0.3\n" + end + "\n", false, false, "\n");
        sh.getFile().setExecutePermission(true);
        PluginScanner s(sh.getFile(), 5000);
        s.setCandidateProvider([] { return std::vector<ScanCandidate>{ { "AudioUnit", "x" } }; });
        juce::KnownPluginList l; juce::StringArray failed;
        CHECK(s.scan(l, failed, [] { return false; }));
        CHECK(failed == juce::StringArray{"x"});
        CHECK(l.getNumTypes() == 0);
    }
}

TEST_CASE("a helper that cannot run fails the scan as a whole: nothing is tried, nothing is blacklisted", "[plugin][scanner]")
{
    juce::TemporaryFile sh(".sh");
    sh.getFile().replaceWithText("#!/bin/sh\nkill -9 $$\n", false, false, "\n");
    sh.getFile().setExecutePermission(true);
    for (auto& exe : { juce::File("/nonexistent"), sh.getFile() })
    {
        PluginScanner s(exe, 5000);
        s.setCandidateProvider([] { return std::vector<ScanCandidate>{ { "AudioUnit", "x" }, { "AudioUnit", "y" } }; });
        juce::KnownPluginList l; juce::StringArray failed;
        l.addToBlacklist("old");
        CHECK_FALSE(s.scan(l, failed, [] { return false; }));
        CHECK(failed.isEmpty());
        CHECK(l.getBlacklistedFiles() == juce::StringArray{"old"});
    }
}

TEST_CASE("failedPluginName: bundle name for a path, the id when macOS does not know the Audio Unit", "[plugin][scanner]")
{
    CHECK(failedPluginName("/Library/Audio/Plug-Ins/VST3/Acme Verb.vst3") == "Acme Verb (VST3)");
    CHECK(failedPluginName("AudioUnit:Effects/aufx,filt,appl") == "AUFilter (AU)");
    CHECK(failedPluginName("AudioUnit:Effects/aufx,nope,Nope") == "AudioUnit:Effects/aufx,nope,Nope (AU)");
}

TEST_CASE("a hanging start check is killed and reaped, on cancel and on timeout", "[plugin][scanner]")
{
    juce::TemporaryFile sh(".sh"), pidFile(".pid");
    sh.getFile().replaceWithText("#!/bin/sh\necho $$ > '" + pidFile.getFile().getFullPathName() + "'\nexec sleep 30\n", false, false, "\n");
    sh.getFile().setExecutePermission(true);
    const auto childPid = [&] { return pidFile.getFile().loadFileAsString().getIntValue(); };
    for (bool cancel : { true, false })
    {
        pidFile.getFile().deleteFile();
        PluginScanner s(sh.getFile(), cancel ? 30000 : 1000);
        s.setCandidateProvider([] { return std::vector<ScanCandidate>{ { "AudioUnit", "x" } }; });
        juce::KnownPluginList l; juce::StringArray failed;
        const auto t0 = juce::Time::getMillisecondCounter();
        CHECK_FALSE(s.scan(l, failed, [&] { return cancel && childPid() > 0; })); // cancel as soon as the child is up
        CHECK(juce::Time::getMillisecondCounter() - t0 < 5000);
        const int pid = childPid();
        REQUIRE(pid > 0);
        const bool left = ::kill(pid, 0) == 0; // true for a zombie too
        CHECK_FALSE(left);
        if (left) ::kill(pid, SIGKILL);
    }
}

TEST_CASE("a VST3 with a moduleinfo.json is loaded for its channel counts; an instrument is not", "[plugin][scanner]")
{
    // JUCE lists the plugin from moduleinfo.json alone, without channel counts. This bundle has no code, so loading it must fail.
    const auto dir = juce::File::createTempFile("moduleinfo");
    const juce::ScopeGuard cleanup { [&] { dir.deleteRecursively(); } };
    auto scan = [&](const juce::String& kind, const juce::String& folder = "Contents/Resources")
    {
        const auto bundle = dir.getChildFile(kind + juce::String(folder.length()) + ".vst3");
        const auto info = bundle.getChildFile(folder).getChildFile("moduleinfo.json");
        REQUIRE(info.create().wasOk());
        REQUIRE(info.replaceWithText(juce::String(R"({ "Name": "X", "Version": "1.0", "Factory Info": { "Vendor": "V", "URL": "", "E-Mail": "",
            "Flags": { "Unicode": true, "Classes Discardable": false, "Component Non Discardable": false } },
            "Classes": [ { "CID": "ABCDEF019182FAEB50726F6250726230", "Category": "Audio Module Class", "Name": "X", "Vendor": "V", "Version": "1.0",
            "SDKVersion": "VST 3.7", "Sub Categories": [ "KIND" ], "Class Flags": 0, "Cardinality": 2147483647, "Snapshots": [] } ] })").replace("KIND", kind)));
        return PluginScanner(juce::File(MICCHAIN_SCANNER_PATH), 30000).runHelper("VST3", bundle.getFullPathName());
    };
    CHECK(scan("Fx").status == ScanResult::Status::Crashed); // was Ok with 0 channels, then dropped without a message
    CHECK(scan("Fx", "Contents").status == ScanResult::Status::Crashed); // the older place JUCE also reads
    const auto synth = scan("Instrument");
    REQUIRE(synth.status == ScanResult::Status::Ok); // proves that the file is read; skipped later by isUsableEffect
    CHECK(synth.types[0].isInstrument);
}
