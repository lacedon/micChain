#include "ui/Inspector.h"
namespace micchain
{
Inspector::Inspector()
{
    title.setFont(juce::FontOptions(16.f, juce::Font::bold));
    vp.setViewedComponent(&panel, false);
    vp.setScrollBarsShown(true, false);
    micPicker.setTitle("Microphone");
    micPicker.onChange = [this] { const auto i = micPicker.getSelectedItemIndex(); if (onMicChanged && i >= 0 && i < micUids.size()) onMicChanged(micUids[i]); };
    outPicker.setTitle("Output device"); chPicker.setTitle("Output channels");
    note.setColour(juce::Label::textColourId, juce::Colours::orange);
    outPicker.onChange = [this] { const auto i = outPicker.getSelectedItemIndex(); if (onSinkChanged && i >= 0 && i < sinkUids.size()) onSinkChanged(sinkUids[i]); };
    chPicker.onChange = [this] { const auto i = chPicker.getSelectedItemIndex(); if (onSinkChannelChanged && i >= 0) onSinkChannelChanged(i * 2); };
}
Inspector::~Inspector() { if (controller) controller->removeChangeListener(this); }

void Inspector::setNode(NodeBase* n)
{
    rows.clear(); // attachments first: they reference the old node's params
    eq.reset();
    panel.removeAllChildren();
    removeAllChildren();
    micMode = outMode = false;
    current = n;
    if (n == nullptr) { title.setText({}, juce::dontSendNotification); return; }
    auto name = registry ? registry->displayName(n->getTypeId()) : juce::String();
    title.setText("Editing: " + (name.isEmpty() ? n->getName() : name), juce::dontSendNotification);
    addAndMakeVisible(title);
    addAndMakeVisible(vp);
    if (n->getTypeId() == "eq") { eq = std::make_unique<EqCurveEditor>(n->apvts, n->getSampleRate() > 0 ? n->getSampleRate() : 48000.0); addAndMakeVisible(*eq); }
    for (auto* ap : n->getParameters())
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(ap);
        if (p == nullptr) continue;
        auto r = std::make_unique<Row>();
        auto text = p->getName(64) + (p->getLabel().isEmpty() ? "" : " (" + p->getLabel() + ")");
        r->label.setText(text, juce::dontSendNotification);
        juce::Component* c = nullptr;
        if (dynamic_cast<juce::AudioParameterBool*>(p))
        {
            auto b = std::make_unique<juce::ToggleButton>(text);
            r->ba = std::make_unique<juce::ButtonParameterAttachment>(*p, *b);
            c = b.get(); r->ctl = std::move(b);
        }
        else if (auto* ch = dynamic_cast<juce::AudioParameterChoice*>(p))
        {
            auto cb = std::make_unique<juce::ComboBox>();
            cb->addItemList(ch->choices, 1);
            r->ca = std::make_unique<juce::ComboBoxParameterAttachment>(*p, *cb);
            c = cb.get(); r->ctl = std::move(cb);
        }
        else
        {
            auto s = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
            r->sa = std::make_unique<juce::SliderParameterAttachment>(*p, *s);
            c = s.get(); r->ctl = std::move(s);
        }
        c->setComponentID(p->paramID);
        c->setTitle(text);
        c->setHelpText(text);
        r->label.setComponentID({});
        r->label.setAccessible(false);
        if (!r->ba) panel.addAndMakeVisible(r->label); // toggle shows its own text
        panel.addAndMakeVisible(*c);
        rows.push_back(std::move(r));
    }
    resized();
}

void Inspector::showMic(const std::vector<mac::DeviceInfo>& devices, const juce::String& micUid, const juce::String& sinkUid)
{
    entry = ChainController::invalidId;
    setNode(nullptr);
    micMode = true;
    title.setText("Editing: Microphone", juce::dontSendNotification);
    addAndMakeVisible(title);
    addAndMakeVisible(micPicker);
    setMicModel(devices, micUid, sinkUid);
    resized();
}

void Inspector::setMicModel(const std::vector<mac::DeviceInfo>& devices, const juce::String& micUid, const juce::String& sinkUid)
{
    if (!micMode) return;
    fillDevicePicker(micPicker, micUids, micCandidates(devices, sinkUid), {}, micUid);
}

void Inspector::showOutput(const HeaderBar::Model& m)
{
    entry = ChainController::invalidId;
    setNode(nullptr);
    outMode = true;
    title.setText("Editing: Output", juce::dontSendNotification);
    addAndMakeVisible(title);
    addAndMakeVisible(outPicker);
    addAndMakeVisible(chPicker);
    addAndMakeVisible(note);
    setOutputModel(m);
    resized();
}

void Inspector::setOutputModel(const HeaderBar::Model& m)
{
    if (!outMode) return;
    fillDevicePicker(outPicker, sinkUids, sinkCandidates(m.devices, m.micUid), m.bluetoothUids, m.sinkUid);
    fillChannelPicker(chPicker, m.devices, m.sinkUid, m.sinkChannel);
}

NodeBase* Inspector::node() const { return current; }
EqCurveEditor* Inspector::eqEditor() const { return eq.get(); }

juce::Component* Inspector::control(const juce::String& id) const
{
    for (auto& r : rows) if (r->ctl->getComponentID() == id) return r->ctl.get();
    return nullptr;
}

void Inspector::setController(ChainController* c)
{
    if (controller) controller->removeChangeListener(this);
    controller = c;
    if (controller) controller->addChangeListener(this);
}

void Inspector::showEntry(ChainController::EntryId id)
{
    auto* n = controller ? controller->liveNode(id) : nullptr;
    entry = n ? id : ChainController::invalidId;
    if (n != current) setNode(n);
}

ChainController::EntryId Inspector::shownEntry() const { return entry; }

void Inspector::changeListenerCallback(juce::ChangeBroadcaster*) { if (entry != ChainController::invalidId) showEntry(entry); }

void Inspector::resized()
{
    auto b = getLocalBounds().reduced(8);
    title.setBounds(b.removeFromTop(24));
    if (outMode)
    {
        outPicker.setBounds(b.removeFromTop(28).reduced(2));
        chPicker.setBounds(b.removeFromTop(28).reduced(2));
        note.setBounds(b.removeFromTop(40).reduced(2));
        return;
    }
    if (micMode) { micPicker.setBounds(b.removeFromTop(28).reduced(2)); return; }
    if (eq) eq->setBounds(b.removeFromTop(juce::jmin(220, b.getHeight() / 2)));
    vp.setBounds(b);
    const int rowH = 24, n = (int) rows.size();
    const int w = b.getWidth() - vp.getScrollBarThickness();
    panel.setSize(w, juce::jmax(n * rowH, 1));
    for (int i = 0; i < n; ++i)
    {
        auto cell = juce::Rectangle<int>(0, i * rowH, panel.getWidth(), rowH).reduced(2, 1);
        if (!rows[(size_t) i]->ba) rows[(size_t) i]->label.setBounds(cell.removeFromLeft(cell.getWidth() / 3));
        rows[(size_t) i]->ctl->setBounds(cell);
    }
}
}
