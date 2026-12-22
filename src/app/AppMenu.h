#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "app/MenuBar.h"
#include "persistence/SettingsStore.h"

namespace micchain
{
// The app settings in the macOS app menu (next to the Apple menu), under one "Settings" item: Theme (Light / Dark / Auto) and Launch at Login. It is a
// MenuBarModel with no menus of its own: Main.cpp installs it with setMacMainMenu(menu, &menu.popupMenu()) and re-installs on
// onChanged, because JUCE copies the extra items (their ticks) when they are set.
// Everything OS-specific comes in through Hooks so the logic is testable.
class AppMenu : public juce::MenuBarModel
{
public:
    struct Hooks
    {
        std::function<bool()> osIsDark;                      // the OS appearance (for Auto)
        std::function<bool()> loginEnabled;                  // read on every menu build: the user can change it in System Settings
        std::function<juce::String(bool)> setLoginEnabled;   // empty on success, else the error text
        std::function<void(const theme::Palette&)> applyPalette; // re-colour the UI (LookAndFeel + repaint)
        std::function<void(const juce::String&)> showError;
    };
    AppMenu(SettingsStore&, Hooks); // applies the stored theme straight away
    ~AppMenu() override = default;

    theme::ThemeMode themeMode() const { return mode; }
    std::vector<TrayItem> model() const;        // buildAppMenuModel for the current state
    juce::PopupMenu popupMenu() const;          // the model as a PopupMenu (the extra items of the app menu)
    void choose(int id);                        // a theme item or Launch at Login; anything else is ignored
    void osAppearanceChanged();                 // call when the OS switches light/dark: re-applies if the mode is Auto

    std::function<void()> onChanged;            // after any state change: refresh the installed menu

    juce::StringArray getMenuBarNames() override { return {}; }
    juce::PopupMenu getMenuForIndex(int, const juce::String&) override { return {}; }
    void menuItemSelected(int menuItemID, int) override { choose(menuItemID); }

private:
    void apply();
    SettingsStore& store;
    Hooks hooks;
    theme::ThemeMode mode;
};
}
