#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include "engine/PluginScanner.h"

namespace micchain
{
// Runs PluginScanner::scan on a background thread; completion is handled on the message thread.
// Header button: disabled while isScanning(); label shows status().
class PluginScanJob
{
public:
    PluginScanJob(juce::KnownPluginList&, PluginScanner&, juce::File pluginsXml);
    ~PluginScanJob();
    // Message thread. False (nothing started) if already scanning. Synchronously sets status "Scanning…" and calls onStatus.
    bool start();
    bool isScanning() const { return scanning; }
    const juce::String& status() const { return text; }
    // Message thread, called on every status change. Progress: "Scanning… n/m"; done: "Found N plugins, K failed"
    // (N = list.getNumTypes(), K = failed ids) after saving the list to pluginsXml (if that failed, ". The list could not be saved." follows); isScanning() is false by then. A helper that cannot run: an error text, nothing saved.
    std::function<void(const juce::String&)> onStatus;
    std::function<void(const juce::String&)> onError; // message thread, once per scan whose list could not be saved
private:
    juce::KnownPluginList& list; PluginScanner& scanner; juce::File file;
    void setStatus(const juce::String&);
    bool scanning = false; juce::String text;
    std::atomic<bool> cancel { false };
    std::shared_ptr<bool> alive = std::make_shared<bool>(true); // read on message thread only
    std::thread worker;
};
}
