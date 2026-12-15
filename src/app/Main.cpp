#include "MainWindow.h"
#include "MenuBar.h"
#include "platform/mac/LoginItem.h"
#include "engine/DeviceSetup.h"
#include "engine/ChainController.h"
#include "engine/Engine.h"
#include "engine/Latency.h"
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
        window = std::make_unique<MainWindow>(controller, micchain::NodeRegistry::builtIn(), store);
        window->setStatus("Starting...");
        const auto status = start();
        window->setStatus(status);
        window->setPresetsEnabled(status.startsWith("Running"));
        running = status.startsWith("Running");
        trayStatus = running ? "Running" : status;
        tray = std::make_unique<micchain::MenuBar>();
        tray->getState = [this] { return trayState(); };
        tray->onChoice = [this](int id, const juce::String& preset) { onTrayChoice(id, preset); };
        startTimerHz(10);
    }
    void shutdown() override
    {
        stopTimer();
        if (autoSaver != nullptr) autoSaver->flush();
        autoSaver.reset();
        stop();
        tray.reset();
        window.reset();
    }

private:
    micchain::TrayState trayState()
    {
        micchain::TrayState s;
        s.processing = processing;
        s.status = !running ? trayStatus : processing ? "Running" : "Stopped";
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
        else if (id == TrayId::processing && running)
        {
            processing = !processing;
            if (processing) deviceManager.addAudioCallback(&engine);
            else deviceManager.removeAudioCallback(&engine);
        }
        else if (id == TrayId::login)
        {
            const auto err = mac::setLoginItemEnabled(!mac::loginItemEnabled());
            if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "MicChain", "Launch at login failed: " + err);
        }
        else if (preset.isNotEmpty() && running)
        {
            juce::StringArray warnings;
            if (restore(controller, store.loadPreset(preset), warnings)) currentPreset = preset;
        }
    }
    void timerCallback() override { engine.collectGarbage(); }

    juce::String start()
    {
        using namespace micchain;
        const auto saved = store.loadCurrent();
        auto micUid = mac::findDefaultInputUid();
        const auto bhUid = mac::findBlackHoleUid();
        const auto savedUid = saved["inputDeviceUid"].toString();
        if (savedUid.isNotEmpty() && savedUid != bhUid)
            for (auto& d : mac::listDevices())
                if (d.uid == savedUid && d.numInputChannels > 0) micUid = savedUid;
        if (micUid.isEmpty()) return "Error: no default input device";
        if (bhUid.isEmpty()) return "Error: BlackHole not found";
        if (micUid == bhUid) return "Error: default input is BlackHole; pick a real microphone";

        juce::String err;
        aggregate = mac::AggregateDevice::create({ micUid, bhUid, {} }, err);
        if (aggregate == nullptr) return "Error: " + err;

        constexpr int bufferSize = 64;
        if (!openAggregate(deviceManager, *aggregate, 48000.0, bufferSize, err)) { stop(); return "Error: " + err; }

        int micIn = 0, micOut = 0, bhOut = 0;
        for (auto& d : mac::listDevices())
        {
            if (d.uid == micUid) { micIn = d.numInputChannels; micOut = d.numOutputChannels; }
            if (d.uid == bhUid) bhOut = d.numOutputChannels;
        }
        auto* dev = deviceManager.getCurrentAudioDevice();
        const auto routing = computeRouting(micIn, micOut, bhOut);
        const int activeOut = dev->getActiveOutputChannels().countNumberOfSetBits();
        if (routing.inputChannel < 0 || routing.outputChannels.empty()
            || routing.outputChannels.back() >= activeOut
            || routing.inputChannel >= dev->getActiveInputChannels().countNumberOfSetBits())
        { stop(); return "Error: channel routing does not fit the opened device"; }
        engine.setRouting(routing);
        processing = true;
        deviceManager.addAudioCallback(&engine); // device is running: prepares the engine with the real sr/block
        // Engine prepares the chain with the real sr/block
        juce::StringArray warnings;
        const bool restored = restore(controller, saved, warnings);
        if (!restored && store.currentFile().existsAsFile()) store.quarantineCurrent(); // keep the unreadable file; autosave must not overwrite it
        if (!restored || controller.size() == 0) controller.loadDefault();
        autoSaver = std::make_unique<AutoSaver>(controller, store);
        autoSaver->setInputDeviceUid(restored && savedUid.isNotEmpty() ? savedUid : micUid); // keep the saved device even if it is currently missing

        LatencyInputs l;
        l.sampleRate = dev->getCurrentSampleRate();
        l.bufferSize = dev->getCurrentBufferSizeSamples();
        auto in = mac::queryLatency(micUid, true), out = mac::queryLatency(bhUid, false);
        l.inputDeviceLatency = in.latency; l.inputSafetyOffset = in.safetyOffset;
        l.outputDeviceLatency = out.latency; l.outputSafetyOffset = out.safetyOffset;
        return "Running: mic -> BlackHole, " + juce::String(l.sampleRate / 1000.0, 1) + " kHz, buffer "
               + juce::String(l.bufferSize) + (l.bufferSize != bufferSize ? " (requested " + juce::String(bufferSize) + ")" : "")
               + " | computed >= " + juce::String(l.totalMs(), 2) + " ms (excludes aggregate drift-correction latency)"
               + (l.overBudget() ? " (OVER 10 ms)" : "");
    }
    void stop()
    {
        deviceManager.removeAudioCallback(&engine); // no-op if not added
        deviceManager.closeAudioDevice();
        aggregate.reset(); // destroys the aggregate; safe to call repeatedly
    }

    std::unique_ptr<MainWindow> window;
    std::unique_ptr<micchain::MenuBar> tray; // created in initialise(): the status item needs a running NSApplication
    bool running = false, processing = true;
    juce::String trayStatus, currentPreset;
    juce::AudioDeviceManager deviceManager;
    micchain::PresetStore store { micchain::PresetStore::defaultBaseDir() };
    micchain::Engine engine;
    micchain::ChainController controller { engine, micchain::NodeRegistry::builtIn() };
    std::unique_ptr<micchain::mac::AggregateDevice> aggregate;
    std::unique_ptr<micchain::AutoSaver> autoSaver; // after controller: destroyed first
};

START_JUCE_APPLICATION(MicChainApp)
