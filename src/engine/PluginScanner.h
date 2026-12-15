#pragma once
#include <functional>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>

namespace micchain
{
struct ScanResult
{
    enum class Status { Ok, Crashed, TimedOut };
    Status status = Status::Crashed;
    std::vector<juce::PluginDescription> types;
};

struct ScanCandidate { juce::String format, id; }; // format: "AudioUnit" | "VST3"

// Scans plugins out of process (one helper run per candidate) so a crashing plugin can't kill the app.
class PluginScanner
{
public:
    using Runner = std::function<ScanResult(const juce::String& format, const juce::String& id)>;
    using CandidateProvider = std::function<std::vector<ScanCandidate>()>;

    PluginScanner(juce::File scannerExe, int timeoutMs);
    void setRunner(Runner);                      // default: runs the helper via juce::ChildProcess
    void setCandidateProvider(CandidateProvider); // default: AU + VST3 default locations
    // Merges successes into `list`; crash/timeout/non-zero ids go to `failed` and list's blacklist (skipped next time).
    void scan(juce::KnownPluginList& list, juce::StringArray& failed, std::function<bool()> shouldCancel,
              std::function<void(int done, int total)> progress = {}); // progress after each candidate (done 1..total); called on the scanning thread

    static std::vector<ScanCandidate> defaultCandidates();
    ScanResult runHelper(const juce::String& format, const juce::String& id) const;
private:
    juce::File exe; int timeout; Runner runner; CandidateProvider provider; std::function<bool()> cancelFn;
};

bool saveKnownPlugins(const juce::KnownPluginList&, const juce::File&);
bool loadKnownPlugins(juce::KnownPluginList&, const juce::File&);
}
