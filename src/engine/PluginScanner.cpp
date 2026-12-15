#include "PluginScanner.h"
#include "PluginNode.h"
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

ScanResult PluginScanner::runHelper(const juce::String& format, const juce::String& id) const
{
    ScanResult r;
    auto out = juce::File::createTempFile(".xml");
    juce::ChildProcess p;
    if (!p.start(juce::StringArray{exe.getFullPathName(), "--format", format, "--id", id, "--out", out.getFullPathName()}))
        return r;
    // Wait in short slices so a cancel (app quit) kills the child promptly instead of waiting out the full timeout.
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeout;
    while (p.isRunning())
    {
        if (cancelFn && cancelFn()) { p.kill(); out.deleteFile(); return r; }
        if (juce::Time::getMillisecondCounter() >= deadline) { p.kill(); out.deleteFile(); r.status = ScanResult::Status::TimedOut; return r; }
        p.waitForProcessToFinish(50);
    }
    if (p.getExitCode() == 0)
        if (auto xml = juce::XmlDocument::parse(out))
        {
            for (auto* e : xml->getChildIterator()) { juce::PluginDescription d; if (d.loadFromXml(*e)) r.types.push_back(d); }
            if (!r.types.empty()) r.status = ScanResult::Status::Ok;
        }
    out.deleteFile();
    return r;
}

void PluginScanner::scan(juce::KnownPluginList& list, juce::StringArray& failed, std::function<bool()> shouldCancel, std::function<void(int, int)> progress)
{
    auto cands = provider ? provider() : defaultCandidates();
    cancelFn = shouldCancel;
    int done = 0;
    for (auto& c : cands)
    {
        if (shouldCancel && shouldCancel()) return;
        if (!list.getBlacklistedFiles().contains(c.id))
        {
            auto r = runner ? runner(c.format, c.id) : runHelper(c.format, c.id);
            if (shouldCancel && shouldCancel()) return; // a cancelled run is not a crash: don't blacklist
            if (r.status == ScanResult::Status::Ok) { for (auto& t : r.types) if (isUsableEffect(t)) list.addType(t); }
            else { failed.add(c.id); list.addToBlacklist(c.id); }
        }
        if (progress) progress(++done, (int) cands.size());
    }
}

bool saveKnownPlugins(const juce::KnownPluginList& l, const juce::File& f)
{
    auto xml = l.createXml();
    if (!xml) return false;
    juce::TemporaryFile tmp(f);
    return xml->writeTo(tmp.getFile()) && tmp.overwriteTargetFileWithTemporary();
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
