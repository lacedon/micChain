#include "MainWindow.h"

MainWindow::MainWindow(micchain::ChainController& c, const micchain::NodeRegistry& r)
    : DocumentWindow("MicChain", juce::Colours::darkgrey, DocumentWindow::allButtons), content(c, r)
{
    content.setSize(1100, 400);
    setContentNonOwned(&content, true);
    setUsingNativeTitleBar(true);
    setResizable(true, true);
    centreWithSize(1100, 400);
    setVisible(true);
}
