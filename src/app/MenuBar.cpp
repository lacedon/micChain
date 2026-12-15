#include "MenuBar.h"

namespace micchain
{
std::vector<TrayItem> buildTrayMenuModel(const TrayState& s)
{
    TrayItem presets { "Presets", TrayId::presetBase - 1, false, !s.presets.isEmpty(), {} };
    for (int i = 0; i < s.presets.size(); ++i)
        presets.children.push_back({ s.presets[i], TrayId::presetBase + i, s.presets[i] == s.currentPreset, true, {} });
    return {
        { s.status, -1, false, false, {} },
        { {}, 0, false, true, {} },
        { "Processing On", TrayId::processing, s.processing, true, {} },
        presets,
        { "Open MicChain", TrayId::open, false, true, {} },
        { "Launch at Login", TrayId::login, s.launchAtLogin, true, {} },
        { {}, 0, false, true, {} },
        { "Quit", TrayId::quit, false, true, {} },
    };
}

// Native NSMenu dropdowns ignore item ids and only run Item::action, so every item carries one.
static void fill(juce::PopupMenu& m, const std::vector<TrayItem>& items, const ChoiceFn& choose)
{
    for (auto& i : items)
    {
        if (i.id == 0) m.addSeparator();
        else if (!i.children.empty() || i.label == "Presets")
        {
            juce::PopupMenu sub;
            fill(sub, i.children, choose);
            m.addSubMenu(i.label, sub, i.enabled);
        }
        else
        {
            juce::PopupMenu::Item item(i.label);
            item.itemID = i.id;
            item.isEnabled = i.enabled;
            item.isTicked = i.ticked;
            const int id = i.id;
            const juce::String name = i.label;
            if (id > 0) item.action = [choose, id, name] { choose(id, id >= TrayId::presetBase ? name : juce::String()); };
            m.addItem(item);
        }
    }
}

juce::PopupMenu buildTrayPopupMenu(const std::vector<TrayItem>& model, const ChoiceFn& choose)
{
    juce::PopupMenu m;
    fill(m, model, choose);
    return m;
}

MenuBar::MenuBar()
{
    // Template-style monochrome icon: a microphone capsule + stand.
    juce::Image img(juce::Image::ARGB, 44, 44, true);
    juce::Graphics g(img);
    g.setColour(juce::Colours::black);
    g.fillRoundedRectangle(15.f, 4.f, 14.f, 22.f, 7.f);
    g.drawEllipse(10.f, 12.f, 24.f, 22.f, 2.5f);
    g.fillRect(20.f, 33.f, 4.f, 7.f);
    g.fillRect(14.f, 38.f, 16.f, 3.f);
    setIconImage(img, img);
    setIconTooltip("MicChain");
}

void MenuBar::mouseDown(const juce::MouseEvent&)
{
    // JUCE synthesises mouseUp right after mouseDown, which dismisses an async PopupMenu instantly;
    // the native status-item dropdown is modal and avoids that.
    if (!getState) return;
    showDropdownMenu(buildTrayPopupMenu(buildTrayMenuModel(getState()), [this](int id, const juce::String& preset)
    {
        if (onChoice) onChoice(id, preset);
    }));
}
}
