#include "MainWindow.h"

MainWindow::MainWindow()
    : DocumentWindow("MicChain", juce::Colours::darkgrey, DocumentWindow::allButtons)
{
    label.setJustificationType(juce::Justification::centred);
    label.setSize(900, 400);
    setContentNonOwned(&label, true);
    setUsingNativeTitleBar(true);
    setResizable(true, true);
    centreWithSize(900, 400);
    setVisible(true);
}
