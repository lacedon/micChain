#include "update/Updater.h"

namespace micchain::update
{
namespace
{
constexpr juce::int64 hourMs = 3600 * 1000, dayMs = 24 * hourMs;
}

Updater::Updater(Config c, Hooks h) : config(std::move(c)), hooks(std::move(h)) {}
Updater::~Updater() { cancelled->store(true); }

juce::String Updater::menuLabel() const
{
    if (current == State::downloading) return "Downloading update... " + juce::String(percent) + "%";
    return canStart() ? "Update to v" + release.version : juce::String();
}

void Updater::setState(State s)
{
    current = s;
    changed();
}

void Updater::tick(juce::int64 nowMs)
{
    now = nowMs;
    if (now < nextCheck || checking || current == State::downloading || current == State::ready) return;
    if (!isStableVersion(config.currentVersion) || !hooks.autoCheckEnabled()) return;
    check(false);
}

void Updater::check(bool manual)
{
    if (current == State::downloading) { if (manual) hooks.showInfo("The update is already downloading."); return; }
    if (current == State::ready)
    {
        if (manual) hooks.showInfo("MicChain v" + release.version + " is downloaded. Choose \"" + menuLabel() + "\" to restart into it.");
        return;
    }
    reportCheck = reportCheck || manual;
    if (checking) return;
    checking = true;
    nextCheck = now + dayMs;

    // the job must not touch `this`: it may outlive it
    hooks.runInBackground([weak = juce::WeakReference<Updater>(this), stop = cancelled, post = hooks.postToMain, c = config]
    {
        const auto file = c.workDir.getSiblingFile(c.workDir.getFileName() + "-latest.json");
        file.getParentDirectory().createDirectory();
        ParsedRelease result;
        result.error = download(c.feedUrl, file, [stop](double) { return !stop->load(); });
        if (result.error.isEmpty()) result = parseRelease(file.loadFileAsString(), c.arch, c.allowLocalFeed);
        file.deleteFile();
        post([weak, result] { if (weak != nullptr) weak->checked(result.error, result.release); });
    });
}

void Updater::checked(const juce::String& error, const std::optional<Release>& found)
{
    checking = false;
    const bool manual = std::exchange(reportCheck, false);
    if (current == State::downloading || current == State::ready) return; // the user started meanwhile: what they chose stands
    if (!found.has_value())
    {
        nextCheck = now + hourMs;
        if (manual) hooks.showInfo("The update check failed.\n" + error);
        return;
    }
    if (!isNewer(found->version, config.currentVersion))
    {
        setState(State::idle);
        if (manual) hooks.showInfo("MicChain v" + config.currentVersion + " is up to date.");
        return;
    }
    release = *found;
    setState(State::available);
    if (manual) hooks.showInfo("MicChain v" + release.version + " is available. Choose \"" + menuLabel() + "\" to install it.");
}

void Updater::start()
{
    if (current == State::ready) { askToRestart(); return; }
    if (current != State::available) return;
    percent = 0;
    setState(State::downloading);

    hooks.runInBackground([weak = juce::WeakReference<Updater>(this), stop = cancelled, post = hooks.postToMain, c = config, r = release]
    {
        int sent = 0;
        const auto result = prepare(r, c.workDir, c.bundleId, c.arch, [&](double p)
        {
            const int value = (int) (p * 100.0);
            if (value != sent)
            {
                sent = value;
                post([weak, value] { if (weak != nullptr && weak->current == State::downloading) { weak->percent = value; weak->changed(); } });
            }
            return !stop->load();
        });
        post([weak, result] { if (weak != nullptr) weak->prepared(result); });
    });
}

void Updater::prepared(const Prepared& p)
{
    if (p.error.isNotEmpty())
    {
        setState(State::available);
        hooks.showInfo("The update failed.\n" + p.error);
        return;
    }
    const auto reason = whyCannotReplace(config.appBundle);
    if (reason.isNotEmpty()) { fallBackToDownloads(p.zip, reason); return; }
    staged = p.app;
    setState(State::ready);
    askToRestart();
}

void Updater::fallBackToDownloads(const juce::File& zip, const juce::String& reason)
{
    config.downloadsDir.createDirectory();
    const auto copy = config.downloadsDir.getChildFile(zip.getFileName()).getNonexistentSibling(false);
    const bool saved = zip.copyFileTo(copy);
    setState(State::available);
    if (saved) hooks.reveal(copy);
    hooks.showInfo("MicChain cannot update itself. " + reason + "\n"
                   + (saved ? "The new version is in your Downloads folder: unzip it and replace the app."
                            : "Download the new version from the GitHub releases page."));
}

void Updater::askToRestart()
{
    hooks.confirmRestart(release.version, [weak = juce::WeakReference<Updater>(this)] { if (weak != nullptr) weak->restart(); });
}

void Updater::restart()
{
    if (current != State::ready) return;
    // the staged copy sits on disk until the user says yes: check it again
    const auto error = verifyApp(staged, config.bundleId, release.version, config.arch);
    if (error.isNotEmpty())
    {
        setState(State::available);
        hooks.showInfo("The downloaded update is no longer usable. Choose \"" + menuLabel() + "\" to download it again.");
        return;
    }
    const auto failed = hooks.installAndQuit(staged);
    if (failed.isNotEmpty()) hooks.showInfo("The update failed.\n" + failed);
}
}
