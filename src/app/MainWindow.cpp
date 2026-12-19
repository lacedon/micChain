#include "MainWindow.h"

MainWindow::MainWindow(micchain::ChainController& c, const micchain::NodeRegistry& r, micchain::PresetStore& s,
                       juce::KnownPluginList& k, micchain::PluginScanner& sc, juce::File xml)
    : DocumentWindow("MicChain", juce::Colours::darkgrey, DocumentWindow::allButtons), content(c, r, s, k, sc, xml)
{
    setWantsKeyboardFocus(true);
    content.setSize(1100, 700);
    setContentNonOwned(&content, true);
    setUsingNativeTitleBar(true);
    setResizable(true, true);
    centreWithSize(1100, 700);
    setVisible(true);
}
