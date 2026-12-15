#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "ui/Inspector.h"
#include "ui/NodeCanvas.h"

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow(micchain::ChainController&, const micchain::NodeRegistry&);
    void setStatus(const juce::String& s) { label.setText(s, juce::dontSendNotification); }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    struct Content : juce::Component
    {
        Content(micchain::ChainController& c, const micchain::NodeRegistry& r) : canvas(c, r)
        {
            label.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(label);
            addAndMakeVisible(canvas);
            addAndMakeVisible(inspector);
            inspector.setController(&c);
            canvas.onOpen = [this](int id) { inspector.showEntry(id); };
        }
        void resized() override
        {
            auto b = getLocalBounds();
            label.setBounds(b.removeFromTop(32));
            canvas.setBounds(b.removeFromTop(150));
            inspector.setBounds(b);
        }
        juce::Label label;
        micchain::NodeCanvas canvas;
        micchain::Inspector inspector;
    } content;
    juce::Label& label = content.label;
};
