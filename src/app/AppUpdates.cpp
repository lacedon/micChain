#include "app/AppUpdates.h"
#include <unistd.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace
{
juce::String debugEnv([[maybe_unused]] const char* name)
{
#if JUCE_DEBUG
    return juce::SystemStats::getEnvironmentVariable(name, {});
#else
    return {};
#endif
}

void showDialog(const juce::MessageBoxOptions& options, std::function<void(int)> done)
{
    juce::Process::makeForegroundProcess(); // the request may come from the status item with the window closed
    juce::AlertWindow::showAsync(options.withTitle("MicChain"), std::move(done));
}
}

AppUpdates::AppUpdates(const juce::File& appDataDir, std::function<bool()> autoCheckEnabled, std::function<void()> onChanged)
{
    using micchain::update::Updater;
    const auto feed = debugEnv("MICCHAIN_UPDATE_FEED");
    const auto opener = debugEnv("MICCHAIN_UPDATE_OPENER");
    const bool autoInstall = debugEnv("MICCHAIN_UPDATE_AUTOINSTALL").isNotEmpty();

    Updater::Config c;
    c.currentVersion = JUCE_APPLICATION_VERSION_STRING;
#if defined(__arm64__)
    c.arch = "arm64";
#else
    c.arch = "x86_64";
#endif
    c.bundleId = "com.lacedon.micchain.app";
    c.feedUrl = feed.isNotEmpty() ? feed : juce::String("https://api.github.com/repos/lacedon/micChain/releases/latest");
    c.allowLocalFeed = feed.isNotEmpty();
    c.appBundle = juce::File::getSpecialLocation(juce::File::currentApplicationFile);
    c.workDir = appDataDir.getChildFile("updates");
    c.downloadsDir = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads");
    c.workDir.deleteRecursively(); // left over from the last update

    Updater::Hooks h;
    h.runInBackground = [this](std::function<void()> job) { pool.addJob(std::move(job)); };
    h.postToMain = [](std::function<void()> f) { juce::MessageManager::callAsync(std::move(f)); };
    h.autoCheckEnabled = std::move(autoCheckEnabled);
    h.confirmRestart = [autoInstall](const juce::String& version, std::function<void()> onYes)
    {
        if (autoInstall) { onYes(); return; }
        showDialog(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon)
                       .withMessage("MicChain v" + version + " is ready. Restart now? The audio stops for a few seconds.")
                       .withButton("Restart").withButton("Later"),
                   [yes = std::move(onYes)](int r) { if (r == 1) yes(); });
    };
    h.showInfo = [](const juce::String& text)
    {
        showDialog(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon).withMessage(text).withButton("OK"), nullptr);
    };
    h.reveal = [](const juce::File& f) { f.revealToUser(); };
    h.installAndQuit = [target = c.appBundle, opener](const juce::File& staged)
    {
        const auto error = micchain::update::startInstall(staged, target, (int) getpid(),
                                                          juce::File(opener.isNotEmpty() ? opener : juce::String("/usr/bin/open")));
        if (error.isEmpty()) juce::JUCEApplicationBase::quit(); // the normal shutdown: chain saved, devices released
        return error;
    };

    updater = std::make_unique<Updater>(c, std::move(h));
    updater->onChanged = [this, autoInstall, notify = std::move(onChanged)]
    {
        notify();
        if (autoInstall && updater->state() == Updater::State::available)
            juce::MessageManager::callAsync([this] { updater->start(); });
    };
}
