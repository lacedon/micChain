#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow();
    void setStatus(const juce::String& s) { label.setText(s, juce::dontSendNotification); }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    juce::Label label;
};
