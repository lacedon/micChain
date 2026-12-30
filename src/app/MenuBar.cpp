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
        { "Mute Microphone", TrayId::mute, s.muted, true, {} },
        presets,
        { "Open MicChain", TrayId::open, false, true, {} },
        { {}, 0, false, true, {} },
        { "Quit", TrayId::quit, false, true, {} },
    };
    if (s.updateLabel.isNotEmpty()) items.insert(items.begin() + 3, { s.updateLabel, TrayId::update, false, s.updateEnabled, {} });
    if (s.shortcutRefused) items.insert(items.begin() + 1, { "Mute shortcut is used by another app", -1, false, false, {} });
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
    auto key = [&](const char* label, int id) { return TrayItem { label, id, s.muteShortcut == muteShortcutForAppMenuId(id), true, {} }; };
    TrayItem shortcuts { "Mute Shortcut", AppMenuId::muteShortcut, false, true,
                         { key("Off", AppMenuId::muteOff), key("Control-Shift-Command-M", AppMenuId::muteM),
                           key("Control-Shift-Command-0", AppMenuId::mute0), key("F13", AppMenuId::muteF13) } };
    std::vector<TrayItem> items { themes, { "Launch at Login", AppMenuId::login, s.launchAtLogin, true, {} }, shortcuts,
                                  { {}, 0, false, true, {} } };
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

std::optional<MuteShortcut> muteShortcutForAppMenuId(int id)
{
    switch (id)
    {
        case AppMenuId::muteOff: return MuteShortcut::off;
        case AppMenuId::muteM: return MuteShortcut::controlShiftCommandM;
        case AppMenuId::mute0: return MuteShortcut::controlShiftCommand0;
        case AppMenuId::muteF13: return MuteShortcut::f13;
        default: return std::nullopt;
    }
}
}
