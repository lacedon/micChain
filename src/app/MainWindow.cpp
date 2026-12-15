#include "MainWindow.h"

MainWindow::MainWindow(micchain::ChainController& c, const micchain::NodeRegistry& r, micchain::PresetStore& s)
    : DocumentWindow("MicChain", juce::Colours::darkgrey, DocumentWindow::allButtons), content(c, r, s)
{
    content.setSize(1100, 700);
    setContentNonOwned(&content, true);
    setUsingNativeTitleBar(true);
    setResizable(true, true);
    centreWithSize(1100, 700);
    setVisible(true);
}
