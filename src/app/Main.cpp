#include "MainWindow.h"
#include "MenuBar.h"
#include "AppMenu.h"
#include "AppUpdates.h"
#include "Cli.h"
#include "platform/CommandPort.h"
#include "platform/mac/StatusItem.h"
#include "platform/mac/HotKey.h"
#include "platform/mac/LoginItem.h"
#include "platform/mac/DeviceWatcher.h"
#include "platform/mac/BlackHoleConsumers.h"
#include "engine/AutoListen.h"
#include <cstdlib>
#include <unistd.h>
#include "engine/DeviceDecision.h"
#include "engine/DeviceSetup.h"
#include "engine/ChainController.h"
#include "engine/Engine.h"
#include "engine/Latency.h"
#include "engine/PluginNode.h"
#include "engine/PluginScanner.h"
#include "nodes/BuiltInNodes.h"
#include "persistence/AutoSaver.h"
#include "persistence/ChainSerializer.h"
#include "ui/MicChainLookAndFeel.h"

static const char* const cliPortName = MICCHAIN_BUNDLE_ID ".cli";

class MicChainApp : public juce::JUCEApplication, private juce::Timer
{
public:
    const juce::String getApplicationName() override { return "MicChain"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }

    void initialise(const juce::String&) override
    {
        lookAndFeel = std::make_unique<micchain::MicChainLookAndFeel>();
        juce::LookAndFeel::setDefaultLookAndFeel(lookAndFeel.get()); // before any window is created
        const auto settingsProblem = settings.resetIfUnreadable(); // before anything reads or writes the settings
        setupAppMenu(); // applies the saved theme before the first window paints
        formats.addFormat(new juce::AudioUnitPluginFormat());
        formats.addFormat(new juce::VST3PluginFormat());
        micchain::loadKnownPlugins(knownPlugins, pluginsFile());
        registry = micchain::NodeRegistry::builtIn(); // copy: the shared built-in registry stays plugin-free
        registry.setFallback(micchain::makePluginFallback(knownPlugins, formats, &loadGuard));
        window = std::make_unique<MainWindow>(controller, registry, store, knownPlugins, scanner, pluginsFile());
        window->onRetryPlugin([this](const juce::String& typeId) { loadGuard.allow(typeId); });
        window->setLevelMeters(&engine.inputMeter(), &engine.outputMeter());
        statusText = "Starting...";
        engine.setMuted(settings.muted()); // before any audio, and before the window first reads it
        setupUpdates();
        setupHeader();
        applyStatus(start());
        watcher = std::make_unique<micchain::mac::DeviceWatcher>([this] { onDeviceEvent(); });
        if (autoOn()) startConsumerWatcher();
        if (aggregate != nullptr) watcher->watchSubDevices(micchain::mac::objectIdsForUids({ active.inputUid.toStdString(), active.sinkUid.toStdString() }));
        tray = std::make_unique<micchain::mac::StatusItem>([this] { return trayState(); },
                                                           [this](int id, juce::String preset) { onTrayChoice(id, preset); });
        tray->setMuted(engine.isMuted());
        hotKey = std::make_unique<micchain::mac::HotKey>([this] { setMuted(!engine.isMuted()); });
        shortcutRefused = !hotKey->set(settings.muteShortcut()); // the menu ticks Off, the saved choice is kept
        refreshAppMenu();
        startTimerHz(10);
        reportUnfinishedLoad();
        if (settingsProblem.isNotEmpty()) launchProblem = settingsProblem + (launchProblem.isNotEmpty() ? "\n\n" : "") + launchProblem;
        if (launchProblem.isNotEmpty()) window->showError(launchProblem);
        // last: no command may arrive before the chain is loaded
        commandPort = std::make_unique<micchain::platform::CommandPort>(cliPortName, micchain::maxRequestBytes, [this](juce::MemoryBlock request)
        {
            return micchain::answerCommand(std::move(request), engine.isBusy(), [this](const juce::StringArray& args, const juce::MemoryBlock& input)
            {
                using namespace micchain;
                return runCommand(args, input, window->body(), { mac::loginItemEnabled, mac::setLoginItemEnabled, mac::loginItemNeedsApproval,
                                                          [this] { return settings.problem(); } });
            });
        });
    }
    void shutdown() override
    {
        if (window == nullptr) std::_Exit(getApplicationReturnValue()); // a second quit from a plugin's event loop: all is saved, and JUCE would delete this object twice
        stopTimer();
        commandPort.reset(); // as the hot key below
        hotKey.reset(); // first: a press must not reach a window or status item that is being torn down
        tray.reset(); // before the window: its menu uses it, and a plugin closing below can run a message loop
        settings.retry(); // a mute state that could not be written
        if (autoSaver != nullptr) autoSaver->flush(); // before any plugin window closes: the process may end in there
        window->closePluginWindows(); // while all else still exists: a plugin can run a message loop here, and timers use the window
        juce::Desktop::getInstance().removeDarkModeSettingListener(&darkModeListener);
        updates.reset();
        juce::MenuBarModel::setMacMainMenu(nullptr);
        appMenu.reset();
        consumerWatcher.reset();
        window.reset(); // closes plugin editors and cancels any scan before the plugin instances / engine go away
        watcher.reset();
        if (autoSaver != nullptr) autoSaver->flush(); // again: a plugin can change its state while its window closes
        autoSaver.reset();
        closeDevice(); // not stop(): quitting must not wait
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr); // only an open alert may be left, and it falls back to JUCE's own; detach before freeing it
        lookAndFeel.reset();
    }

private:
    // Settings: a "Settings" menu bar item with Theme and Launch at Login. See AppMenu.
    void setupAppMenu()
    {
        micchain::AppMenu::Hooks h;
        h.osIsDark = [] { return juce::Desktop::getInstance().isDarkModeActive(); };
        h.loginEnabled = [] { return micchain::mac::loginItemEnabled(); };
        h.setLoginEnabled = [](bool on) { return micchain::mac::setLoginItemEnabled(on); };
        h.applyPalette = [this](const micchain::theme::Palette& p)
        {
            lookAndFeel->applyPalette(p);
            auto& desktop = juce::Desktop::getInstance();
            for (int i = 0; i < desktop.getNumComponents(); ++i)
                if (auto* c = desktop.getComponent(i)) c->sendLookAndFeelChange(); // windows, popups, tooltips
        };
        h.updateLabel = [this] { return updates != nullptr ? updates->menuLabel() : juce::String(); };
        h.updateEnabled = [this] { return updates != nullptr && updates->canStart(); };
        h.startUpdate = [this] { if (updates != nullptr) updates->start(); };
        h.checkForUpdates = [this] { if (updates != nullptr) updates->check(); };
        h.showError = MainWindow::Content::showAlert;
        // The menu is created before the hot key: until then nothing is registered.
        h.muteShortcut = [this] { return hotKey != nullptr ? hotKey->current() : micchain::MuteShortcut::off; };
        h.setMuteShortcut = [this](micchain::MuteShortcut s)
        {
            const bool ok = hotKey != nullptr && hotKey->set(s);
            if (ok) shortcutRefused = false;
            return ok;
        };
        appMenu = std::make_unique<micchain::AppMenu>(settings, std::move(h));
        // The Settings menu is a menu bar item of its own (next to the app menu); JUCE rebuilds it from the model when the items change.
        appMenu->onChanged = [this] { refreshAppMenu(); };
        darkModeListener.onChange = [this] { appMenu->osAppearanceChanged(); };
        juce::Desktop::getInstance().addDarkModeSettingListener(&darkModeListener);
        juce::MenuBarModel::setMacMainMenu(appMenu.get());
    }
    void refreshAppMenu() // async: it may be called from within the menu's own callback
    {
        juce::MessageManager::callAsync([safe = juce::WeakReference<MicChainApp>(this)] { if (safe != nullptr && safe->appMenu != nullptr) safe->appMenu->menuItemsChanged(); });
    }
    // Update checks, shown in the window's version label, the Settings menu and the status item. See AppUpdates.
    void setupUpdates()
    {
        updates = std::make_unique<AppUpdates>(store.currentFile().getParentDirectory(), [this] { return settings.autoCheckUpdates(); }, [this]
        {
            window->setUpdate(updates->menuLabel(), updates->canStart());
            refreshAppMenu();
        });
        window->onUpdateClicked([this] { updates->start(); });
    }
    struct DarkModeListener : juce::DarkModeSettingListener
    {
        void darkModeSettingChanged() override { if (onChange) onChange(); }
        std::function<void()> onChange;
    };

    void reportUnfinishedLoad()
    {
        auto names = loadGuard.unreported();
        if (names.isEmpty()) return;
        for (auto& name : names)
            for (auto& d : knownPlugins.getTypes())
                if ("plugin:" + d.createIdentifierString() == name) { name = d.name; break; }
        window->reportUnfinishedLoad(names);
        loadGuard.reported();
    }

    juce::File pluginsFile() const { return store.currentFile().getParentDirectory().getChildFile("plugins.xml"); }
    micchain::TrayState trayState()
    {
        micchain::TrayState s;
        s.status = running ? "Running" : trayStatus;
        s.presets = store.presetNames();
        s.currentPreset = window->currentPreset();
        s.saveFailing = saveProblem().isNotEmpty();
        s.muted = engine.isMuted();
        s.shortcutRefused = shortcutRefused;
        if (updates != nullptr) { s.updateLabel = updates->menuLabel(); s.updateEnabled = updates->canStart(); }
        return s;
    }
    void onTrayChoice(int id, const juce::String& preset)
    {
        using namespace micchain;
        if (id == TrayId::quit) quit();
        else if (id == TrayId::open) window->showWindow();
        else if (id == TrayId::mute) setMuted(!engine.isMuted());
        else if (id == TrayId::update) { if (updates != nullptr) updates->start(); }
        else if (preset.isNotEmpty() && presetsUsable()) window->loadPreset(preset);
    }
public:
    // For the monitor UI (T18b). Empty uid = no monitor. Rebuilds the aggregate if the device changed.
    void setMonitorDevice(const juce::String& uid)
    {
        monitorUid = uid;
        if (autoSaver != nullptr) autoSaver->setMonitorDeviceUid(uid);
        onUserChange();
    }
    void setMonitorGainDb(float db)
    {
        monitorDb = db;
        engine.setMonitorGain(juce::Decibels::decibelsToGain(db, -60.f)); // <= -60 dB = muted
        if (autoSaver != nullptr) autoSaver->setMonitorGainDb(db);
    }

private:
    // The one way mute changes (hot key, status item, window). The engine holds the state; the others show it.
    void setMuted(bool on)
    {
        engine.setMuted(on);
        if (tray != nullptr) tray->setMuted(on);
        settings.setMuted(on); // no alert if this fails, it would interrupt the app in use: see saveProblem()
        window->header().refresh();
    }

    // Why something is not being saved, for the window and the status item; empty while saving works.
    juce::String saveProblem() const
    {
        const auto mute = settings.problem();
        const auto chain = autoSaver != nullptr ? autoSaver->problem() : juce::String();
        if (mute.isEmpty()) return chain;
        return mute + "\n" + (chain.isNotEmpty() ? chain : "Check the free disk space, and that the files are not locked or read-only in "
                                                             + settings.file().getParentDirectory().getFullPathName());
    }

    void timerCallback() override
    {
        engine.collectGarbage();
        if (!engine.isPreparing() && (stopDue || rebuildDue))
        {
            rebuildDue = false;
            if (std::exchange(stopDue, false))
            {
                stop();
                applyStatus(mode == micchain::ListenMode::Off ? juce::String("Stopped (mic released)") : waitingStatus());
            }
            onDeviceEvent(); // starts again if needed, unless the mode is Off or Auto is waiting
        }
        const auto now = juce::Time::getMillisecondCounter();
        if (updates != nullptr && (lastUpdateTick == 0 || now - lastUpdateTick >= 60000)) { lastUpdateTick = now; updates->tick(); }
        if (autoOn() && now - lastAutoTick >= 500) { lastAutoTick = now; feedAuto(); }
        pollMicAccess(now);
    }

    void applyStatus(const juce::String& status)
    {
        running = status.startsWith("Running");
        statusText = status;
        window->setPresetsEnabled(presetsUsable());
        trayStatus = running ? "Running" : status;
    }

    bool presetsUsable() const { return autoSaver != nullptr; }

    // Auto only works when the sink's input can be read by other apps; otherwise it behaves as On (saved mode untouched).
    bool autoOn() const { return mode == micchain::ListenMode::Auto && autoOk; }
    micchain::ListenMode eff() const { return autoOn() || mode != micchain::ListenMode::Auto ? mode : micchain::ListenMode::On; }
    juce::String currentSinkUid(const std::vector<micchain::mac::DeviceInfo>& devs) const
    {
        return micchain::resolveSink(devs, sinkPref, preferredUid); // preference, not `active`: it lags a change. Default never moves the output
    }
    // Recomputes autoOk; on a flip while mode == Auto, switches between waiting-for-consumer and plain On.
    void reevaluateAuto()
    {
        const auto devs = micchain::mac::listDevices();
        const bool ok = micchain::autoAvailable(devs, currentSinkUid(devs));
        if (ok == autoOk) return;
        autoOk = ok;
        if (mode != micchain::ListenMode::Auto) return;
        autoListen.reset();
        consumer = false;
        if (ok) { stop(); applyStatus(waitingStatus()); startConsumerWatcher(); }
        else { consumerWatcher.reset(); rebuild(); }
    }

    // Off fully releases the mic (callback removed, device closed, aggregate destroyed); On re-runs the normal bring-up; Auto holds the mic
    // only while another app reads BlackHole. Chain/engine untouched.
    void setMode(micchain::ListenMode wanted)
    {
        using micchain::ListenMode;
        if (wanted == mode || (wanted == ListenMode::Auto && !autoOk)) return;
        mode = wanted;
        micWatch.askAgain();
        restartLimit.reset();
        if (autoSaver != nullptr) autoSaver->setListenMode(mode);
        autoListen.reset();
        consumer = false;
        if (mode == ListenMode::On) { consumerWatcher.reset(); rebuild(); return; }
        stop();
        if (mode == ListenMode::Off) { consumerWatcher.reset(); applyStatus("Stopped (mic released)"); }
        else { applyStatus(waitingStatus()); startConsumerWatcher(); }
    }

    static inline const juce::String autoWaiting { "Auto: waiting for an app to use BlackHole" };

    // What Auto shows while the mic is released: a denied permission is reported before any app needs the mic.
    juce::String waitingStatus()
    {
        using micchain::mac::MicAccess;
        micWatch.set(micchain::mac::micAccess());
        const bool blocked = micWatch.access == MicAccess::denied || micWatch.access == MicAccess::restricted;
        return blocked ? micchain::micGate(micWatch.access).status : autoWaiting;
    }
    // Starts once access is allowed and stops when it is removed. Off needs no poll: turning it on reads the permission.
    void pollMicAccess(juce::uint32 now)
    {
        if (mode == micchain::ListenMode::Off || !micWatch.due(now, running, engine.inputMeter().peak.load())) return;
        if (!micWatch.poll(micchain::mac::micAccess())) return;
        stop();
        if (autoOn() && autoListen.state() == micchain::AutoListen::State::Idle) applyStatus(waitingStatus());
        else rebuild();
    }

    void startConsumerWatcher()
    {
        const auto uid = currentSinkUid(micchain::mac::listDevices()); // Auto follows the active sink
        if (consumerWatcher != nullptr && uid == consumerUid) return;
        consumerUid = uid;
        consumerWatcher = std::make_unique<micchain::mac::ConsumerWatcher>(uid.toStdString(), [this](bool c)
        {
            consumer = c;
            consumerBundle.clear();
            if (c)
            {
                const auto ids = micchain::mac::objectIdsForUids({ consumerUid.toStdString() });
                if (!ids.empty()) consumerBundle = micchain::mac::consumerLabel(micchain::mac::snapshotProcesses(), getpid(), ids[0]);
            }
            feedAuto();
        });
        consumerWatcher->notifyForTest(); // initial check
    }

    void feedAuto()
    {
        using micchain::AutoListen;
        if (!autoOn()) return;
        const auto out = autoListen.update(consumer, (juce::int64) juce::Time::getMillisecondCounter());
        if (out.action == AutoListen::Action::Start) rebuild();
        else if (out.action == AutoListen::Action::Stop) { stop(); applyStatus(waitingStatus()); }
        if (running) statusText = "Auto: running (used by " + (consumerBundle.isNotEmpty() ? consumerBundle : juce::String("another app")) + ")";
    }

    void setupHeader()
    {
        auto& h = window->header();
        h.pollModel = [this]
        {
            micchain::HeaderBar::Model m;
            m.devices = micchain::mac::listDevices();
            for (auto& d : m.devices) if (micchain::mac::isBluetooth(d.uid)) m.bluetoothUids.push_back(d.uid);
            m.defaultInputUid = micchain::mac::findDefaultInputUid();
            m.micFollowsDefault = preferredUid.isEmpty();
            m.monitorUid = monitorUid;
            m.sinkUid = currentSinkUid(m.devices);
            m.micUid = preferredUid.isNotEmpty() ? preferredUid : m.defaultInputUid != m.sinkUid ? m.defaultInputUid : juce::String();
            m.sinkChannel = sinkChannel;
            m.autoAvailable = micchain::autoAvailable(m.devices, m.sinkUid);
            m.blackHoleInstalled = micchain::hasBlackHole(m.devices);
            m.monitorGainDb = juce::jmax(-60.f, monitorDb);
            m.bufferSize = bufferSize;
            m.latency = lat;
            m.latency.nodeLatencySamples = controller.totalLatencySamples();
            m.cpu = deviceManager.getCpuUsage();
            const auto warn = micchain::sinkWarning(m.devices, m.sinkUid, micchain::mac::isBluetooth(m.sinkUid));
            const juce::String autoNote = mode == micchain::ListenMode::Auto && !autoOk ? "Auto needs a virtual output like BlackHole - running as On" : "";
            m.status = statusText;
            for (auto& extra : { autoNote, warn }) if (extra.isNotEmpty()) m.status << " | " << extra;
            window->setOutputNote((autoNote.isNotEmpty() && warn.isNotEmpty() ? autoNote + "\n" : autoNote) + warn);
            m.listenMode = mode;
            m.micAccess = micWatch.access;
            m.rawCompare = engine.isRawCompare(); // shown by the sidebar's Processing checkbox
            m.muted = engine.isMuted();
            window->setModel(m);
            settings.retry(); // as AutoSaver retries the chain
            window->setSaveWarning(saveProblem());
            return m;
        };
        h.onMicChanged = [this](juce::String uid)
        {
            preferredUid = uid;
            if (autoSaver != nullptr) autoSaver->setInputDeviceUid(uid);
            onUserChange();
        };
        h.onRawCompareChanged = [this](bool on) { engine.setRawCompare(on); };
        h.onMutedChanged = [this](bool on) { setMuted(on); };
        h.onListenModeChanged = [this](micchain::ListenMode m) { setMode(m); };
        h.onSinkChanged = [this](juce::String uid) { setSink(uid); };
        h.onSinkChannelChanged = [this](int c) { setSinkChannel(c); };
        h.onMonitorChanged = [this](juce::String uid) { setMonitorDevice(uid); };
        h.onMonitorGainChanged = [this](float db) { setMonitorGainDb(db); };
        h.onBufferSizeChanged = [this](int n)
        {
            bufferSize = n;
            if (autoSaver != nullptr) autoSaver->setBufferSize(n);
            stop(); onUserChange(); // stop() clears `active`, so the decision path rebuilds with the new size
        };
        h.refresh();
    }

    void setSink(const juce::String& uid)
    {
        sinkPref = uid;
        if (autoSaver != nullptr) autoSaver->setSinkDeviceUid(uid);
        reevaluateAuto();
        onUserChange(); // decision path rebuilds if the sink differs; the preference survives fallbacks
    }
    void setSinkChannel(int c)
    {
        sinkChannel = juce::jmax(0, c);
        if (autoSaver != nullptr) autoSaver->setSinkChannel(sinkChannel);
        stop(); onUserChange(); // routing is fixed at bring-up; a rebuild is the simplest correct re-apply
    }

    micchain::DeviceSnapshot snapshot() { return { micchain::mac::listDevices(), micchain::mac::findDefaultInputUid() }; }
    micchain::Wanted wanted() const { return { preferredUid, monitorUid, sinkPref }; }
    // A missing permission is not a failed start.
    void countStart(const juce::String& status, const micchain::DeviceSnapshot& devices)
    {
        if (status.startsWith("Running")) restartLimit.reset();
        else if (micchain::micGate(micWatch.access).status.isEmpty()) restartLimit.failed(micchain::deviceKey(devices, wanted()));
    }

    juce::String start()
    {
        using namespace micchain;
        saved = store.loadCurrent();
        preferredUid = savedDeviceUid(saved["inputDeviceUid"]);
        if (saved.hasProperty("monitorDeviceUid")) monitorUid = savedDeviceUid(saved["monitorDeviceUid"]);
        if (saved.hasProperty("bufferSize")) bufferSize = (int) saved["bufferSize"] == 128 ? 128 : 64;
        monitorDb = savedMonitorGainDb(saved);
        engine.setMonitorGain(juce::Decibels::decibelsToGain(monitorDb, -60.f));
        sinkPref = savedDeviceUid(saved["sinkDeviceUid"]);
        sinkChannel = juce::jmax(0, (int) saved["sinkChannel"]);
        mode = listenModeFromSaved(saved);
        { const auto devs = mac::listDevices(); autoOk = autoAvailable(devs, resolveSink(devs, sinkPref, preferredUid)); }
        initChain(); // before any early return: the chain must be shown, editable and saved without audio
        if (!shouldBringUp(eff())) return mode == ListenMode::Auto ? waitingStatus() : juce::String("Stopped (mic released)"); // never opens the mic
        const auto devices = snapshot();
        const auto action = decideDevices(devices, wanted(), {});
        if (action.kind == Action::Kind::Stop) return "Error: " + action.errorText;
        auto status = bringUp(action);
        countStart(status, devices);
        return status;
    }

    // Creates the aggregate, opens it and (if Processing is on) starts the engine. The chain/engine stay the same objects.
    juce::String bringUp(const micchain::Action& action)
    {
        using namespace micchain;
        stopDue = rebuildDue = false; // this start does what waits; a request made while it runs sets them again
        micWatch.set(mac::micAccess());
        if (micWatch.ask()) mac::requestMicAccess();
        const auto gate = micGate(micWatch.access);
        if (gate.status.isNotEmpty()) return gate.status; // the device stays closed until access is allowed
        juce::String err;
        aggregate = mac::AggregateDevice::create({ action.inputUid, action.sinkUid, action.monitorUid }, err);
        if (aggregate == nullptr) return "Error: " + err;

        if (!openAggregate(deviceManager, *aggregate, 48000.0, bufferSize, err)) { stop(); return "Error: " + err; }

        int micIn = 0, micOut = 0, sinkOut = 0, monOut = 0;
        juce::String sinkName;
        for (auto& d : mac::listDevices())
        {
            if (d.uid == action.inputUid) { micIn = d.numInputChannels; micOut = d.numOutputChannels; }
            if (d.uid == action.sinkUid) { sinkOut = d.numOutputChannels; sinkName = d.name; }
            if (d.uid == action.monitorUid) monOut = d.numOutputChannels;
        }
        auto* dev = deviceManager.getCurrentAudioDevice();
        const auto routing = computeRouting(micIn, micOut, sinkOut, monOut, sinkChannel);
        const int activeOut = dev->getActiveOutputChannels().countNumberOfSetBits();
        if (routing.inputChannel < 0 || routing.outputChannels.empty()
            || routing.outputChannels.back() >= activeOut
            || routing.inputChannel >= dev->getActiveInputChannels().countNumberOfSetBits())
        { stop(); return "Error: channel routing does not fit the opened device"; }
        auto r = routing;
        if (!r.monitorChannels.empty() && r.monitorChannels.back() >= activeOut) r.monitorChannels.clear(); // monitor didn't open: BlackHole path unaffected
        engine.setRouting(r);
        running = true; // a settings change in a plugin's message loop below must count; every caller sets the final status
        dev = micchain::addCallback(deviceManager, engine); // device is running: prepares the engine with the real sr/block
        if (dev == nullptr) { stop(); return "Error: the audio device was closed while it was being started"; }
        active = { action.inputUid, action.sinkUid, true, action.monitorUid };
        if (watcher != nullptr) watcher->watchSubDevices(mac::objectIdsForUids({ action.inputUid.toStdString(), action.sinkUid.toStdString(), action.monitorUid.toStdString() }));

        LatencyInputs& l = lat;
        l = {};
        l.sampleRate = dev->getCurrentSampleRate();
        l.bufferSize = dev->getCurrentBufferSizeSamples();
        auto in = mac::queryLatency(action.inputUid, true), out = mac::queryLatency(action.sinkUid, false);
        l.inputDeviceLatency = in.latency; l.inputSafetyOffset = in.safetyOffset;
        l.outputDeviceLatency = out.latency; l.outputSafetyOffset = out.safetyOffset;
        return "Running: mic -> " + sinkName + ", " + juce::String(l.sampleRate / 1000.0, 1) + " kHz, buffer "
               + juce::String(l.bufferSize) + (l.bufferSize != bufferSize ? " (requested " + juce::String(bufferSize) + ")" : "")
               + " | computed >= " + juce::String(l.totalMs(), 2) + " ms (excludes aggregate drift-correction latency)"
               + (l.overBudget() ? " (OVER 10 ms)" : "")
               + (action.monitorUid.isNotEmpty() && mac::isBluetooth(action.monitorUid) ? " | Bluetooth monitor adds latency to the monitor path only" : "");
    }
    // A choice of the user always tries again, also after too many failed starts. Off and a waiting Auto stay released.
    void onUserChange()
    {
        restartLimit.reset();
        onDevicesChanged();
    }
    // Device events, and the calls that waited in timerCallback(): held back after too many failed starts.
    void onDeviceEvent()
    {
        if (!running && !watcher->woke() && !restartLimit.allows(micchain::deviceKey(snapshot(), wanted()))) return;
        onDevicesChanged();
    }
    void onDevicesChanged()
    {
        reevaluateAuto();
        if (mode == micchain::ListenMode::Off) return; // Off: keep the mic released, don't auto-rebuild
        if (autoOn())
        {
            startConsumerWatcher(); // BlackHole may have appeared/changed
            if (autoListen.state() == micchain::AutoListen::State::Idle) return; // released until a consumer shows up
        }
        rebuild();
    }
    void rebuild()
    {
        // not now, later: a plugin's message loop while the device starts, or at launch while the chain loads (no watcher yet)
        if (engine.isPreparing() || watcher == nullptr) { rebuildDue = true; return; }
        using namespace micchain;
        const bool woke = watcher->takeWoke(); // after sleep the aggregate may be dead even if it still reports alive
        active.aggregateAlive = aggregate != nullptr && !woke && mac::deviceIsAlive(aggregate->audioObjectId());
        const auto devices = snapshot();
        const auto action = decideDevices(devices, wanted(), active);
        if (action.kind == Action::Kind::None) return;
        stop();
        if (action.kind == Action::Kind::Stop) { applyStatus("Error: " + action.errorText); return; }
        const auto status = bringUp(action);
        countStart(status, devices);
        applyStatus(status);
    }
    void initChain()
    {
        launchProblem = micchain::restoreCurrent(controller, store, saved);
        autoSaver = std::make_unique<micchain::AutoSaver>(controller, store);
        autoSaver->setMonitorDeviceUid(monitorUid);
        autoSaver->setSinkDeviceUid(sinkPref);
        autoSaver->setSinkChannel(sinkChannel);
        if (saved.hasProperty("bufferSize")) autoSaver->setBufferSize(bufferSize);
        if (saved.hasProperty("monitorGainDb")) autoSaver->setMonitorGainDb(monitorDb);
        // Keep the saved device even if it is currently missing (fallback must not overwrite the preference).
        autoSaver->setInputDeviceUid(preferredUid);
        if (mode != micchain::ListenMode::On || saved.hasProperty("listenMode") || saved.hasProperty("processingEnabled")) autoSaver->setListenMode(mode);
    }
    void stop()
    {
        if (engine.isPreparing()) { stopDue = true; return; } // a plugin's message loop: the device is being started
        closeDevice();
    }
    void closeDevice()
    {
        deviceManager.removeAudioCallback(&engine); // no-op if not added
        deviceManager.closeAudioDevice();
        aggregate.reset(); // destroys the aggregate; safe to call repeatedly
        active = {};
    }

    std::unique_ptr<micchain::MicChainLookAndFeel> lookAndFeel; // declared before window: outlives it
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<micchain::mac::StatusItem> tray; // created in initialise(): the status item needs a running NSApplication
    std::unique_ptr<micchain::mac::HotKey> hotKey;   // the system-wide mute shortcut; created after the tray
    std::unique_ptr<micchain::platform::CommandPort> commandPort; // `micchain <command>` in a terminal
    bool shortcutRefused = false;                    // the saved shortcut was refused at launch, and none chosen since
    bool running = false;
    // A call that waits, see timerCallback(). Kept apart: a waiting rebuild() must not force a restart, because starting
    // creates an aggregate device, and that is a device change which would ask for the next one.
    bool stopDue = false, rebuildDue = false;
    micchain::ListenMode mode = micchain::ListenMode::On;
    micchain::AutoListen autoListen;
    bool consumer = false; // last flag from consumerWatcher
    juce::String consumerBundle, consumerUid;
    juce::uint32 lastAutoTick = 0, lastUpdateTick = 0;
    micchain::MicWatch micWatch;
    std::unique_ptr<AppUpdates> updates;
    std::unique_ptr<micchain::mac::ConsumerWatcher> consumerWatcher;
    juce::String trayStatus, launchProblem, preferredUid, monitorUid;
    juce::String sinkPref; // saved output preference; empty = BlackHole. Never rewritten by fallbacks
    int sinkChannel = 0;
    bool autoOk = true;    // active sink has inputs (autoAvailable)
    int bufferSize = 64;
    micchain::LatencyInputs lat;
    juce::String statusText;
    float monitorDb = -100.f; // muted by default
    juce::ValueTree saved;
    micchain::Active active;
    micchain::RestartLimit restartLimit;
    std::unique_ptr<micchain::mac::DeviceWatcher> watcher;
    juce::AudioDeviceManager deviceManager;
    static juce::File migratedBaseDir()
    {
        micchain::PresetStore::migrateLegacyDir(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("MicChain"),
                                                micchain::PresetStore::defaultBaseDir());
        return micchain::PresetStore::defaultBaseDir();
    }
    micchain::PresetStore store { migratedBaseDir() };
    micchain::SettingsStore settings { store.currentFile().getParentDirectory() }; // settings.xml next to current.xml
    std::unique_ptr<micchain::AppMenu> appMenu;
    DarkModeListener darkModeListener;
    JUCE_DECLARE_WEAK_REFERENCEABLE(MicChainApp)
    micchain::PluginLoadGuard loadGuard { store.currentFile().getParentDirectory() }; // before engine: outlives the nodes
    micchain::Engine engine;
    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList knownPlugins;
    micchain::PluginScanner scanner { juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("micchain_scanner"), 30000 };
    micchain::NodeRegistry registry;
    micchain::ChainController controller { engine, registry };
    std::unique_ptr<micchain::mac::AggregateDevice> aggregate;
    std::unique_ptr<micchain::AutoSaver> autoSaver; // after controller: destroyed first
};

// START_JUCE_APPLICATION, except that `micchain <command>` ends before JUCE and AppKit start: no window, Dock icon or second app.
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wmissing-prototypes")
JUCE_CREATE_APPLICATION_DEFINE(MicChainApp)
int main(int argc, char* argv[])
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add(juce::CharPointer_UTF8(argv[i]));
    if (micchain::isCommand(juce::CharPointer_UTF8(argc > 0 ? argv[0] : ""), args)) return micchain::commandMain(args, stdin, stdout, stderr, cliPortName);
    juce::JUCEApplicationBase::createInstance = &juce_CreateApplication;
    return juce::JUCEApplicationBase::main(argc, (const char**) argv);
}
JUCE_END_IGNORE_WARNINGS_GCC_LIKE
