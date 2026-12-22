#include "MainWindow.h"

MainWindow::MainWindow(micchain::ChainController& c, const micchain::NodeRegistry& r, micchain::PresetStore& s,
                       juce::KnownPluginList& k, micchain::PluginScanner& sc, juce::File xml, bool show)
    : DocumentWindow("MicChain", juce::Colour(micchain::theme::current().surface), DocumentWindow::allButtons), content(c, r, s, k, sc, xml)
{
    setWantsKeyboardFocus(true);
    content.setSize(826, 720);
    setContentNonOwned(&content, true);
    setUsingNativeTitleBar(true);
    setResizable(true, true);
    setResizeLimits(826, 560, 8192, 8192);
    centreWithSize(826, 720);
    setVisible(show);
}
