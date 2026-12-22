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

TEST_CASE("tray menu: layout, ticks and status")
{
    TrayState s; s.status = "Running"; s.launchAtLogin = true;
    s.presets = { "a", "b" }; s.currentPreset = "b";
    auto m = buildTrayMenuModel(s);
    REQUIRE(m.size() == 7);
    CHECK(m[0].label == "Running");
    CHECK_FALSE(m[0].enabled);
    CHECK(m[1].id == 0);
    CHECK(m[2].label == "Presets");
    CHECK(find(m, TrayId::login)->ticked);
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
        CHECK(((i.id >= -1 && i.id <= TrayId::quit) || i.id >= TrayId::presetBase - 1));
    }
}

TEST_CASE("login item status mapping")
{
    CHECK_FALSE(mac::loginStatusIsOn(0));
    CHECK(mac::loginStatusIsOn(1));
    CHECK(mac::loginStatusIsOn(2));
    CHECK_FALSE(mac::loginStatusIsOn(3));
}

TEST_CASE("tray NSMenu built from the model")
{
    TrayState s; s.status = "Running"; s.presets = { "a", "b" }; s.currentPreset = "b";
    auto d = mac::describeTrayMenu(buildTrayMenuModel(s));
    const juce::StringArray expected { "Running [disabled]", "-", "Presets", "  a", "  b [on]", "Open MicChain", "Launch at Login", "-", "Quit" };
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
