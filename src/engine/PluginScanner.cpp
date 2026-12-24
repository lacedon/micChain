#include "PluginScanner.h"
#include "PluginNode.h"
#include "persistence/PresetStore.h"
namespace micchain
{
PluginScanner::PluginScanner(juce::File e, int t) : exe(std::move(e)), timeout(t) {}
void PluginScanner::setRunner(Runner r) { runner = std::move(r); }
void PluginScanner::setCandidateProvider(CandidateProvider p) { provider = std::move(p); }

std::vector<ScanCandidate> PluginScanner::defaultCandidates()
{
    std::vector<ScanCandidate> c;
    juce::AudioUnitPluginFormat au;
    for (auto& s : au.searchPathsForPlugins(juce::FileSearchPath(), true, true)) c.push_back({"AudioUnit", s});
    juce::VST3PluginFormat vst3;
    for (auto& s : vst3.searchPathsForPlugins(vst3.getDefaultLocationsToSearch(), true, true)) c.push_back({"VST3", s});
    return c;
}

// JUCE's kill() does not reap. Bounded: quitting waits for the scan thread.
static void killAndReap(juce::ChildProcess& p) { p.kill(); p.waitForProcessToFinish(1000); }

ScanResult PluginScanner::runHelper(const juce::String& format, const juce::String& id) const
{
    ScanResult r;
    auto out = juce::File::createTempFile(".xml");
    juce::ChildProcess p;
    // No output flags: nobody reads the pipe, so a plugin that prints a lot would block until the timeout.
    if (!p.start(juce::StringArray{exe.getFullPathName(), "--format", format, "--id", id, "--out", out.getFullPathName()}, 0))
        return r;
    // Wait in short slices so a cancel (app quit) kills the child promptly instead of waiting out the full timeout.
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeout;
    // No isRunning() here: once the child is reaped, another call resets JUCE's exit code to 0.
    while (!p.waitForProcessToFinish(50))
    {
        if (cancelFn && cancelFn()) { killAndReap(p); out.deleteFile(); return r; }
        if (juce::Time::getMillisecondCounter() >= deadline) { killAndReap(p); out.deleteFile(); r.status = ScanResult::Status::TimedOut; return r; }
    }
    // Success is not 0: JUCE also reports 0 for a child that died from a signal.
    if (p.getExitCode() == 10) // tools/scanner/main.cpp: result written
        if (auto xml = juce::XmlDocument::parse(out))
        {
            for (auto* e : xml->getChildIterator()) { juce::PluginDescription d; if (d.loadFromXml(*e)) r.types.push_back(d); }
            if (!r.types.empty()) r.status = ScanResult::Status::Ok;
        }
    out.deleteFile();
    return r;
}

bool PluginScanner::helperRuns() const
{
    juce::ChildProcess p;
    if (!exe.existsAsFile() || !p.start(juce::StringArray{exe.getFullPathName()}, 0)) return false;
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeout;
    // No isRunning() here: once the child is reaped, another call resets JUCE's exit code to 0.
    while (!p.waitForProcessToFinish(50))
        if ((cancelFn && cancelFn()) || juce::Time::getMillisecondCounter() >= deadline) { killAndReap(p); return false; }
    return p.getExitCode() == 2; // tools/scanner/main.cpp: missing arguments
}

bool PluginScanner::scan(juce::KnownPluginList& list, juce::StringArray& failed, std::function<bool()> shouldCancel, std::function<void(int, int)> progress)
{
    auto cands = provider ? provider() : defaultCandidates();
    cancelFn = shouldCancel;
    if (!runner && !helperRuns()) return false;
    int done = 0;
    for (auto& c : cands)
    {
        if (shouldCancel && shouldCancel()) return true;
        auto r = runner ? runner(c.format, c.id) : runHelper(c.format, c.id);
        if (shouldCancel && shouldCancel()) return true; // a cancelled run is not a crash: not a failure
        if (r.status == ScanResult::Status::Ok) { for (auto& t : r.types) if (isUsableEffect(t)) list.addType(t); }
        else failed.add(c.id);
        if (progress) progress(++done, (int) cands.size());
    }
    list.clearBlacklistedFiles();
    for (auto& id : failed) list.addToBlacklist(id);
    return true;
}

juce::String failedPluginName(const juce::String& id)
{
    if (juce::File::isAbsolutePath(id)) return juce::File(id).getFileNameWithoutExtension() + " (VST3)";
    return juce::AudioUnitPluginFormat().getNameOfPluginFromIdentifier(id) + " (AU)";
}

bool saveKnownPlugins(const juce::KnownPluginList& l, const juce::File& f)
{
    auto xml = l.createXml();
    if (!xml) return false;
    const auto text = xml->toString();
    return writeWhole(f, text.toRawUTF8(), text.getNumBytesAsUTF8());
}

bool loadKnownPlugins(juce::KnownPluginList& l, const juce::File& f)
{
    auto xml = juce::XmlDocument::parse(f);
    if (!xml) return false;
    l.recreateFromXml(*xml);
    // addType inserts at the front, so a plain reload reverses the order; reload reversed to keep it stable
    juce::Array<juce::PluginDescription> t(l.getTypes());
    l.clear();
    for (auto& d : t) l.addType(d);
    return true;
}
}
