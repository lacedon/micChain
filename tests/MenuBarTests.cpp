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
    TrayState s; s.mode = ListenMode::On; s.status = "Running"; s.launchAtLogin = true;
    s.presets = { "a", "b" }; s.currentPreset = "b";
    auto m = buildTrayMenuModel(s);
    REQUIRE(m.size() == 11);
    CHECK(m[0].label == "Running");
    CHECK_FALSE(m[0].enabled);
    CHECK(m[1].id == 0);
    CHECK(m[2].label == "Listening: Off");
    CHECK(m[3].label == "Listening: On");
    CHECK(m[4].label == "Listening: Auto");
    CHECK(m[2].id == TrayId::listenOff); CHECK(m[3].id == TrayId::listenOn); CHECK(m[4].id == TrayId::listenAuto);
    CHECK_FALSE(m[2].ticked); CHECK(m[3].ticked); CHECK_FALSE(m[4].ticked);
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

TEST_CASE("tray menu: exactly the current listen mode is ticked")
{
    const std::pair<ListenMode, int> rows[] = { { ListenMode::Off, TrayId::listenOff }, { ListenMode::On, TrayId::listenOn }, { ListenMode::Auto, TrayId::listenAuto } };
    for (auto [mode, tickedId] : rows)
    {
        TrayState s; s.mode = mode;
        auto m = buildTrayMenuModel(s);
        for (int id : { TrayId::listenOff, TrayId::listenOn, TrayId::listenAuto })
        {
            INFO("mode " << (int) mode << " id " << id);
            REQUIRE(find(m, id) != nullptr);
            CHECK(find(m, id)->ticked == (id == tickedId));
            CHECK(find(m, id)->enabled);
        }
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
    TrayState s; s.mode = ListenMode::Auto; s.status = "Running"; s.presets = { "a", "b" }; s.currentPreset = "b";
    auto d = mac::describeTrayMenu(buildTrayMenuModel(s));
    const juce::StringArray expected { "Running [disabled]", "-", "Listening: Off", "Listening: On", "Listening: Auto [on]", "Compare: Raw mic", "Presets", "  a", "  b [on]",
                                       "Open MicChain", "Launch at Login", "-", "Quit" };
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

TEST_CASE("tray menu: Auto item is disabled when the sink is not a loopback device")
{
    TrayState s;
    CHECK(find(buildTrayMenuModel(s), TrayId::listenAuto)->enabled);
    s.autoAvailable = false;
    CHECK_FALSE(find(buildTrayMenuModel(s), TrayId::listenAuto)->enabled);
    CHECK(find(buildTrayMenuModel(s), TrayId::listenOn)->enabled);
}

TEST_CASE("tray menu: Compare: Raw mic item is ticked only in raw mode")
{
    TrayState s;
    REQUIRE(find(buildTrayMenuModel(s), TrayId::rawCompare) != nullptr);
    CHECK(find(buildTrayMenuModel(s), TrayId::rawCompare)->label == "Compare: Raw mic");
    CHECK_FALSE(find(buildTrayMenuModel(s), TrayId::rawCompare)->ticked);
    s.rawCompare = true;
    CHECK(find(buildTrayMenuModel(s), TrayId::rawCompare)->ticked);
    CHECK(mac::describeTrayMenu(buildTrayMenuModel(s)).contains("Compare: Raw mic [on]"));
}
