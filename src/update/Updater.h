#pragma once
#include <atomic>
#include <memory>
#include <juce_events/juce_events.h>
#include "update/UpdatePackage.h"

namespace micchain::update
{
// When to look for a release, what to offer and what a click does. Lives on the message thread; network and file work goes through
// hooks.runInBackground, results come back through hooks.postToMain. Dialogs and the swap itself are hooks too.
class Updater
{
public:
    enum class State { idle, available, downloading, ready }; // checking is tracked apart: it does not change what is offered

    struct Config
    {
        juce::String currentVersion, arch, bundleId, feedUrl;
        bool allowLocalFeed = false;
        juce::File appBundle, workDir, downloadsDir;
    };
    struct Hooks
    {
        std::function<void(std::function<void()>)> runInBackground, postToMain;
        std::function<bool()> autoCheckEnabled;
        std::function<void(const juce::String& version, std::function<void()> restart)> confirmRestart;
        std::function<void(const juce::String&)> showInfo;
        std::function<void(const juce::File&)> reveal;
        std::function<juce::String(const juce::File& stagedApp)> installAndQuit; // error text if the installer did not start
    };
    Updater(Config, Hooks);
    ~Updater(); // cancels a running download; late results are dropped

    void tick(juce::int64 nowMs); // call now and then: checks at launch, then daily (an hour after a failure)
    void check(bool manual);      // manual: report "up to date" and errors
    void start();                 // the "Update to vX.Y.Z" click

    State state() const { return current; }
    bool canStart() const { return current == State::available || current == State::ready; }
    juce::String menuLabel() const; // empty when there is nothing to show

    std::function<void()> onChanged;

private:
    void checked(const juce::String& error, const std::optional<Release>&);
    void prepared(const Prepared&);
    void askToRestart();
    void restart();
    void fallBackToDownloads(const juce::File& zip, const juce::String& reason);
    void setState(State);
    void changed() { if (onChanged) onChanged(); }

    const Config config;
    const Hooks hooks;
    State current = State::idle;
    Release release;
    juce::File staged;
    bool checking = false, reportCheck = false;
    juce::int64 now = 0, nextCheck = 0;
    int percent = 0;
    std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
    JUCE_DECLARE_WEAK_REFERENCEABLE(Updater)
};
}
