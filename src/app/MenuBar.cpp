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

static void fill(juce::PopupMenu& m, const std::vector<TrayItem>& items)
{
    for (auto& i : items)
    {
        if (i.id == 0) m.addSeparator();
        else if (!i.children.empty() || i.label == "Presets")
        {
            juce::PopupMenu sub;
            fill(sub, i.children);
            m.addSubMenu(i.label, sub, i.enabled);
        }
        else m.addItem(i.id, i.label, i.enabled, i.ticked);
    }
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
    if (!getState) return;
    const auto model = buildTrayMenuModel(getState());
    juce::PopupMenu m;
    fill(m, model);
    const auto presets = getState().presets;
    m.showMenuAsync({}, [this, presets](int id)
    {
        if (id <= 0 || !onChoice) return;
        const int i = id - TrayId::presetBase;
        onChoice(id, i >= 0 && i < presets.size() ? presets[i] : juce::String());
    });
}
}
