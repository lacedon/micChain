#pragma once
#include <memory>
#include "update/Updater.h"

// The Updater wired to the real app: a background thread, the dialogs, Finder and the installer.
// Debug builds only, for testing against a locally built release:
//   MICCHAIN_UPDATE_FEED         URL of a "latest release" JSON (file: links allowed)
//   MICCHAIN_UPDATE_OPENER       run instead of /usr/bin/open to relaunch
//   MICCHAIN_UPDATE_AUTOINSTALL  download and restart without clicks
class AppUpdates
{
public:
    AppUpdates(const juce::File& appDataDir, std::function<bool()> autoCheckEnabled, std::function<void()> onChanged);

    void tick() { updater->tick(juce::Time::currentTimeMillis()); }
    void check() { updater->check(true); }
    void start() { updater->start(); }
    juce::String menuLabel() const { return updater->menuLabel(); }
    bool canStart() const { return updater->canStart(); }

private:
    juce::ThreadPool pool { 1 };
    std::unique_ptr<micchain::update::Updater> updater; // after pool: destroyed first, which cancels the running job
};
