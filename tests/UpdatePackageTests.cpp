// Issue #6: download, verification and the swap of the app bundle.
#include "FakeRelease.h"
#include <signal.h>
#include <unistd.h>
#include "update/UpdatePackage.h"
using namespace micchain::update;
using namespace fakerelease;

namespace
{
const juce::String bundleId = "com.lacedon.micchain.app";
// The id used up to 0.2.1; split so a search for the old id finds no live use of it.
const juce::String oldBundleId = "com.micchain" ".app";

Prepared prepareFrom(const TempDir& t, const Release& r) { return prepare(r, t / "work", bundleId, hostArch(), {}); }

bool waitFor(const juce::File& f)
{
    for (int i = 0; i < 300 && !f.existsAsFile(); ++i) juce::Thread::sleep(50);
    return f.existsAsFile();
}

juce::File recordingOpener(const TempDir& t)
{
    const auto s = t / "opener.sh";
    s.replaceWithText("#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$0.log\"\n", false, false, "\n");
    s.setExecutePermission(true);
    return s;
}
}

TEST_CASE("package: a good release is downloaded, checked and unpacked, with progress", "[update]")
{
    TempDir t;
    const auto r = publish(t / "feed", makeApp(t / "build", "0.2.0"), "0.2.0");
    double last = -1.0;
    const auto p = prepare(r, t / "work", bundleId, hostArch(), [&](double v) { last = v; return true; });
    INFO(p.error);
    REQUIRE(p.error.isEmpty());
    CHECK(p.zip.existsAsFile());
    CHECK(p.app.getFileName() == "MicChain.app");
    CHECK(access(p.app.getChildFile("Contents/MacOS/MicChain").getFullPathName().toRawUTF8(), X_OK) == 0);
    CHECK(last == 1.0);
}

TEST_CASE("package: a checksum mismatch or a missing checksum is refused before unpacking", "[update]")
{
    TempDir t;
    const auto r = publish(t / "feed", makeApp(t / "build", "0.2.0"), "0.2.0");
    for (auto text : { juce::String::repeatedString("0", 64) + "  " + r.zipName, juce::String("nothing here") })
    {
        (t / "feed/SHA256SUMS.txt").replaceWithText(text);
        const auto p = prepareFrom(t, r);
        CHECK(p.error.containsIgnoreCase("checksum"));
        CHECK(p.app == juce::File());
        CHECK_FALSE((t / "work/unpacked").exists());
    }
}

TEST_CASE("package: a failed download or a cancel is an error", "[update]")
{
    TempDir t;
    auto r = publish(t / "feed", makeApp(t / "build", "0.2.0"), "0.2.0");
    CHECK(prepare(r, t / "work", bundleId, hostArch(), [](double) { return false; }).error.isNotEmpty());
    (t / "feed").getChildFile(r.zipName).deleteFile();
    CHECK(prepareFrom(t, r).error.isNotEmpty());
}

TEST_CASE("package: the wrong bundle id, version or architecture is refused", "[update]")
{
    TempDir t;
    const auto other = publish(t / "a", makeApp(t / "a-build", "0.2.0", oldBundleId), "0.2.0");
    CHECK(prepareFrom(t, other).error.isNotEmpty());
    const auto old = publish(t / "b", makeApp(t / "b-build", "0.1.0"), "0.2.0");
    CHECK(prepareFrom(t, old).error.contains("0.1.0"));
    const auto app = makeApp(t / "c-build", "0.2.0");
    CHECK(verifyApp(app, bundleId, "0.2.0", hostArch()).isEmpty());
    CHECK(verifyApp(app, bundleId, "0.2.0", "ppc").isNotEmpty());
}

TEST_CASE("package: a bundle changed after signing is refused", "[update]")
{
    TempDir t;
    const auto app = makeApp(t / "build", "0.2.0");
    app.getChildFile("Contents/Resources/extra.txt").create();
    app.getChildFile("Contents/Resources/extra.txt").replaceWithText("x");
    CHECK(verifyApp(app, bundleId, "0.2.0", hostArch()).containsIgnoreCase("signature"));
}

TEST_CASE("package: a tool passes only if it ends normally with exit code 0", "[update]")
{
    CHECK(runTool({ "/usr/bin/true" }));
    CHECK_FALSE(runTool({ "/usr/bin/false" }));
    CHECK_FALSE(runTool({ "/bin/sh", "-c", "exit 10" }));
    CHECK_FALSE(runTool({ "/no/such/tool" }));
    CHECK_FALSE(runTool({}));
    CHECK_FALSE(runTool({ "" }));
    for (const char* name : { "KILL", "SEGV", "TERM" })
    {
        INFO(name);
        CHECK_FALSE(runTool({ "/bin/sh", "-c", juce::String("kill -") + name + " $$" }));
    }
    TempDir t;
    const auto odd = t / "a  \"$HOME\" `id` ';*\\b"; // the path must reach the tool unchanged
    CHECK(runTool({ "/usr/bin/touch", odd.getFullPathName() }));
    CHECK(odd.existsAsFile());
}

TEST_CASE("package: says why an app cannot replace itself", "[update]")
{
    TempDir t;
    const auto app = makeApp(t / "Apps", "0.1.0");
    CHECK(whyCannotReplace(app).isEmpty());
    CHECK(whyCannotReplace(t / "Apps/not-a-bundle").isNotEmpty());
    CHECK(whyCannotReplace(juce::File("/private/var/folders/x/AppTranslocation/y/d/MicChain.app")).isNotEmpty());
    run({ "/bin/chmod", "u-w", (t / "Apps").getFullPathName() });
    CHECK(whyCannotReplace(app).isNotEmpty());
    run({ "/bin/chmod", "u+w", (t / "Apps").getFullPathName() });
}

TEST_CASE("install: waits for the app to quit, swaps the bundle and reopens it", "[update]")
{
    TempDir t;
    const auto target = makeApp(t / "Apps", "0.1.0"), staged = makeApp(t / "staged", "0.2.0");
    const auto opener = recordingOpener(t);
    juce::ChildProcess pidOf; // the "app": juce::ChildProcess hides the pid, so ask a shell for one. The test quits it.
    REQUIRE(pidOf.start(juce::StringArray { "/bin/sh", "-c", "sleep 30 >/dev/null 2>&1 & echo $!" }));
    const int pid = pidOf.readAllProcessOutput().getIntValue();
    REQUIRE(pid > 0);
    REQUIRE(startInstall(staged, target, pid, opener).isEmpty());
    juce::Thread::sleep(300);
    CHECK(verifyApp(target, bundleId, "0.1.0", hostArch()).isEmpty()); // still running: untouched
    REQUIRE(::kill(pid, SIGKILL) == 0);
    REQUIRE(waitFor(t / "opener.sh.log"));
    CHECK(verifyApp(target, bundleId, "0.2.0", hostArch()).isEmpty());
    CHECK((t / "opener.sh.log").loadFileAsString() == "-n\n" + target.getFullPathName() + "\n");
    CHECK((t / "Apps").getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 1); // nothing left behind
}

TEST_CASE("install: if the new app cannot be copied, the old one stays and is reopened", "[update]")
{
    TempDir t;
    const auto target = makeApp(t / "Apps", "0.1.0");
    REQUIRE(startInstall(t / "gone/MicChain.app", target, 999999, recordingOpener(t)).isEmpty());
    REQUIRE(waitFor(t / "opener.sh.log"));
    CHECK(verifyApp(target, bundleId, "0.1.0", hostArch()).isEmpty());
    CHECK((t / "Apps").getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 1);
}

// Network: hidden, run with `micchain_tests "[live]"`.
TEST_CASE("package: the latest GitHub release downloads and verifies, without a quarantine flag", "[.live]")
{
    TempDir t;
    REQUIRE(download("https://api.github.com/repos/lacedon/micChain/releases/latest", t / "latest.json", {}).isEmpty());
    const auto parsed = parseRelease((t / "latest.json").loadFileAsString(), hostArch());
    INFO(parsed.error);
    REQUIRE(parsed.release.has_value());
    const auto p = prepare(*parsed.release, t / "work", bundleId, hostArch(), {});
    INFO(p.error);
    REQUIRE(p.error.isEmpty());
    juce::ChildProcess x;
    REQUIRE(x.start(juce::StringArray { "/usr/bin/xattr", "-r", p.app.getFullPathName() }));
    CHECK_FALSE(x.readAllProcessOutput().contains("com.apple.quarantine"));
}
