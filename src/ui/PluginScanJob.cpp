#include "ui/PluginScanJob.h"
namespace micchain
{
PluginScanJob::PluginScanJob(juce::KnownPluginList& l, PluginScanner& s, juce::File f) : list(l), scanner(s), file(f) {}

PluginScanJob::~PluginScanJob()
{
    cancel = true;
    if (worker.joinable()) worker.join(); // at most one helper run (scanner timeout) of delay
    *alive = false;                       // drop any queued completion callbacks
}

void PluginScanJob::setStatus(const juce::String& s)
{
    text = s;
    if (onStatus) onStatus(s);
}

bool PluginScanJob::start()
{
    if (scanning) return false;
    if (worker.joinable()) worker.join();
    scanning = true; cancel = false;
    setStatus(juce::String::fromUTF8("Scanning\xe2\x80\xa6"));
    worker = std::thread([this, a = alive]
    {
        auto failed = std::make_shared<juce::StringArray>();
        const bool ran = scanner.scan(list, *failed, [this] { return cancel.load(); }, [this, a](int d, int t)
        {
            juce::MessageManager::callAsync([this, a, d, t] { if (*a && scanning) setStatus(juce::String::fromUTF8("Scanning\xe2\x80\xa6 ") + juce::String(d) + "/" + juce::String(t)); });
        });
        if (cancel) return;
        juce::MessageManager::callAsync([this, a, failed, ran]
        {
            if (!*a) return;
            scanning = false;
            if (!ran) { setStatus("The plugin scanner could not start. Reinstall MicChain, then scan again."); return; }
            auto result = "Found " + juce::String(list.getNumTypes()) + " plugins, " + juce::String(failed->size()) + " failed";
            const bool saved = saveKnownPlugins(list, file);
            if (!saved) result << ". The list could not be saved.";
            setStatus(result);
            if (!saved && onError)
                onError("Could not save the list of scanned plugins. Check the free disk space, and that the files are not locked or read-only in "
                        + file.getParentDirectory().getFullPathName() + ".\n\nThe found plugins work until you quit MicChain. Once this is fixed, scan again.");
        });
    });
    return true;
}
}
