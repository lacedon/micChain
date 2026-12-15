#include "MainWindow.h"

class MicChainApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "MicChain"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    void initialise(const juce::String&) override { window = std::make_unique<MainWindow>(); }
    void shutdown() override { window.reset(); }

private:
    std::unique_ptr<MainWindow> window;
};

START_JUCE_APPLICATION(MicChainApp)
