// Issue #7: the settings in the macOS app menu (theme + launch at login), with the OS pieces faked.
#include <catch2/catch_test_macros.hpp>
#include "app/AppMenu.h"
using namespace micchain;
using Mode = theme::ThemeMode;

namespace
{
struct Fix
{
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("micchain-appmenu", "", false);
    SettingsStore store { dir };
    bool osDark = false, login = false;
    juce::String loginError, lastError;
    int loginSets = 0, changed = 0;
    std::vector<const theme::Palette*> applied;
    std::unique_ptr<AppMenu> menu;

    ~Fix() { menu.reset(); dir.deleteRecursively(); }
    AppMenu::Hooks hooks()
    {
        AppMenu::Hooks h;
        h.osIsDark = [this] { return osDark; };
        h.loginEnabled = [this] { return login; };
        h.setLoginEnabled = [this](bool on) { ++loginSets; if (loginError.isEmpty()) login = on; return loginError; };
        h.applyPalette = [this](const theme::Palette& p) { applied.push_back(&p); };
        h.showError = [this](const juce::String& e) { lastError = e; };
        return h;
    }
    AppMenu& make()
    {
        menu = std::make_unique<AppMenu>(store, hooks());
        menu->onChanged = [this] { ++changed; };
        return *menu;
    }
    const theme::Palette& lastPalette() const { return *applied.back(); }
};

const TrayItem* find(const std::vector<TrayItem>& v, int id) // anywhere in the tree (the items sit under "Settings")
{
    for (auto& i : v)
    {
        if (i.id == id) return &i;
        if (auto* c = find(i.children, id)) return c;
    }
    return nullptr;
}
}

TEST_CASE("app menu: starts with the stored theme applied (dark stored, OS light -> dark)")
{
    Fix f;
    f.store.setThemeMode(Mode::dark);
    f.make();
    REQUIRE_FALSE(f.applied.empty());
    CHECK(&f.lastPalette() == &theme::dark());
    CHECK(f.menu->themeMode() == Mode::dark);
}

TEST_CASE("app menu: with nothing stored it is Auto and follows the OS")
{
    Fix f;
    f.osDark = true;
    f.make();
    CHECK(f.menu->themeMode() == Mode::automatic);
    CHECK(&f.lastPalette() == &theme::dark());

    Fix g;
    g.make();
    CHECK(&g.lastPalette() == &theme::light());
}

TEST_CASE("app menu: choosing a theme applies it, saves it and tells the menu to refresh")
{
    Fix f;
    f.make();
    f.menu->choose(AppMenuId::themeDark);
    CHECK(&f.lastPalette() == &theme::dark());
    CHECK(f.store.themeMode() == Mode::dark);
    CHECK(f.changed == 1);
    CHECK(find(f.menu->model(), AppMenuId::theme)->children[1].ticked);

    f.menu->choose(AppMenuId::themeLight);
    CHECK(&f.lastPalette() == &theme::light());
    CHECK(f.store.themeMode() == Mode::light);

    f.menu->choose(AppMenuId::themeAuto);
    CHECK(f.store.themeMode() == Mode::automatic);
    CHECK(&f.lastPalette() == &theme::light()); // the OS is light
}

TEST_CASE("app menu: a saved choice survives a restart")
{
    Fix f;
    f.make();
    f.menu->choose(AppMenuId::themeDark);
    f.menu.reset();
    f.applied.clear();
    f.make();
    CHECK(f.menu->themeMode() == Mode::dark);
    CHECK(&f.lastPalette() == &theme::dark());
}

TEST_CASE("app menu: Auto re-applies when the OS appearance changes; Light and Dark ignore it")
{
    Fix f;
    f.make();
    REQUIRE(&f.lastPalette() == &theme::light());
    f.osDark = true;
    f.menu->osAppearanceChanged();
    CHECK(&f.lastPalette() == &theme::dark());
    f.osDark = false;
    f.menu->osAppearanceChanged();
    CHECK(&f.lastPalette() == &theme::light());

    f.menu->choose(AppMenuId::themeLight);
    const auto n = f.applied.size();
    f.osDark = true;
    f.menu->osAppearanceChanged();
    CHECK(f.applied.size() == n);
    CHECK(&f.lastPalette() == &theme::light());
}

TEST_CASE("app menu: Launch at Login toggles through the login item and shows the real state")
{
    Fix f;
    f.make();
    CHECK_FALSE(find(f.menu->model(), AppMenuId::login)->ticked);
    f.menu->choose(AppMenuId::login);
    CHECK(f.loginSets == 1);
    CHECK(f.login);
    CHECK(find(f.menu->model(), AppMenuId::login)->ticked);
    CHECK(f.changed == 1);
    f.menu->choose(AppMenuId::login);
    CHECK_FALSE(f.login);
    CHECK_FALSE(find(f.menu->model(), AppMenuId::login)->ticked);
}

TEST_CASE("app menu: a failing login item reports the error and the tick stays truthful")
{
    Fix f;
    f.make();
    f.loginError = "not allowed";
    f.menu->choose(AppMenuId::login);
    CHECK(f.lastError.contains("not allowed"));
    CHECK(f.lastError.containsIgnoreCase("launch at login"));
    CHECK_FALSE(find(f.menu->model(), AppMenuId::login)->ticked);
    CHECK(f.changed == 1); // the menu is refreshed anyway so it shows the OS state
}

TEST_CASE("app menu: the login state is read from the OS each time (it can change in System Settings)")
{
    Fix f;
    f.make();
    f.login = true;
    CHECK(find(f.menu->model(), AppMenuId::login)->ticked);
}

TEST_CASE("app menu: a theme that cannot be saved is still applied, and the user is told")
{
    Fix f;
    f.dir.replaceWithText("a file where the settings directory should be");
    f.make();
    f.menu->choose(AppMenuId::themeDark);
    CHECK(&f.lastPalette() == &theme::dark());
    CHECK(f.lastError.containsIgnoreCase("save"));
    f.dir.deleteFile();
}

TEST_CASE("app menu: unknown ids are ignored")
{
    Fix f;
    f.make();
    const auto n = f.applied.size();
    f.menu->choose(0);
    f.menu->choose(9999);
    CHECK(f.applied.size() == n);
    CHECK(f.changed == 0);
    CHECK(f.loginSets == 0);
}

namespace
{
juce::StringArray labels(const juce::PopupMenu& m)
{
    juce::StringArray out;
    juce::PopupMenu::MenuItemIterator it(m);
    while (it.next()) out.add(it.getItem().text + (it.getItem().isTicked ? " [on]" : "") + (it.getItem().subMenu != nullptr ? " >" : ""));
    return out;
}
juce::PopupMenu sub(const juce::PopupMenu& m, const juce::String& name)
{
    juce::PopupMenu::MenuItemIterator it(m);
    while (it.next()) if (it.getItem().text == name && it.getItem().subMenu != nullptr) return *it.getItem().subMenu;
    return {};
}
}

TEST_CASE("app menu: the PopupMenu has Theme (submenu, one tick) and Launch at Login")
{
    Fix f;
    f.login = true;
    f.make();
    f.menu->choose(AppMenuId::themeDark);
    const auto popup = f.menu->popupMenu();
    CHECK(labels(popup) == juce::StringArray { "Theme >", "Launch at Login [on]", "", "Check for Updates...", "Check Automatically [on]" });
    CHECK(labels(sub(popup, "Theme")) == juce::StringArray { "Light", "Dark [on]", "Auto (match macOS)" });
}

TEST_CASE("app menu: it is its own menu bar item called Settings (like Terminal's Shell), not part of the app menu")
{
    Fix f;
    f.login = true;
    f.make();
    CHECK(f.menu->getMenuBarNames() == juce::StringArray { "Settings" });
    CHECK(labels(f.menu->getMenuForIndex(0, "Settings"))
          == juce::StringArray { "Theme >", "Launch at Login [on]", "", "Check for Updates...", "Check Automatically [on]" });
    CHECK(labels(f.menu->getMenuForIndex(1, "")).isEmpty()); // no other menus
    f.menu->choose(AppMenuId::themeLight);
    CHECK(labels(sub(f.menu->getMenuForIndex(0, "Settings"), "Theme")) == juce::StringArray { "Light [on]", "Dark", "Auto (match macOS)" }); // rebuilt on every open
}

TEST_CASE("app menu: selections in the Settings menu are routed to choose()")
{
    Fix f;
    f.make();
    f.menu->menuItemSelected(AppMenuId::themeDark, 0);
    CHECK(f.menu->themeMode() == Mode::dark);
    f.menu->menuItemSelected(AppMenuId::login, 0);
    CHECK(f.login);
}

TEST_CASE("app menu: the update items call the updater, and Check Automatically is saved")
{
    Fix f;
    int checks = 0, starts = 0;
    auto h = f.hooks();
    h.updateLabel = [] { return juce::String("Update to v0.2.0"); };
    h.updateEnabled = [] { return true; };
    h.checkForUpdates = [&] { ++checks; };
    h.startUpdate = [&] { ++starts; };
    AppMenu menu(f.store, h);
    CHECK(labels(menu.popupMenu()).contains("Update to v0.2.0"));
    menu.choose(AppMenuId::checkUpdates);
    menu.choose(AppMenuId::update);
    CHECK(checks == 1);
    CHECK(starts == 1);
    menu.choose(AppMenuId::autoCheck);
    CHECK_FALSE(f.store.autoCheckUpdates());
    CHECK_FALSE(find(menu.model(), AppMenuId::autoCheck)->ticked);
}
