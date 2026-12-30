#pragma once
#include <juce_events/juce_events.h>
#include "PresetFile.h"

namespace micchain
{
// https only. `allowLocalHttp` is for the tests' server on this computer.
bool isAllowedLink(const juce::String& link, bool allowLocalHttp = false);
ImportedPreset presetFromResponse(int status, juce::InputStream&, const std::function<bool()>& cancelled = {});

// Loads a preset from a link without blocking the message thread. All members are for the message thread.
class PresetLink : private juce::Timer
{
public:
    struct Limits { int connectMs = 30000, totalMs = 120000, redirects = 5; bool allowLocalHttp = false; };
    PresetLink() : PresetLink(Limits()) {}
    explicit PresetLink(Limits);
    ~PresetLink() override; // cancels, and waits for the threads
    // `done` is called later on the message thread, once, unless cancel(), another load() or the destructor comes first.
    void load(const juce::String& link, std::function<void(ImportedPreset)> done);
    void cancel(); // returns at once
private:
    struct Job; // one link and its thread
    void timerCallback() override;
    const Limits limits;
    // A cancelled job stays until its thread has ended: a file that is being parsed cannot be interrupted.
    std::vector<std::unique_ptr<Job>> jobs;
    std::function<void(ImportedPreset)> done; // for jobs.back(); empty once that one is not wanted
};
}
