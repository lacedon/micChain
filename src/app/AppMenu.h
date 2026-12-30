#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "app/MenuBar.h"
#include "persistence/SettingsStore.h"

namespace micchain
{
// The app's settings as a menu bar item of its own, "Settings" (like Terminal's Shell menu, next to the app menu): Theme (Light / Dark / Auto),
// Launch at Login, Mute Shortcut and updates. It is a MenuBarModel with one menu; Main.cpp installs it with setMacMainMenu and calls menuItemsChanged() after a
// change. The menu is rebuilt from the current state every time it opens.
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
        std::function<juce::String()> updateLabel;           // see Updater::menuLabel
        std::function<bool()> updateEnabled;
        std::function<void()> startUpdate, checkForUpdates;
        std::function<MuteShortcut()> muteShortcut;          // what is registered; missing = Off
        std::function<bool(MuteShortcut)> setMuteShortcut;   // false: refused, the previous one stays
    };
    AppMenu(SettingsStore&, Hooks); // applies the stored theme straight away
    ~AppMenu() override = default;

    theme::ThemeMode themeMode() const { return mode; }
    std::vector<TrayItem> model() const;        // buildAppMenuModel for the current state
    juce::PopupMenu popupMenu() const;          // the model as a PopupMenu (the Settings menu)
    void choose(int id);                        // an item of this menu; anything else is ignored
    void osAppearanceChanged();                 // call when the OS switches light/dark: re-applies if the mode is Auto

    std::function<void()> onChanged;            // after any state change

    juce::StringArray getMenuBarNames() override { return { "Settings" }; }
    juce::PopupMenu getMenuForIndex(int index, const juce::String&) override { return index == 0 ? popupMenu() : juce::PopupMenu(); }
    void menuItemSelected(int menuItemID, int) override { choose(menuItemID); }

private:
    void apply();
    SettingsStore& store;
    Hooks hooks;
    theme::ThemeMode mode;
};
}
