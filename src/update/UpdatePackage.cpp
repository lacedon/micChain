#include "update/UpdatePackage.h"
#include <unistd.h>
#include <juce_cryptography/juce_cryptography.h>
#include "platform/mac/BundleOps.h"

namespace micchain::update
{
namespace
{
// $1 pid to wait for, $2 new app, $3 app to replace, $4 opener. The new copy is made next to the target first, so the swap is two renames.
const char* const installScript = R"sh(
i=0
while kill -0 "$1" 2>/dev/null; do
  i=$((i+1)); [ "$i" -gt 300 ] && exit 1
  sleep 0.2
done
staging="$3.new-$$"
backup="$3.old-$$"
if /usr/bin/ditto "$2" "$staging" && mv "$3" "$backup"; then
  if mv "$staging" "$3"; then rm -rf "$backup"; else mv "$backup" "$3"; fi
fi
rm -rf "$staging"
"$4" -n "$3"
)sh";
}

bool runTool(const juce::StringArray& args)
{
    if (args[0].isEmpty()) return false; // the shell would succeed at running nothing
    juce::ChildProcess p;
    // Success is not 0: JUCE also reports 0 for a child that died from a signal. The shell reports that as a failure.
    juce::StringArray wrapped { "/bin/sh", "-c", "\"$@\" && exit 10; exit 1", "sh" };
    wrapped.addArray(args);
    if (!p.start(wrapped)) return false;
    p.readAllProcessOutput();
    return p.waitForProcessToFinish(120000) && p.getExitCode() == 10;
}

juce::String download(const juce::String& address, const juce::File& dest, const Progress& progress)
{
    const juce::URL url(address);
    std::unique_ptr<juce::InputStream> in;
    int status = 200;
    if (url.isLocalFile()) in = url.getLocalFile().createInputStream();
    else in = url.createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                                       .withConnectionTimeoutMs(30000)
                                       .withExtraHeaders("User-Agent: MicChain")
                                       .withStatusCode(&status));
    if (in == nullptr || status != 200)
        return "Download failed" + (status != 200 ? " (HTTP " + juce::String(status) + ")" : juce::String()) + ": " + address;

    dest.deleteFile();
    juce::FileOutputStream out(dest);
    if (!out.openedOk()) return "Cannot write " + dest.getFullPathName();
    const auto total = in->getTotalLength();
    juce::HeapBlock<char> buffer(65536);
    juce::int64 done = 0;
    for (;;)
    {
        const auto n = in->read(buffer.get(), 65536);
        if (n <= 0) break;
        if (!out.write(buffer.get(), (size_t) n)) return "Cannot write " + dest.getFullPathName();
        done += n;
        if (progress && total > 0 && !progress(juce::jmin(1.0, (double) done / (double) total))) return "Cancelled.";
    }
    out.flush();
    if (done == 0 || (total > 0 && done < total)) return "Download was incomplete: " + address;
    return {};
}

Prepared prepare(const Release& r, const juce::File& workDir, const juce::String& bundleId, const juce::String& arch, const Progress& progress)
{
    Prepared p;
    workDir.deleteRecursively();
    if (!workDir.createDirectory()) return { {}, {}, "Cannot create " + workDir.getFullPathName() };

    const auto sums = workDir.getChildFile("SHA256SUMS.txt");
    p.zip = workDir.getChildFile(r.zipName);
    // progress is the zip's; the checksum file only honours a cancel
    p.error = download(r.sumsUrl, sums, [&](double) { return !progress || progress(0.0); });
    if (p.error.isEmpty()) p.error = download(r.zipUrl, p.zip, progress);
    if (p.error.isNotEmpty()) return p;

    const auto expected = checksumFor(sums.loadFileAsString(), r.zipName);
    if (expected.isEmpty() || juce::SHA256(p.zip).toHexString() != expected)
    {
        p.error = "The download does not match the release checksum.";
        return p;
    }
    const auto unpacked = workDir.getChildFile("unpacked");
    // ditto (not juce::ZipFile) keeps permissions and symlinks, which the signature depends on
    if (!runTool({ "/usr/bin/ditto", "-x", "-k", p.zip.getFullPathName(), unpacked.getFullPathName() }))
    {
        p.error = "The download could not be unpacked.";
        return p;
    }
    const auto app = unpacked.getChildFile("MicChain.app");
    p.error = verifyApp(app, bundleId, r.version, arch);
    if (p.error.isEmpty()) p.app = app;
    return p;
}

juce::String verifyApp(const juce::File& app, const juce::String& bundleId, const juce::String& version, const juce::String& arch)
{
    const auto info = mac::readBundleInfo(app);
    if (info.bundleId != bundleId) return "The download is not MicChain (bundle id \"" + info.bundleId + "\").";
    if (info.version != version) return "The download is version " + info.version + ", not " + version + ".";
    if (!info.architectures.contains(arch)) return "The download does not run on this Mac (" + arch + ").";
    if (!runTool({ "/usr/bin/codesign", "--verify", "--deep", "--strict", app.getFullPathName() }))
        return "The code signature of the download is not valid.";
    return {};
}

juce::String whyCannotReplace(const juce::File& app)
{
    if (app.getFullPathName().contains("/AppTranslocation/"))
        return "macOS is running MicChain from a temporary read-only location. Move it to Applications and open it from there.";
    if (!app.isDirectory() || !app.hasFileExtension("app")) return "MicChain is not running from an app bundle.";
    if (mac::isOnReadOnlyVolume(app)) return "MicChain is on a read-only volume.";
    for (const auto& f : { app.getParentDirectory(), app })
        if (::access(f.getFullPathName().toRawUTF8(), W_OK) != 0) return "You do not have permission to change " + f.getFullPathName() + ".";
    return {};
}

juce::String startInstall(const juce::File& staged, const juce::File& target, int pid, const juce::File& opener)
{
    const bool started = mac::launchDetached({ "/bin/sh", "-c", installScript, "micchain-update", juce::String(pid),
                                               staged.getFullPathName(), target.getFullPathName(), opener.getFullPathName() });
    return started ? juce::String() : juce::String("The installer could not be started.");
}
}
