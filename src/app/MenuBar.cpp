#include "MenuBar.h"

namespace micchain
{
std::vector<TrayItem> buildTrayMenuModel(const TrayState& s)
{
    TrayItem presets { "Presets", TrayId::presetBase - 1, false, !s.presets.isEmpty(), {} };
    for (int i = 0; i < s.presets.size(); ++i)
        presets.children.push_back({ s.presets[i], TrayId::presetBase + i, s.presets[i] == s.currentPreset, true, {} });
    std::vector<TrayItem> items {
        { s.status, -1, false, false, {} },
        { {}, 0, false, true, {} },
        presets,
        { "Open MicChain", TrayId::open, false, true, {} },
        { {}, 0, false, true, {} },
        { "Quit", TrayId::quit, false, true, {} },
    };
    if (s.updateLabel.isNotEmpty()) items.insert(items.begin() + 2, { s.updateLabel, TrayId::update, false, s.updateEnabled, {} });
    if (s.saveFailing) items.insert(items.begin() + 1, { "Changes are not being saved", -1, false, false, {} });
    return items;
}

std::vector<TrayItem> buildAppMenuModel(const AppMenuState& s)
{
    using theme::ThemeMode;
    auto item = [&](const char* label, int id, ThemeMode m) { return TrayItem { label, id, s.themeMode == m, true, {} }; };
    TrayItem themes { "Theme", AppMenuId::theme, false, true,
                      { item("Light", AppMenuId::themeLight, ThemeMode::light), item("Dark", AppMenuId::themeDark, ThemeMode::dark),
                        item("Auto (match macOS)", AppMenuId::themeAuto, ThemeMode::automatic) } };
    std::vector<TrayItem> items { themes, { "Launch at Login", AppMenuId::login, s.launchAtLogin, true, {} }, { {}, 0, false, true, {} } };
    if (s.updateLabel.isNotEmpty()) items.push_back({ s.updateLabel, AppMenuId::update, false, s.updateEnabled, {} });
    items.push_back({ "Check for Updates...", AppMenuId::checkUpdates, false, true, {} });
    items.push_back({ "Check Automatically", AppMenuId::autoCheck, s.autoCheck, true, {} });
    return items;
}

std::optional<theme::ThemeMode> themeModeForAppMenuId(int id)
{
    using theme::ThemeMode;
    switch (id)
    {
        case AppMenuId::themeLight: return ThemeMode::light;
        case AppMenuId::themeDark: return ThemeMode::dark;
        case AppMenuId::themeAuto: return ThemeMode::automatic;
        default: return std::nullopt;
    }
}
}
