#include "ui/Inspector.h"
#include "engine/PluginLoadGuard.h"
namespace micchain
{
void body::drawTitle(juce::Graphics& g, const juce::String& name)
{
    if (name.isEmpty()) return;
    const auto f = theme::font(theme::fontTitle, true);
    const juce::String prefix = "MicChain:";
    const float w = juce::GlyphArrangement::getStringWidth(f, prefix) + 5.f; // the design's gap is a bit narrower than a space
    const juce::Rectangle<float> r((float) pad, (float) titleY, 4000.f, (float) titleH);
    g.setFont(f);
    g.setColour(juce::Colour(theme::current().watermark));
    g.drawText(prefix, r, juce::Justification::centredLeft, false);
    g.setColour(juce::Colour(theme::current().ink));
    g.drawText(name, r.withTrimmedLeft(w), juce::Justification::centredLeft, false);
}

namespace
{
// c = nullopt: leave the text colour to the LookAndFeel, so it follows theme changes.
void styleLabel(juce::Label& l, bool bold, std::optional<juce::Colour> c = std::nullopt)
{
    l.setFont(theme::font(theme::fontLabel, bold));
    l.setBorderSize({});
    l.setJustificationType(juce::Justification::centredLeft);
    if (c.has_value()) l.setColour(juce::Label::textColourId, *c);
    l.setAccessible(false);
}
// Like HeaderBar's fillBox: rebuilds the items only when a label or enabled state changed; never fires onChange.
void fillItems(juce::ComboBox& box, const std::array<ListenItem, 3>& items, int selectedId)
{
    bool same = box.getNumItems() == (int) items.size();
    for (int i = 0; same && i < (int) items.size(); ++i)
        same = box.getItemText(i) == items[(size_t) i].label && box.isItemEnabled(i + 1) == items[(size_t) i].enabled;
    if (!same)
    {
        box.clear(juce::dontSendNotification);
        for (int i = 0; i < (int) items.size(); ++i) box.addItem(items[(size_t) i].label, i + 1);
        for (int i = 0; i < (int) items.size(); ++i) box.setItemEnabled(i + 1, items[(size_t) i].enabled);
    }
    box.setSelectedId(selectedId, juce::dontSendNotification);
}
juce::String statusHead(const juce::String& s) { return s.upToFirstOccurrenceOf(" | ", false, false); } // pollModel appends " | notes"
}

Inspector::Inspector()
{
    vp.setViewedComponent(&panel, false);
    vp.setScrollBarsShown(true, false);
    vp.setScrollBarThickness(8);
    for (auto* l : { &micLabel, &listenLabel, &outLabel, &chLabel, &monLabel, &levelLabel, &bufLabel }) styleLabel(*l, true);
    micLabel.setText("Microphone", juce::dontSendNotification);
    listenLabel.setText("Listening Mode", juce::dontSendNotification);
    outLabel.setText("Output", juce::dontSendNotification);
    chLabel.setText("Channels", juce::dontSendNotification);
    monLabel.setText("Testing output", juce::dontSendNotification);
    levelLabel.setText("Testing level", juce::dontSendNotification);
    bufLabel.setText("Buffer size", juce::dontSendNotification);
    for (auto* l : { &inNote, &note }) { styleLabel(*l, false, juce::Colour(theme::danger)); l->setJustificationType(juce::Justification::topLeft); }

    micPicker.setTitle("Microphone");
    micPicker.onChange = [this] { const auto i = micPicker.getSelectedItemIndex(); if (onMicChanged && i >= 0 && i < micUids.size()) onMicChanged(micUids[i]); };
    listenPicker.setTitle("Listen mode");
    listenPicker.onChange = [this] { const auto id = listenPicker.getSelectedId(); if (onListenModeChanged && id >= 1) onListenModeChanged((ListenMode) (id - 1)); };

    outPicker.setTitle("Output device"); chPicker.setTitle("Output channels");
    monPicker.setTitle("Testing output"); bufPicker.setTitle("Buffer size"); monSlider.setTitle("Testing level");
    outPicker.onChange = [this] { const auto i = outPicker.getSelectedItemIndex(); if (onSinkChanged && i >= 0 && i < sinkUids.size()) onSinkChanged(sinkUids[i]); };
    chPicker.onChange = [this] { const auto i = chPicker.getSelectedItemIndex(); if (onSinkChannelChanged && i >= 0) onSinkChannelChanged(i * 2); };
    monPicker.onChange = [this] { const auto i = monPicker.getSelectedItemIndex(); if (onMonitorChanged && i >= 0 && i < monitorUids.size()) onMonitorChanged(monitorUids[i]); };
    bufPicker.addItem("64", 1); bufPicker.addItem("128", 2);
    bufPicker.onChange = [this] { if (onBufferSizeChanged && bufPicker.getSelectedId() > 0) onBufferSizeChanged(bufPicker.getText().getIntValue()); };
    monSlider.setRange(-60.0, 0.0);
    muteOnNonNumericText(monSlider);
    monSlider.setTextValueSuffix(" dB");
    monSlider.setNumDecimalPlacesToDisplay(0);
    monSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 65, 20);
    monSlider.onValueChange = [this] { if (onMonitorGainChanged) onMonitorGainChanged((float) monSlider.getValue()); };
    // One sentence per line so "1-2" and "N ms" never wrap (LookAndFeelTests checks every help tip fits its lines).
    chHelp.setTip("The device's output channel pair MicChain writes to, e.g. 1-2.\n"
                  "Apps reading the virtual device must use the same pair.");
    // 2 x 64 more samples than 64: input and output buffers both count (LatencyInputs::totalMs)
    bufHelp.setTip("Samples per audio block.\n"
                   "64: lower latency, more CPU, higher risk of clicks.\n"
                   "128: more stable, adds about 2.7 ms at 48 kHz\n"
                   "(input and output buffers each add 64 samples).");
    monHelp.setTip("Lets you hear the processed mic on headphones or speakers.\n"
                   "It doesn't change what apps receive.\n"
                   "Testing level sets only this volume.");
    bhHelp.setTip("BlackHole is a free virtual audio device.\n"
                  "MicChain sends the processed mic to it.\n"
                  "In Zoom, Teams or OBS, pick \"BlackHole 2ch\" as the microphone.");
    bhButton.onClick = [this] { if (openUrl) openUrl(blackHoleUrl); };
    micSettings.onClick = [this] { if (openUrl) openUrl(micSettingsUrl); };
    retry.onClick = [this] { if (onRetry) onRetry(); };
    for (auto* c : std::initializer_list<juce::Component*> { &micPicker, &listenPicker, &outPicker, &chPicker, &monPicker, &bufPicker,
                                                             &bhButton, &micSettings, &retry })
        theme::showKeyboardFocus(*c);
}
Inspector::~Inspector() { if (controller) controller->removeChangeListener(this); }

void Inspector::clear(Mode m)
{
    rows.clear(); // attachments first: they reference the old node's params
    eq.reset();
    panel.removeAllChildren();
    removeAllChildren();
    lines.clear();
    titleName.clear();
    current = nullptr;
    mode = m;
    repaint();
}

void Inspector::setNode(NodeBase* n)
{
    clear(n ? Mode::node : Mode::none);
    current = n;
    if (n == nullptr) return;
    auto name = registry ? registry->displayName(n->getTypeId()) : juce::String();
    titleName = name.isEmpty() ? n->getName() : name;
    addAndMakeVisible(vp);
    if (n->getTypeId() == "eq") { eq = std::make_unique<EqCurveEditor>(n->apvts, n->getSampleRate() > 0 ? n->getSampleRate() : 48000.0); addAndMakeVisible(*eq); }
    for (auto* ap : n->getParameters())
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(ap);
        if (p == nullptr) continue;
        auto r = std::make_unique<Row>();
        auto text = p->getName(64) + (p->getLabel().isEmpty() ? "" : " (" + p->getLabel() + ")");
        styleLabel(r->label, true);
        r->label.setText(text, juce::dontSendNotification);
        juce::Component* c = nullptr;
        if (dynamic_cast<juce::AudioParameterBool*>(p))
        {
            auto b = std::make_unique<juce::ToggleButton>(); // label column carries the text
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
            s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 65, 20);
            r->sa = std::make_unique<juce::SliderParameterAttachment>(*p, *s);
            c = s.get(); r->ctl = std::move(s);
        }
        c->setComponentID(p->paramID);
        c->setTitle(text);
        c->setHelpText(text);
        if (r->sa == nullptr) theme::showKeyboardFocus(*c); // a slider's value field shows its text selected
        panel.addAndMakeVisible(r->label);
        panel.addAndMakeVisible(*c);
        rows.push_back(std::move(r));
    }
    resized();
}

void Inspector::showInput(const HeaderBar::Model& m)
{
    entry = ChainController::invalidId;
    clear(Mode::input);
    titleName = "Input";
    for (auto* c : std::initializer_list<juce::Component*> { &micLabel, &micPicker, &listenLabel, &listenPicker, &inNote }) addAndMakeVisible(*c);
    addChildComponent(micSettings);
    setInputModel(m);
    resized();
}

void Inspector::setInputModel(const HeaderBar::Model& m)
{
    if (mode != Mode::input) return;
    fillMicPicker(micPicker, micUids, m.devices, m.sinkUid, m.micUid, m.defaultInputUid, m.micFollowsDefault);
    fillItems(listenPicker, listenItemLabels(m.listenMode, statusHead(m.status), m.autoAvailable), (int) m.listenMode + 1);
    listenPicker.setTooltip(listenTooltip(m.autoAvailable));
    const auto status = statusHead(m.status);
    const bool error = status.startsWith("Error:");
    const bool offerSettings = m.micAccess == mac::MicAccess::denied && status == micGate(m.micAccess).status;
    auto noteText = error ? status : juce::String();
    if (offerSettings) noteText << "\nAllow MicChain in System Settings > Privacy & Security > Microphone."
                                   "\nIf it is already allowed, quit and reopen MicChain.";
    else if (m.micFollowsDefault && m.sinkUid.isNotEmpty() && m.defaultInputUid == m.sinkUid) // in every Listening Mode
        noteText = "The Mac's default input is MicChain's output,\nso MicChain would hear itself. Choose a microphone here,\n"
                   "or another input in System Settings > Sound."; // noteAt() counts these lines, it does not wrap
    if (noteText == inNote.getText()) return; // the button only changes with the text
    inNote.setText(noteText, juce::dontSendNotification);
    micSettings.setVisible(offerSettings);
    resized(); // the note's height follows its text
}

void Inspector::showOutput(const HeaderBar::Model& m)
{
    entry = ChainController::invalidId;
    clear(Mode::output);
    titleName = "Output";
    for (auto* c : std::initializer_list<juce::Component*> { &outLabel, &outPicker, &chLabel, &chPicker, &chHelp, &bufLabel, &bufPicker,
                                                             &bufHelp, &note, &bhButton, &bhHelp, &monLabel, &monPicker, &monHelp, &levelLabel, &monSlider })
        addAndMakeVisible(*c);
    sendLookAndFeelChange(); // a theme change does not reach controls that clear() took out; the "?" icons and the level's field store colours
    setOutputModel(m);
    resized();
}

void Inspector::setOutputModel(const HeaderBar::Model& m)
{
    if (mode != Mode::output) return;
    fillDevicePicker(outPicker, sinkUids, sinkCandidates(m.devices, m.micUid), m.bluetoothUids, m.sinkUid);
    fillChannelPicker(chPicker, m.devices, m.sinkUid, m.sinkChannel);
    fillDevicePicker(monPicker, monitorUids, monitorCandidates(m.devices, m.micUid, m.sinkUid), m.bluetoothUids, m.monitorUid, true);
    monSlider.setValue(m.monitorGainDb, juce::dontSendNotification);
    bufPicker.setSelectedId(m.bufferSize == 128 ? 2 : 1, juce::dontSendNotification);
    const bool level = monPicker.getSelectedItemIndex() > 0; // item 0 = None
    const bool install = !m.blackHoleInstalled;
    if (level == monSlider.isVisible() && install == bhButton.isVisible()) return;
    // JUCE would hand the focus of the hidden field to the first dropdown: a ring for a mouse user, and arrow keys that change the device.
    if (!level && monSlider.hasKeyboardFocus(true)) monSlider.giveAwayKeyboardFocus();
    levelLabel.setVisible(level); monSlider.setVisible(level);
    bhButton.setVisible(install); bhHelp.setVisible(install);
    resized();
}

void Inspector::setOutputNote(const juce::String& s)
{
    if (s == note.getText()) return;
    note.setText(s, juce::dontSendNotification);
    if (mode == Mode::output) resized();
}

void Inspector::showPluginMessage(const juce::String& pluginName)
{
    entry = ChainController::invalidId;
    clear(Mode::message);
    titleName = pluginName;
    lines.push_back({ "External plugin. Plugin's setting will open in new window.", true, std::nullopt });
}

void Inspector::showMissing(const juce::String& tileName, const juce::String& reason)
{
    entry = ChainController::invalidId;
    clear(Mode::message);
    titleName = tileName;
    lines.push_back({ "This plugin could not be loaded.", true, std::nullopt });
    if (reason.isNotEmpty()) lines.push_back({ reason, false, juce::Colour(theme::danger) });
    const juce::String advice = reason == skippedReason ? "Click Try again to load it" : "Reinstall the plugin";
    lines.push_back({ advice + ", or remove this node. Its saved state is kept.", false, std::nullopt });
    addAndMakeVisible(retry);
    resized();
}

juce::String Inspector::messageText() const
{
    juce::StringArray s;
    for (auto& l : lines) s.add(l.text);
    return s.joinIntoString("\n");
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

void Inspector::paint(juce::Graphics& g)
{
    body::drawTitle(g, titleName);
    int y = body::firstRowY;
    for (auto& l : lines)
    {
        g.setColour(l.colour.value_or(juce::Colour(theme::current().ink)));
        g.setFont(theme::font(theme::fontLabel, l.bold));
        g.drawText(l.text, body::pad, y, getWidth() - 2 * body::pad, body::rowH, juce::Justification::centredLeft, true);
        y += body::rowH;
    }
    if (mode == Mode::output && bhButton.isVisible() && bhButton.hasShadow()) theme::drawShadow(g, bhButton.getBounds().toFloat(), theme::ctaShadow());
    if (mode == Mode::input && micSettings.isVisible() && micSettings.hasShadow()) theme::drawShadow(g, micSettings.getBounds().toFloat(), theme::ctaShadow());
    if (retry.getParentComponent() == this && retry.hasShadow()) theme::drawShadow(g, retry.getBounds().toFloat(), theme::ctaShadow());
    if (mode == Mode::output && separatorY >= 0)
    {
        g.setColour(juce::Colour(theme::current().ink).withAlpha(0.25f));
        g.fillRect(body::pad, separatorY, getWidth() - 2 * body::pad, 1);
    }
}

void Inspector::resized()
{
    using namespace body;
    const int ctlW = juce::jmax(0, getWidth() - controlX - pad);
    if (retry.getParentComponent() == this) retry.setBounds(pad, firstRowY + (int) lines.size() * rowH + rowGap, 172, 23); // below the text
    // One row: label in the label column, control in the control column (dropdowns are 18 px, centred in the 20 px row).
    auto place = [&](juce::Label& label, juce::Component& c, int y)
    {
        label.setBounds(pad, y, labelW, rowH);
        if (dynamic_cast<juce::ComboBox*>(&c)) c.setBounds(controlX, y + 1, ctlW, rowH - 2);
        else if (dynamic_cast<juce::ToggleButton*>(&c)) c.setBounds(controlX, y, 24, rowH);
        else c.setBounds(controlX, y, ctlW, rowH);
    };
    // Rows stack with an 8 px gap between the controls' boxes (20 px, dropdowns 18 px): pitch 28 between sliders, 26 between
    // dropdowns, 27 between the two kinds. nextY(y, prev, next) is the row y after the row at y.
    auto boxH = [](const juce::Component* c) { return dynamic_cast<const juce::ComboBox*>(c) ? rowH - 2 : rowH; };
    auto nextY = [&](int y, const juce::Component* prev, const juce::Component* next) { return y + (boxH(prev) + boxH(next)) / 2 + rowGap; };
    if (mode == Mode::input || mode == Mode::output)
    {
        int y = firstRowY;
        const juce::Component* prev = nullptr;
        auto row = [&](juce::Label& l, juce::Component& c)
        {
            if (!c.isVisible()) return;
            if (prev) y = nextY(y, prev, &c);
            place(l, c, y);
            prev = &c;
        };
        auto noteAt = [&](juce::Label& n)
        {
            const int numLines = juce::StringArray::fromLines(n.getText()).size();
            n.setBounds(pad, prev ? nextY(y, prev, nullptr) : y, getWidth() - 2 * pad, n.getText().isEmpty() ? 0 : numLines * 16 + 2);
        };
        if (mode == Mode::input)
        {
            row(micLabel, micPicker); row(listenLabel, listenPicker); noteAt(inNote);
            if (micSettings.isVisible()) micSettings.setBounds(pad, inNote.getBottom() + rowGap, 172, 23); // Scan Plugins size
            repaint(); // the button's shadow lies outside its bounds
        }
        else
        {
            // "?" right after the label text, centred on the row
            auto helpAfter = [&](juce::Label& l, theme::HelpIcon& h)
            {
                const int textW = (int) std::ceil(juce::GlyphArrangement::getStringWidth(l.getFont(), l.getText()));
                h.setBounds(l.getX() + textW + 3, l.getBounds().getCentreY() - theme::HelpIcon::size / 2, theme::HelpIcon::size, theme::HelpIcon::size);
            };
            row(outLabel, outPicker); row(chLabel, chPicker); row(bufLabel, bufPicker);
            helpAfter(chLabel, chHelp); helpAfter(bufLabel, bufHelp);
            noteAt(note);
            int bottom = note.getHeight() > 0 ? note.getBottom() : y + rowH;
            if (bhButton.isVisible())
            {
                bhButton.setBounds(pad, bottom + rowGap, 172, 23); // Scan Plugins size
                bhHelp.setBounds(bhButton.getRight() + 6, bhButton.getBounds().getCentreY() - theme::HelpIcon::size / 2,
                                 theme::HelpIcon::size, theme::HelpIcon::size);
                bottom = bhButton.getBottom();
            }
            separatorY = bottom + 12; // output settings above, the "Testing" group below; 12 px either side
            y = separatorY + 1 + 12;
            prev = nullptr;
            row(monLabel, monPicker); row(levelLabel, monSlider);
            helpAfter(monLabel, monHelp);
            repaint();
        }
        return;
    }
    int top = firstRowY;
    if (eq)
    {
        eq->setBounds(pad, top, getWidth() - 2 * pad, juce::jmin(220, getHeight() / 2));
        top = eq->getBottom() + 16;
    }
    // The list starts a bit above its first row: room for that row's focus ring.
    constexpr int ringGap = theme::focusRingOutset;
    top -= ringGap;
    vp.setBounds(0, top, getWidth(), juce::jmax(0, getHeight() - top));
    int y = ringGap;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (i > 0) y = nextY(y, rows[i - 1]->ctl.get(), rows[i]->ctl.get());
        place(rows[i]->label, *rows[i]->ctl, y);
    }
    panel.setSize(vp.getWidth(), juce::jmax(rows.empty() ? 0 : y + rowH + rowGap, 1));
}
}
