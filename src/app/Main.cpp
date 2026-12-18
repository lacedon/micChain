#include "MainWindow.h"
#include "MenuBar.h"
#include "platform/mac/StatusItem.h"
#include "platform/mac/LoginItem.h"
#include "platform/mac/DeviceWatcher.h"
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

class MicChainApp : public juce::JUCEApplication, private juce::Timer
{
public:
    const juce::String getApplicationName() override { return "MicChain"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }

    void initialise(const juce::String&) override
    {
        formats.addFormat(new juce::AudioUnitPluginFormat());
        formats.addFormat(new juce::VST3PluginFormat());
        micchain::loadKnownPlugins(knownPlugins, pluginsFile());
        registry = micchain::NodeRegistry::builtIn(); // copy: the shared built-in registry stays plugin-free
        registry.setFallback(micchain::makePluginFallback(knownPlugins, formats));
        window = std::make_unique<MainWindow>(controller, registry, store, knownPlugins, scanner, pluginsFile());
        statusText = "Starting...";
        setupHeader();
        applyStatus(start());
        watcher = std::make_unique<micchain::mac::DeviceWatcher>([this] { onDevicesChanged(); });
        if (aggregate != nullptr) watcher->watchSubDevices(micchain::mac::objectIdsForUids({ active.inputUid.toStdString(), active.blackHoleUid.toStdString() }));
        tray = std::make_unique<micchain::mac::StatusItem>([this] { return trayState(); },
                                                           [this](int id, juce::String preset) { onTrayChoice(id, preset); });
        startTimerHz(10);
    }
    void shutdown() override
    {
        stopTimer();
        window.reset(); // closes plugin editors and cancels any scan before the plugin instances / engine go away
        watcher.reset();
        if (autoSaver != nullptr) autoSaver->flush();
        autoSaver.reset();
        stop();
        tray.reset();
        window.reset();
    }

private:
    juce::File pluginsFile() const { return store.currentFile().getParentDirectory().getChildFile("plugins.xml"); }
    micchain::TrayState trayState()
    {
        micchain::TrayState s;
        s.processing = shouldBringUp(mode);
        s.status = running ? "Running" : trayStatus;
        s.presets = store.presetNames();
        s.currentPreset = currentPreset;
        s.launchAtLogin = micchain::mac::loginItemEnabled();
        return s;
    }
    void onTrayChoice(int id, const juce::String& preset)
    {
        using namespace micchain;
        if (id == TrayId::quit) quit();
        else if (id == TrayId::open) window->showWindow();
        else if (id == TrayId::processing) setProcessing(!shouldBringUp(mode));
        else if (id == TrayId::login)
        {
            const auto err = mac::setLoginItemEnabled(!mac::loginItemEnabled());
            if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "MicChain", "Launch at login failed: " + err);
        }
        else if (preset.isNotEmpty() && presetsUsable())
        {
            juce::StringArray warnings;
            if (restore(controller, store.loadPreset(preset), warnings)) currentPreset = preset;
        }
    }
public:
    // For the monitor UI (T18b). Empty uid = no monitor. Rebuilds the aggregate if the device changed.
    void setMonitorDevice(const juce::String& uid)
    {
        monitorUid = uid;
        if (autoSaver != nullptr) autoSaver->setMonitorDeviceUid(uid);
        if (running) onDevicesChanged();
    }
    void setMonitorGainDb(float db)
    {
        monitorDb = db;
        engine.setMonitorGain(juce::Decibels::decibelsToGain(db, -60.f)); // <= -60 dB = muted
        if (autoSaver != nullptr) autoSaver->setMonitorGainDb(db);
    }

private:
    void timerCallback() override { engine.collectGarbage(); }

    void applyStatus(const juce::String& status)
    {
        running = status.startsWith("Running");
        statusText = status;
        window->setPresetsEnabled(presetsUsable());
        trayStatus = running ? "Running" : status;
    }

    bool presetsUsable() const { return running || (mode == micchain::ListenMode::Off && autoSaver != nullptr); }

    // Off fully releases the mic (callback removed, device closed, aggregate destroyed); On re-runs the normal bring-up. Chain/engine untouched.
    void setProcessing(bool on)
    {
        const auto wanted = on ? micchain::ListenMode::On : micchain::ListenMode::Off;
        if (wanted == mode) return;
        mode = wanted;
        if (autoSaver != nullptr) autoSaver->setProcessingEnabled(on);
        if (on) rebuild();
        else { stop(); applyStatus("Stopped (mic released)"); }
    }

    void setupHeader()
    {
        auto& h = window->header();
        h.pollModel = [this]
        {
            micchain::HeaderBar::Model m;
            m.devices = micchain::mac::listDevices();
            for (auto& d : m.devices) if (micchain::mac::isBluetooth(d.uid)) m.bluetoothUids.push_back(d.uid);
            m.micUid = preferredUid.isNotEmpty() ? preferredUid : active.inputUid;
            m.monitorUid = monitorUid;
            m.monitorGainDb = juce::jmax(-60.f, monitorDb);
            m.bufferSize = bufferSize;
            m.latency = lat;
            m.latency.nodeLatencySamples = controller.totalLatencySamples();
            m.cpu = deviceManager.getCpuUsage();
            m.status = statusText;
            m.listening = shouldBringUp(mode);
            return m;
        };
        h.onMicChanged = [this](juce::String uid)
        {
            preferredUid = uid;
            if (autoSaver != nullptr) autoSaver->setInputDeviceUid(uid);
            if (running) onDevicesChanged();
        };
        h.onListenChanged = [this](bool on) { setProcessing(on); };
        h.onMonitorChanged = [this](juce::String uid) { setMonitorDevice(uid); };
        h.onMonitorGainChanged = [this](float db) { setMonitorGainDb(db); };
        h.onBufferSizeChanged = [this](int n)
        {
            bufferSize = n;
            if (autoSaver != nullptr) autoSaver->setBufferSize(n);
            if (running) { stop(); onDevicesChanged(); } // stop() clears `active`, so the decision path rebuilds with the new size
        };
        h.refresh();
    }

    micchain::DeviceSnapshot snapshot() { return { micchain::mac::listDevices(), micchain::mac::findDefaultInputUid() }; }

    juce::String start()
    {
        using namespace micchain;
        saved = store.loadCurrent();
        preferredUid = saved["inputDeviceUid"].toString();
        if (saved.hasProperty("monitorDeviceUid")) monitorUid = saved["monitorDeviceUid"].toString();
        if (saved.hasProperty("bufferSize")) bufferSize = (int) saved["bufferSize"] == 128 ? 128 : 64;
        if (saved.hasProperty("monitorGainDb")) monitorDb = (float) (double) saved["monitorGainDb"];
        engine.setMonitorGain(juce::Decibels::decibelsToGain(monitorDb, -60.f));
        mode = listenModeFromSaved(saved);
        if (!shouldBringUp(mode)) { initChain(preferredUid); return "Stopped (mic released)"; } // never opens the mic
        const auto action = decideDevices(snapshot(), { preferredUid, monitorUid }, {});
        if (action.kind == Action::Kind::Stop) return "Error: " + action.errorText;
        auto status = bringUp(action);
        if (!status.startsWith("Running")) return status;

        initChain(action.inputUid);
        return status;
    }

    // Creates the aggregate, opens it and (if Processing is on) starts the engine. The chain/engine stay the same objects.
    juce::String bringUp(const micchain::Action& action)
    {
        using namespace micchain;
        juce::String err;
        aggregate = mac::AggregateDevice::create({ action.inputUid, action.blackHoleUid, action.monitorUid }, err);
        if (aggregate == nullptr) return "Error: " + err;

        if (!openAggregate(deviceManager, *aggregate, 48000.0, bufferSize, err)) { stop(); return "Error: " + err; }

        int micIn = 0, micOut = 0, bhOut = 0, monOut = 0;
        for (auto& d : mac::listDevices())
        {
            if (d.uid == action.inputUid) { micIn = d.numInputChannels; micOut = d.numOutputChannels; }
            if (d.uid == action.blackHoleUid) bhOut = d.numOutputChannels;
            if (d.uid == action.monitorUid) monOut = d.numOutputChannels;
        }
        auto* dev = deviceManager.getCurrentAudioDevice();
        const auto routing = computeRouting(micIn, micOut, bhOut, monOut);
        const int activeOut = dev->getActiveOutputChannels().countNumberOfSetBits();
        if (routing.inputChannel < 0 || routing.outputChannels.empty()
            || routing.outputChannels.back() >= activeOut
            || routing.inputChannel >= dev->getActiveInputChannels().countNumberOfSetBits())
        { stop(); return "Error: channel routing does not fit the opened device"; }
        auto r = routing;
        if (!r.monitorChannels.empty() && r.monitorChannels.back() >= activeOut) r.monitorChannels.clear(); // monitor didn't open: BlackHole path unaffected
        engine.setRouting(r);
        deviceManager.addAudioCallback(&engine); // device is running: prepares the engine with the real sr/block
        active = { action.inputUid, action.blackHoleUid, true, action.monitorUid };
        if (watcher != nullptr) watcher->watchSubDevices(mac::objectIdsForUids({ action.inputUid.toStdString(), action.blackHoleUid.toStdString(), action.monitorUid.toStdString() }));

        LatencyInputs& l = lat;
        l = {};
        l.sampleRate = dev->getCurrentSampleRate();
        l.bufferSize = dev->getCurrentBufferSizeSamples();
        auto in = mac::queryLatency(action.inputUid, true), out = mac::queryLatency(action.blackHoleUid, false);
        l.inputDeviceLatency = in.latency; l.inputSafetyOffset = in.safetyOffset;
        l.outputDeviceLatency = out.latency; l.outputSafetyOffset = out.safetyOffset;
        return "Running: mic -> BlackHole, " + juce::String(l.sampleRate / 1000.0, 1) + " kHz, buffer "
               + juce::String(l.bufferSize) + (l.bufferSize != bufferSize ? " (requested " + juce::String(bufferSize) + ")" : "")
               + " | computed >= " + juce::String(l.totalMs(), 2) + " ms (excludes aggregate drift-correction latency)"
               + (l.overBudget() ? " (OVER 10 ms)" : "")
               + (action.monitorUid.isNotEmpty() && mac::isBluetooth(action.monitorUid) ? " | Bluetooth monitor adds latency to the monitor path only" : "");
    }
    void onDevicesChanged()
    {
        if (!micchain::shouldBringUp(mode)) return; // Off: keep the mic released, don't auto-rebuild
        rebuild();
    }
    void rebuild()
    {
        using namespace micchain;
        const bool woke = watcher->takeWoke(); // after sleep the aggregate may be dead even if it still reports alive
        active.aggregateAlive = aggregate != nullptr && !woke && mac::deviceIsAlive(aggregate->audioObjectId());
        const auto action = decideDevices(snapshot(), { preferredUid, monitorUid }, active);
        if (action.kind == Action::Kind::None) return;
        stop();
        if (action.kind == Action::Kind::Stop) { applyStatus("Error: " + action.errorText); return; }
        const auto status = bringUp(action);
        applyStatus(status);
        if (status.startsWith("Running") && autoSaver == nullptr) initChain(action.inputUid);
    }
    void initChain(const juce::String& fallbackUid)
    {
        juce::StringArray warnings;
        const bool restored = restore(controller, saved, warnings);
        if (!restored && store.currentFile().existsAsFile()) store.quarantineCurrent();
        if (!restored || controller.size() == 0) controller.loadDefault();
        autoSaver = std::make_unique<micchain::AutoSaver>(controller, store);
        autoSaver->setMonitorDeviceUid(monitorUid);
        if (saved.hasProperty("bufferSize")) autoSaver->setBufferSize(bufferSize);
        if (saved.hasProperty("monitorGainDb")) autoSaver->setMonitorGainDb(monitorDb);
        // Keep the saved device even if it is currently missing (fallback must not overwrite the preference).
        autoSaver->setInputDeviceUid(restored && preferredUid.isNotEmpty() ? preferredUid : fallbackUid);
        if (!shouldBringUp(mode) || saved.hasProperty("processingEnabled")) autoSaver->setProcessingEnabled(shouldBringUp(mode));
    }
    void stop()
    {
        deviceManager.removeAudioCallback(&engine); // no-op if not added
        deviceManager.closeAudioDevice();
        aggregate.reset(); // destroys the aggregate; safe to call repeatedly
        active = {};
    }

    std::unique_ptr<MainWindow> window;
    std::unique_ptr<micchain::mac::StatusItem> tray; // created in initialise(): the status item needs a running NSApplication
    bool running = false;
    micchain::ListenMode mode = micchain::ListenMode::On;
    juce::String trayStatus, currentPreset, preferredUid, monitorUid;
    int bufferSize = 64;
    micchain::LatencyInputs lat;
    juce::String statusText;
    float monitorDb = -100.f; // muted by default
    juce::ValueTree saved;
    micchain::Active active;
    std::unique_ptr<micchain::mac::DeviceWatcher> watcher;
    juce::AudioDeviceManager deviceManager;
    static juce::File migratedBaseDir()
    {
        micchain::PresetStore::migrateLegacyDir(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("MicChain"),
                                                micchain::PresetStore::defaultBaseDir());
        return micchain::PresetStore::defaultBaseDir();
    }
    micchain::PresetStore store { migratedBaseDir() };
    micchain::Engine engine;
    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList knownPlugins;
    micchain::PluginScanner scanner { juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("micchain_scanner"), 30000 };
    micchain::NodeRegistry registry;
    micchain::ChainController controller { engine, registry };
    std::unique_ptr<micchain::mac::AggregateDevice> aggregate;
    std::unique_ptr<micchain::AutoSaver> autoSaver; // after controller: destroyed first
};

START_JUCE_APPLICATION(MicChainApp)
