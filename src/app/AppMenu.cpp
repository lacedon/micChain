#include "app/AppMenu.h"

namespace micchain
{
namespace
{
juce::PopupMenu toPopup(const std::vector<TrayItem>& items)
{
    juce::PopupMenu m;
    for (auto& i : items)
    {
        if (i.id == 0) m.addSeparator();
        else if (!i.children.empty()) m.addSubMenu(i.label, toPopup(i.children), i.enabled);
        else m.addItem(i.id, i.label, i.enabled, i.ticked);
    }
    return m;
}
}

AppMenu::AppMenu(SettingsStore& s, Hooks h) : store(s), hooks(std::move(h)), mode(s.themeMode()) { apply(); }

void AppMenu::apply()
{
    if (hooks.applyPalette) hooks.applyPalette(theme::resolve(mode, hooks.osIsDark && hooks.osIsDark()));
}

std::vector<TrayItem> AppMenu::model() const
{
    return buildAppMenuModel({ mode, hooks.loginEnabled && hooks.loginEnabled() });
}

juce::PopupMenu AppMenu::popupMenu() const { return toPopup(model()); }

void AppMenu::osAppearanceChanged()
{
    if (mode == theme::ThemeMode::automatic) apply();
}

void AppMenu::choose(int id)
{
    if (const auto m = themeModeForAppMenuId(id))
    {
        mode = *m;
        apply(); // applied even if it cannot be saved: it lasts for this session
        if (!store.setThemeMode(mode) && hooks.showError) hooks.showError("Could not save the theme setting to " + store.file().getFullPathName() + ".");
    }
    else if (id == AppMenuId::login)
    {
        const bool on = hooks.loginEnabled && hooks.loginEnabled();
        const auto err = hooks.setLoginEnabled ? hooks.setLoginEnabled(!on) : juce::String();
        if (err.isNotEmpty() && hooks.showError) hooks.showError("Launch at login failed: " + err);
    }
    else return;
    if (onChanged) onChanged();
}
}
