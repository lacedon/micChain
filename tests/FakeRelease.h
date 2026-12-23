// Small ad-hoc signed .app bundles and a file: "release" made of them, for the updater tests.
#pragma once
#include <catch2/catch_test_macros.hpp>
#include <juce_cryptography/juce_cryptography.h>
#include "update/UpdateLogic.h"

namespace fakerelease
{
struct TempDir
{
    // spaces and parentheses on purpose: paths like that must survive the shell steps
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("micchain update (test)", "", false);
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File operator/(const juce::String& s) const { return dir.getChildFile(s); }
};

inline juce::String hostArch()
{
#if defined(__arm64__)
    return "arm64";
#else
    return "x86_64";
#endif
}

inline void run(const juce::StringArray& args)
{
    juce::ChildProcess p;
    REQUIRE(p.start(args));
    const auto out = p.readAllProcessOutput();
    p.waitForProcessToFinish(30000);
    INFO(args.joinIntoString(" ") << "\n" << out);
    REQUIRE(p.getExitCode() == 0);
}

inline juce::File makeApp(const juce::File& parent, const juce::String& version, const juce::String& bundleId = "com.lacedon.micchain.app")
{
    const auto app = parent.getChildFile("MicChain.app");
    const auto exe = app.getChildFile("Contents/MacOS/MicChain");
    exe.getParentDirectory().createDirectory();
    REQUIRE(juce::File(MICCHAIN_SCANNER_PATH).copyFileTo(exe)); // any native Mach-O will do
    exe.setExecutePermission(true);
    app.getChildFile("Contents/Info.plist").replaceWithText(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict>"
        "<key>CFBundleExecutable</key><string>MicChain</string><key>CFBundlePackageType</key><string>APPL</string>"
        "<key>CFBundleIdentifier</key><string>" + bundleId + "</string>"
        "<key>CFBundleShortVersionString</key><string>" + version + "</string></dict></plist>");
    run({ "/usr/bin/codesign", "--force", "--deep", "-s", "-", app.getFullPathName() });
    return app;
}

// Zips `app` and writes the checksum file next to it; returns the release that points at them.
inline micchain::update::Release publish(const juce::File& folder, const juce::File& app, const juce::String& version)
{
    folder.createDirectory();
    micchain::update::Release r;
    r.version = version;
    r.zipName = "MicChain-" + version + "-macOS-" + hostArch() + ".zip";
    const auto zip = folder.getChildFile(r.zipName), sums = folder.getChildFile("SHA256SUMS.txt");
    run({ "/usr/bin/ditto", "-c", "-k", "--keepParent", app.getFullPathName(), zip.getFullPathName() });
    sums.replaceWithText(juce::SHA256(zip).toHexString() + "  " + r.zipName + "\n");
    r.zipUrl = juce::URL(zip).toString(false);
    r.sumsUrl = juce::URL(sums).toString(false);
    return r;
}
}
