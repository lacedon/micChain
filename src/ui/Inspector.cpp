#include "ui/Inspector.h"
namespace micchain
{
Inspector::Inspector() { title.setFont(juce::FontOptions(16.f, juce::Font::bold)); }
Inspector::~Inspector() { if (controller) controller->removeChangeListener(this); }

void Inspector::setNode(NodeBase* n)
{
    rows.clear(); // attachments first: they reference the old node's params
    eq.reset();
    removeAllChildren();
    current = n;
    if (n == nullptr) { title.setText({}, juce::dontSendNotification); return; }
    auto name = registry ? registry->displayName(n->getTypeId()) : juce::String();
    title.setText("Editing: " + (name.isEmpty() ? n->getName() : name), juce::dontSendNotification);
    addAndMakeVisible(title);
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
        if (!r->ba) addAndMakeVisible(r->label); // toggle shows its own text
        addAndMakeVisible(*c);
        rows.push_back(std::move(r));
    }
    resized();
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
    if (eq) eq->setBounds(b.removeFromTop(juce::jmin(220, b.getHeight() / 2)));
    // Param rows flow in columns of ~12 rows so 6-band EQ (24 params) still fits.
    const int rowH = 24, perCol = juce::jmax(1, b.getHeight() / rowH), n = (int) rows.size();
    const int cols = juce::jmax(1, (n + perCol - 1) / perCol), colW = b.getWidth() / cols;
    for (int i = 0; i < n; ++i)
    {
        auto cell = juce::Rectangle<int>(b.getX() + (i / perCol) * colW, b.getY() + (i % perCol) * rowH, colW, rowH).reduced(2, 1);
        if (!rows[(size_t) i]->ba) rows[(size_t) i]->label.setBounds(cell.removeFromLeft(cell.getWidth() / 3));
        rows[(size_t) i]->ctl->setBounds(cell);
    }
}
}
