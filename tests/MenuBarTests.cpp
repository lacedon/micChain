#include <catch2/catch_test_macros.hpp>
#include "app/MenuBar.h"
#include "platform/mac/LoginItem.h"

using namespace micchain;

static const TrayItem* find(const std::vector<TrayItem>& v, int id)
{
    for (auto& i : v) if (i.id == id) return &i;
    return nullptr;
}

TEST_CASE("tray menu: layout, ticks and status")
{
    TrayState s; s.processing = true; s.status = "Running"; s.launchAtLogin = true;
    s.presets = { "a", "b" }; s.currentPreset = "b";
    auto m = buildTrayMenuModel(s);
    REQUIRE(m.size() == 8);
    CHECK(m[0].label == "Running");
    CHECK_FALSE(m[0].enabled);
    CHECK(m[1].id == 0);
    CHECK(find(m, TrayId::processing)->ticked);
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

TEST_CASE("tray menu: no presets disables submenu; off is unticked")
{
    auto m = buildTrayMenuModel({});
    CHECK_FALSE(find(m, TrayId::presetBase - 1)->enabled);
    CHECK_FALSE(find(m, TrayId::processing)->ticked);
}

TEST_CASE("login item status mapping")
{
    CHECK_FALSE(mac::loginStatusIsOn(0));
    CHECK(mac::loginStatusIsOn(1));
    CHECK(mac::loginStatusIsOn(2));
    CHECK_FALSE(mac::loginStatusIsOn(3));
}

TEST_CASE("tray popup menu: items, ticks and actions call the handler")
{
    TrayState s; s.processing = true; s.status = "Running"; s.presets = { "a", "b" }; s.currentPreset = "b";
    int gotId = 0; juce::String gotPreset;
    auto pm = buildTrayPopupMenu(buildTrayMenuModel(s), [&](int id, const juce::String& p) { gotId = id; gotPreset = p; });

    std::vector<juce::PopupMenu::Item> top;
    for (juce::PopupMenu::MenuItemIterator it(pm); it.next();) top.push_back(it.getItem());
    REQUIRE(top.size() == 8);
    CHECK(top[2].text == "Processing On");
    CHECK(top[2].isTicked);
    CHECK_FALSE(top[0].isEnabled);
    CHECK(top[0].action == nullptr); // status line is inert

    top[2].action();
    CHECK(gotId == TrayId::processing);
    CHECK(gotPreset.isEmpty());
    top.back().action();
    CHECK(gotId == TrayId::quit);

    REQUIRE(top[3].subMenu != nullptr);
    std::vector<juce::PopupMenu::Item> presets;
    for (juce::PopupMenu::MenuItemIterator it(*top[3].subMenu); it.next();) presets.push_back(it.getItem());
    REQUIRE(presets.size() == 2);
    CHECK(presets[1].isTicked);
    presets[1].action();
    CHECK(gotId == TrayId::presetBase + 1);
    CHECK(gotPreset == "b");
}
