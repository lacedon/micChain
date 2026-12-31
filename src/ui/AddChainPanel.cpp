#include "ui/AddChainPanel.h"
#include "ui/Inspector.h"
#include "engine/PluginScanner.h"

namespace micchain
{
namespace
{
constexpr int viewTop = 52;          // the list scrolls below the fixed title
constexpr int itemW = 172, itemH = 23, itemPitch = 31, listY = 65 - viewTop;
constexpr int resultLineH = 16;
}

void OutlinedButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    auto& lf = getLookAndFeel();
    lf.drawButtonBackground(g, *this, juce::Colours::transparentBlack, over, down);
    g.setColour(juce::Colour(theme::current().ink).withMultipliedAlpha(isEnabled() ? 1.f : theme::disabledAlpha));
    g.setFont(theme::font(theme::fontLabel, true));
    g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(8).withTrimmedRight(4), juce::Justification::centredLeft, true);
}

void AddChainPanel::LinesLabel::paint(juce::Graphics& g)
{
    const auto lines = juce::StringArray::fromLines(getText());
    cache.resize((size_t) lines.size());
    g.setColour(findColour(juce::Label::textColourId));
    for (int i = 0, y = 0; i < lines.size(); ++i, y += resultLineH)
    {
        if (!g.clipRegionIntersects({ 0, y, getWidth(), resultLineH })) continue;
        auto& glyphs = cache[(size_t) i];
        if (!glyphs)
        {
            // a trailing " (AU)" / " (VST3)" stays visible: only the name is cut
            const auto f = getFont();
            const auto& line = lines[i];
            const int split = line.endsWithChar(')') ? line.lastIndexOf(" (") : -1;
            const auto format = split < 0 ? juce::String() : line.substring(split);
            glyphs.emplace();
            glyphs->addCurtailedLineOfText(f, split < 0 ? line : line.substring(0, split), 0.f, 0.f,
                                           (float) getWidth() - std::ceil(juce::GlyphArrangement::getStringWidth(f, format)), true);
            glyphs->addLineOfText(f, format, glyphs->getBoundingBox(0, -1, true).getRight(), 0.f);
            glyphs->justifyGlyphs(0, glyphs->getNumGlyphs(), 0.f, (float) y, (float) getWidth(), (float) resultLineH, juce::Justification::centredLeft);
        }
        glyphs->draw(g);
    }
}

void AddChainPanel::LinesLabel::mouseMove(const juce::MouseEvent& e)
{
    setTooltip(juce::StringArray::fromLines(getText())[e.y / resultLineH]);
}

void AccentButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto accent = juce::Colour(theme::accent);
    const float alpha = busy ? theme::disabledAlpha : 1.f;
    g.setColour((busy ? accent : down ? accent.darker(0.1f) : over ? accent.brighter(0.1f) : accent).withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(getLocalBounds().toFloat(), theme::radius);
    g.setColour(juce::Colour(theme::onAccent).withMultipliedAlpha(alpha)); // the label stays dark in every theme
    g.setFont(theme::font(theme::fontLabel, true));
    g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(8).withTrimmedRight(4), juce::Justification::centredLeft, true);
}

void AddChainPanel::Content::paint(juce::Graphics& g)
{
    if (owner.scan.isVisible() && owner.scan.hasShadow()) theme::drawShadow(g, owner.scan.getBounds().toFloat(), theme::ctaShadow());
}

juce::String AddChainPanel::pluginsHelpText()
{
    // Matches PluginScanner::defaultCandidates (AU: every component registered with macOS; VST3: JUCE's default folders)
    // and isUsableEffect (effects only).
    // One fact per line: paths and "N ms" never wrap (LookAndFeelTests checks every help tip fits its lines).
    return "Scan Plugins finds AU and VST3 effects (instruments are skipped).\n"
           "AU: every Audio Unit registered with macOS\n"
           "VST3: /Library/Audio/Plug-Ins/VST3\n"
           "VST3: ~/Library/Audio/Plug-Ins/VST3\n"
           "Each plugin opens in its own editor window.";
}

void AddChainPanel::GroupButton::paintButton(juce::Graphics& g, bool over, bool)
{
    const auto f = theme::font(theme::fontBody);
    const float w = juce::GlyphArrangement::getStringWidth(f, getButtonText());
    if (over) { g.setColour(juce::Colour(theme::current().hover)); g.fillRoundedRectangle(getLocalBounds().toFloat(), theme::radius); }
    g.setColour(juce::Colour(theme::current().ink));
    g.setFont(f);
    g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centredLeft, true);
    // chevron: down when expanded, right when collapsed
    const float cx = w + 6.f, cy = (float) getHeight() * 0.5f;
    juce::Path p;
    if (open) { p.startNewSubPath(cx - 3.5f, cy - 1.5f); p.lineTo(cx, cy + 2.f); p.lineTo(cx + 3.5f, cy - 1.5f); }
    else { p.startNewSubPath(cx - 1.5f, cy - 3.5f); p.lineTo(cx + 2.f, cy); p.lineTo(cx - 1.5f, cy + 3.5f); }
    g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

AddChainPanel::AddChainPanel(const NodeRegistry& r, const juce::KnownPluginList& k) : registry(r), plugins(k)
{
    for (auto* l : std::initializer_list<juce::Label*> { &heading, &noPlugins, &result })
    {
        l->setBorderSize({});
        l->setJustificationType(juce::Justification::centredLeft);
        content.addChildComponent(*l);
    }
    heading.setFont(theme::font(theme::fontLabel, true));
    heading.setText("Plugins", juce::dontSendNotification);
    heading.setVisible(true);
    result.setFont(theme::font(theme::fontLabel));
    help.setTip(pluginsHelpText());
    content.addAndMakeVisible(help);
    noPlugins.setFont(theme::font(theme::fontBody));
    noPlugins.setText("No plugins found.", juce::dontSendNotification);
    scan.onClick = [this] { if (!scanning && onScan) onScan(); };
    theme::showKeyboardFocus(scan);
    content.addAndMakeVisible(scan);
    vp.setViewedComponent(&content, false);
    vp.setScrollBarsShown(true, false);
    vp.setScrollBarThickness(8);
    addAndMakeVisible(vp);
    refresh();
}

void AddChainPanel::refresh()
{
    // A button whose type or manufacturer is still there is used again: a new one would lose the keyboard focus.
    auto oldGroups = std::exchange(groups, {}); // what is left in them goes at the end
    auto oldItems = std::exchange(items, {});
    auto add = [&](const juce::String& label, const juce::String& typeId)
    {
        std::unique_ptr<OutlinedButton> kept;
        for (auto& o : oldItems) if (o != nullptr && o->getComponentID() == typeId) { kept = std::move(o); break; }
        const bool isNew = kept == nullptr;
        if (isNew) kept = std::make_unique<OutlinedButton>();
        auto& b = *items.emplace_back(std::move(kept));
        b.setButtonText("+ " + label);
        b.setTitle("Add " + label);
        if (!isNew) return &b;
        b.setComponentID(typeId);
        b.onClick = [this, typeId] { if (onAdd) onAdd(typeId); };
        theme::showKeyboardFocus(b);
        content.addAndMakeVisible(b);
        return &b;
    };
    for (auto& id : registry.ids())
        if (!id.startsWith("plugin:")) add(registry.displayName(id), id);
    numBuiltIns = items.size();
    for (auto& grp : buildPluginMenuModel(plugins))
    {
        auto& [btn, entries] = groups.emplace_back();
        for (auto& [o, _] : oldGroups) if (o != nullptr && o->getButtonText() == grp.manufacturer) { btn = std::move(o); break; }
        if (btn == nullptr)
        {
            btn = std::make_unique<GroupButton>(grp.manufacturer);
            btn->setTitle(grp.manufacturer + " plugins");
            btn->onClick = [this, m = grp.manufacturer]
            {
                if (!expanded.erase(m)) expanded.insert(m);
                resized(); // only visibility and positions change: the clicked button stays alive
            };
            theme::showKeyboardFocus(*btn);
            content.addAndMakeVisible(*btn);
        }
        for (auto& e : grp.entries) entries.push_back(add(e.label, e.typeId));
    }
    noPlugins.setVisible(groups.empty());
    if (!scanning) // the scan thread writes the blacklist, and JUCE does not lock it
    {
        juce::StringArray lines;
        if (status.isNotEmpty()) lines.add(status);
        if (const auto& failed = plugins.getBlacklistedFiles(); !failed.isEmpty())
        {
            lines.add("Failed to scan (scan again to retry):");
            for (auto& id : failed) lines.add(failedPluginName(id));
        }
        result.setText(lines.joinIntoString("\n"), juce::dontSendNotification);
    }
    if (!scanning) scan.setButtonText(groups.empty() ? "Scan Plugins" : "Rescan");
    resized();
}

void AddChainPanel::setScanStatus(bool isScanning, const juce::String& text)
{
    scanning = isScanning;
    scan.setBusy(scanning);
    if (scanning) scan.setButtonText(text);
    else { status = text; scan.setTooltip(text); refresh(); }
    resized();
}

OutlinedButton* AddChainPanel::itemButton(const juce::String& text) const
{
    for (auto& i : items) if (i->isVisible() && i->getButtonText() == text) return i.get();
    return nullptr;
}

juce::Button* AddChainPanel::groupButton(const juce::String& m) const
{
    for (auto& [b, _] : groups) if (b->getButtonText() == m) return b.get();
    return nullptr;
}

void AddChainPanel::paint(juce::Graphics& g) { body::drawTitle(g, "Add Chain"); }

void AddChainPanel::resized()
{
    vp.setBounds(0, viewTop, getWidth(), juce::jmax(0, getHeight() - viewTop));
    int y = listY;
    for (size_t i = 0; i < numBuiltIns; ++i, y += itemPitch) items[i]->setBounds(body::pad, y, itemW, itemH);
    y += 12 - (itemPitch - itemH); // heading 12 px below the last built-in
    const auto bold = theme::font(theme::fontLabel, true);
    const int headW = (int) std::ceil(juce::GlyphArrangement::getStringWidth(bold, "Plugins")) + 2;
    heading.setBounds(body::pad, y, headW, 16);
    help.setBounds(heading.getRight() + 2, heading.getBounds().getCentreY() - theme::HelpIcon::size / 2, theme::HelpIcon::size, theme::HelpIcon::size);
    y += 17;
    if (groups.empty())
    {
        noPlugins.setBounds(body::pad, y, 300, 20);
        scan.setBounds(body::pad, y + 24, itemW, itemH);
        y += 24 + itemPitch;
    }
    else
    {
        const int w = scanning ? juce::jmax(64, (int) juce::GlyphArrangement::getStringWidth(bold, scan.getButtonText()) + 16) : 64;
        scan.setBounds(help.getRight() + 6, heading.getY() - 1, w, 18);
    }
    result.setVisible(!scanning && result.getText().isNotEmpty());
    if (result.isVisible())
    {
        const int h = resultLineH * juce::StringArray::fromLines(result.getText()).size();
        result.setBounds(body::pad, y, getWidth() - 2 * body::pad, h);
        y += h + 8;
    }
    const auto regular = theme::font(theme::fontBody);
    for (auto& [btn, entries] : groups)
    {
        const bool open = isExpanded(btn->getButtonText());
        btn->open = open;
        btn->setBounds(20, y, (int) juce::GlyphArrangement::getStringWidth(regular, btn->getButtonText()) + 14, 20);
        btn->repaint();
        int iy = y + 21;
        for (auto* e : entries)
        {
            e->setVisible(open);
            if (open) { e->setBounds(24, iy, itemW, itemH); iy += itemPitch; }
        }
        y = open && !entries.empty() ? iy - itemPitch + 28 : y + 22;
    }
    content.setSize(vp.getWidth(), y + 12);
    content.repaint();
}
}
