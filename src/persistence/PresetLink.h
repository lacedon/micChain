#pragma once
#include <juce_events/juce_events.h>
#include "PresetFile.h"

namespace micchain
{
// https only. `allowLocalHttp` is for the tests' server on this computer.
bool isAllowedLink(const juce::String& link, bool allowLocalHttp = false);
ImportedPreset presetFromResponse(int status, juce::InputStream&);

// Loads a preset from a link without blocking the message thread. All members are for the message thread.
class PresetLink : private juce::Thread, private juce::Timer, private juce::AsyncUpdater
{
public:
    struct Limits { int connectMs = 30000, totalMs = 120000, redirects = 5; bool allowLocalHttp = false; };
    PresetLink() : PresetLink(Limits()) {}
    explicit PresetLink(Limits);
    ~PresetLink() override; // cancels, and waits for the thread
    // `done` is called later on the message thread, once, unless another load() or the destructor comes first.
    void load(const juce::String& link, std::function<void(ImportedPreset)> done);
private:
    void run() override;
    void timerCallback() override;
    void handleAsyncUpdate() override;
    ImportedPreset fetch();
    void cancelStream();
    void stop();
    const Limits limits;
    juce::String link;
    std::function<void(ImportedPreset)> done;
    ImportedPreset result;
    std::atomic<bool> timedOut { false };
    juce::CriticalSection streamLock;
    std::shared_ptr<juce::WebInputStream> stream; // under streamLock
};
}
