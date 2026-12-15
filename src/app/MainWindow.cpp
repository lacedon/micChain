#include "MainWindow.h"

MainWindow::MainWindow()
    : DocumentWindow("MicChain", juce::Colours::darkgrey, DocumentWindow::allButtons)
{
    setUsingNativeTitleBar(true);
    setResizable(true, true);
    centreWithSize(900, 400);
    setVisible(true);
}
