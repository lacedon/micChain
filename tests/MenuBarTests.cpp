#include <catch2/catch_test_macros.hpp>
#include "app/MenuBar.h"
#include "platform/mac/LoginItem.h"
#include "platform/mac/StatusItem.h"

using namespace micchain;

static const TrayItem* find(const std::vector<TrayItem>& v, int id)
{
    for (auto& i : v) if (i.id == id) return &i;
    return nullptr;
}

static const TrayItem* findDeep(const std::vector<TrayItem>& v, int id)
{
    for (auto& i : v)
    {
        if (i.id == id) return &i;
        if (auto* c = findDeep(i.children, id)) return c;
    }
    return nullptr;
}

TEST_CASE("tray menu: layout, ticks and status")
{
    TrayState s; s.status = "Running";
    s.presets = { "a", "b" }; s.currentPreset = "b";
    auto m = buildTrayMenuModel(s);
    REQUIRE(m.size() == 7);
    CHECK(m[0].label == "Running");
    CHECK_FALSE(m[0].enabled);
    CHECK(m[1].id == 0);
    CHECK(m[2].label == "Mute Microphone");
    CHECK(m[3].label == "Presets");
    CHECK(find(m, TrayId::open) != nullptr);
    CHECK(m.back().label == "Quit");
    auto* p = find(m, TrayId::presetBase - 1);
    REQUIRE(p != nullptr);
    REQUIRE(p->children.size() == 2);
    CHECK_FALSE(p->children[0].ticked);
    CHECK(p->children[1].ticked);
    CHECK(p->children[1].id == TrayId::presetBase + 1);
}

TEST_CASE("tray menu: no presets disables submenu")
{
    auto m = buildTrayMenuModel({});
    CHECK_FALSE(find(m, TrayId::presetBase - 1)->enabled);
}

TEST_CASE("tray menu: no Listening or Compare items (the main window owns those)")
{
    TrayState s; s.presets = { "a" };
    for (auto& i : buildTrayMenuModel(s))
    {
        INFO(i.label);
        CHECK_FALSE(i.label.startsWith("Listening"));
        CHECK_FALSE(i.label.startsWith("Compare"));
        CHECK(((i.id >= -1 && i.id <= TrayId::mute) || i.id >= TrayId::presetBase - 1));
    }
}

TEST_CASE("login item status mapping")
{
    CHECK_FALSE(mac::loginStatusIsOn(0));
    CHECK(mac::loginStatusIsOn(1));
    CHECK(mac::loginStatusIsOn(2));
    CHECK_FALSE(mac::loginStatusIsOn(3));
}

TEST_CASE("login item: a refused registration says where to fix it")
{
    const juce::String domain = "SMAppServiceErrorDomain";
    CHECK(mac::loginErrorText(true, domain, 1, "sys").contains("Login Items"));
    CHECK(mac::loginErrorText(false, domain, 1, "sys") == "sys");
    CHECK(mac::loginErrorText(true, domain, 2, "sys") == "sys");
    CHECK(mac::loginErrorText(true, "NSPOSIXErrorDomain", 1, "sys") == "sys");
}

TEST_CASE("tray NSMenu built from the model")
{
    TrayState s; s.status = "Running"; s.presets = { "a", "b" }; s.currentPreset = "b";
    auto d = mac::describeTrayMenu(buildTrayMenuModel(s));
    const juce::StringArray expected { "Running [disabled]", "-", "Mute Microphone", "Presets", "  a", "  b [on]", "Open MicChain", "-", "Quit" };
    CHECK(d == expected);
}

TEST_CASE("tray NSMenu: no presets greys out the submenu")
{
    auto d = mac::describeTrayMenu(buildTrayMenuModel({}));
    CHECK(d.contains("Presets [disabled]"));
    CHECK_FALSE(d.contains("Processing On [on]"));
}

TEST_CASE("tray menu: stopped status shows in the first row")
{
    TrayState s; s.status = "Stopped (mic released)";
    CHECK(buildTrayMenuModel(s)[0].label == "Stopped (mic released)");
}

TEST_CASE("tray menu: Launch at Login lives in the app menu, not the tray")
{
    TrayState s; s.presets = { "a" };
    for (auto& i : buildTrayMenuModel(s)) CHECK(i.label != "Launch at Login");
}

TEST_CASE("app menu: the Settings menu holds Theme (a submenu) and Launch at Login")
{
    auto m = buildAppMenuModel({ theme::ThemeMode::dark, true });
    REQUIRE(m.size() == 6); // no update known
    CHECK(m[0].label == "Theme");
    CHECK(m[0].id == AppMenuId::theme);
    CHECK(m[1].label == "Launch at Login");
    CHECK(m[1].id == AppMenuId::login);
    CHECK(m[2].label == "Mute Shortcut");
    CHECK(m[2].id == AppMenuId::muteShortcut);
    CHECK(m[3].id == 0);
    CHECK(m[4].label == "Check for Updates...");
    CHECK(m[5].label == "Check Automatically");
}

TEST_CASE("app menu: a known update appears above Check for Updates, disabled while downloading")
{
    AppMenuState s;
    s.updateLabel = "Update to v0.2.0";
    s.updateEnabled = true;
    s.autoCheck = false;
    auto m = buildAppMenuModel(s);
    REQUIRE(m.size() == 7);
    CHECK(m[4].label == "Update to v0.2.0");
    CHECK(m[4].id == AppMenuId::update);
    CHECK(m[4].enabled);
    CHECK_FALSE(m[6].ticked);
    s.updateEnabled = false;
    CHECK_FALSE(buildAppMenuModel(s)[4].enabled);
}

TEST_CASE("tray menu: a known update has its own item")
{
    TrayState s;
    CHECK(find(buildTrayMenuModel(s), TrayId::update) == nullptr);
    s.updateLabel = "Update to v0.2.0";
    s.updateEnabled = true;
    const auto d = mac::describeTrayMenu(buildTrayMenuModel(s));
    CHECK(d.contains("Update to v0.2.0"));
    s.updateEnabled = false;
    CHECK_FALSE(find(buildTrayMenuModel(s), TrayId::update)->enabled);
}

TEST_CASE("app menu: Theme submenu with Light, Dark and Auto, exactly one ticked")
{
    using theme::ThemeMode;
    const std::pair<ThemeMode, int> modes[] = { { ThemeMode::light, AppMenuId::themeLight }, { ThemeMode::dark, AppMenuId::themeDark },
                                                { ThemeMode::automatic, AppMenuId::themeAuto } };
    for (auto [mode, tickedId] : modes)
    {
        auto m = buildAppMenuModel({ mode, false });
        const auto* theme =findDeep(m, AppMenuId::theme);
        REQUIRE(theme != nullptr);
        CHECK(theme->label == "Theme");
        REQUIRE(theme->children.size() == 3);
        CHECK(theme->children[0].label == "Light");
        CHECK(theme->children[1].label == "Dark");
        CHECK(theme->children[2].label == "Auto (match macOS)");
        for (auto& c : theme->children) CHECK(c.ticked == (c.id == tickedId));
    }
}

TEST_CASE("app menu: Launch at Login is ticked when on, and follows the state")
{
    auto on = buildAppMenuModel({ theme::ThemeMode::automatic, true });
    auto off = buildAppMenuModel({ theme::ThemeMode::automatic, false });
    REQUIRE( findDeep(on, AppMenuId::login) != nullptr);
    CHECK( findDeep(on, AppMenuId::login)->label == "Launch at Login");
    CHECK( findDeep(on, AppMenuId::login)->ticked);
    CHECK_FALSE( findDeep(off, AppMenuId::login)->ticked);
    CHECK( findDeep(off, AppMenuId::login)->enabled);
}

TEST_CASE("app menu: ids map back to theme modes")
{
    using theme::ThemeMode;
    CHECK(themeModeForAppMenuId(AppMenuId::themeLight) == ThemeMode::light);
    CHECK(themeModeForAppMenuId(AppMenuId::themeDark) == ThemeMode::dark);
    CHECK(themeModeForAppMenuId(AppMenuId::themeAuto) == ThemeMode::automatic);
    CHECK_FALSE(themeModeForAppMenuId(AppMenuId::login).has_value());
    CHECK_FALSE(themeModeForAppMenuId(AppMenuId::theme).has_value());
    CHECK_FALSE(themeModeForAppMenuId(0).has_value());
}

TEST_CASE("app menu: the ids do not clash with the tray's")
{
    for (int id : { AppMenuId::theme, AppMenuId::themeLight, AppMenuId::themeDark, AppMenuId::themeAuto, AppMenuId::login,
                    AppMenuId::muteShortcut, AppMenuId::muteOff, AppMenuId::muteM, AppMenuId::mute0, AppMenuId::muteF13 })
        CHECK(id > TrayId::mute);
}

TEST_CASE("tray menu: says when changes are not being saved")
{
    TrayState s; s.status = "Running"; s.updateLabel = "Update to v0.3.0";
    const auto fine = buildTrayMenuModel(s);
    s.saveFailing = true;
    const auto m = buildTrayMenuModel(s);
    REQUIRE(m.size() == fine.size() + 1);
    CHECK(m[1].label == "Changes are not being saved");
    CHECK_FALSE(m[1].enabled);
    CHECK(m[2].id == 0); // separator
}

TEST_CASE("tray menu: Mute Microphone is ticked while muted, and works also with audio stopped (#20)")
{
    TrayState s; s.status = "Stopped (mic released)";
    for (const bool muted : { false, true })
    {
        s.muted = muted;
        const auto m = buildTrayMenuModel(s);
        const auto* item = find(m, TrayId::mute);
        REQUIRE(item != nullptr);
        CHECK(item->label == "Mute Microphone");
        CHECK(item->enabled);
        CHECK(item->ticked == muted);
        CHECK(mac::describeTrayMenu(m).contains(muted ? "Mute Microphone [on]" : "Mute Microphone"));
    }
}

TEST_CASE("tray menu: Mute Microphone stays right under the status when an update is known (#20)")
{
    TrayState s; s.updateLabel = "Update to v0.3.0";
    const auto m = buildTrayMenuModel(s);
    CHECK(m[2].id == TrayId::mute);
    CHECK(m[3].id == TrayId::update);
}

TEST_CASE("status item: the icon and its accessibility title say when muted (#20)")
{
    CHECK(mac::describeStatusButton(false) == "mic.fill | MicChain | template"); // template: follows the menu bar's colour
    CHECK(mac::describeStatusButton(true) == "mic.slash.fill | MicChain, muted | template");
}

TEST_CASE("tray menu: one disabled line says the mute shortcut was refused (#20)")
{
    TrayState s; s.status = "Running";
    const juce::String line = "Mute shortcut is used by another app";
    CHECK_FALSE(mac::describeTrayMenu(buildTrayMenuModel(s)).joinIntoString("\n").contains(line));
    s.shortcutRefused = true;
    auto m = buildTrayMenuModel(s);
    CHECK(m[1].label == line);
    CHECK_FALSE(m[1].enabled);
    CHECK(mac::describeTrayMenu(m).contains(line + " [disabled]"));
    s.saveFailing = true;
    s.updateLabel = "Update to v0.3.0";
    m = buildTrayMenuModel(s);
    const juce::StringArray expected { "Running [disabled]", "Changes are not being saved [disabled]", line + " [disabled]", "-",
                                       "Mute Microphone", "Update to v0.3.0 [disabled]", "Presets [disabled]", "Open MicChain", "-", "Quit" };
    CHECK(mac::describeTrayMenu(m) == expected);
}
