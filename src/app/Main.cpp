#include "MainWindow.h"
#include "engine/DeviceSetup.h"
#include "engine/ChainController.h"
#include "engine/Engine.h"
#include "engine/Latency.h"
#include "nodes/BuiltInNodes.h"

class MicChainApp : public juce::JUCEApplication, private juce::Timer
{
public:
    const juce::String getApplicationName() override { return "MicChain"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }

    void initialise(const juce::String&) override
    {
        window = std::make_unique<MainWindow>(controller, micchain::NodeRegistry::builtIn());
        window->setStatus("Starting...");
        window->setStatus(start());
        startTimerHz(10);
    }
    void shutdown() override
    {
        stopTimer();
        stop();
        window.reset();
    }

private:
    void timerCallback() override { engine.collectGarbage(); }

    juce::String start()
    {
        using namespace micchain;
        const auto micUid = mac::findDefaultInputUid(), bhUid = mac::findBlackHoleUid();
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
        deviceManager.addAudioCallback(&engine); // device is running: prepares the engine with the real sr/block
        controller.loadDefault(); // Engine prepares the chain with the real sr/block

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
    juce::AudioDeviceManager deviceManager;
    micchain::Engine engine;
    micchain::ChainController controller { engine, micchain::NodeRegistry::builtIn() };
    std::unique_ptr<micchain::mac::AggregateDevice> aggregate;
};

START_JUCE_APPLICATION(MicChainApp)
