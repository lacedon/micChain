#include <catch2/catch_test_macros.hpp>
#include "persistence/SettingsStore.h"
using namespace micchain;
using Mode = theme::ThemeMode;

namespace
{
struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("micchain-settings", "", false);
    ~TempDir() { dir.deleteRecursively(); }
};
}

TEST_CASE("settings: the theme defaults to automatic when there is no file")
{
    TempDir t;
    SettingsStore s(t.dir);
    CHECK(s.themeMode() == Mode::automatic);
    CHECK_FALSE(s.file().existsAsFile());
}

TEST_CASE("settings: the theme mode round-trips through settings.xml, creating the directory")
{
    TempDir t;
    for (auto m : { Mode::light, Mode::dark, Mode::automatic })
    {
        {
            SettingsStore s(t.dir);
            CHECK(s.setThemeMode(m));
        }
        CHECK(SettingsStore(t.dir).themeMode() == m);
    }
    CHECK(SettingsStore(t.dir).file() == t.dir.getChildFile("settings.xml"));
}

TEST_CASE("settings: a corrupt file or an unknown value falls back to automatic")
{
    TempDir t;
    t.dir.createDirectory();
    SettingsStore s(t.dir);
    s.file().replaceWithText("<<< not xml");
    CHECK(s.themeMode() == Mode::automatic);
    s.file().replaceWithText("<settings themeMode=\"neon\"/>");
    CHECK(s.themeMode() == Mode::automatic);
    s.file().replaceWithText("<settings/>");
    CHECK(s.themeMode() == Mode::automatic);
}

TEST_CASE("settings: setting the mode keeps other attributes of the file")
{
    TempDir t;
    t.dir.createDirectory();
    SettingsStore s(t.dir);
    s.file().replaceWithText("<settings future=\"x\"/>");
    CHECK(s.setThemeMode(Mode::dark));
    CHECK(s.file().loadFileAsString().contains("future=\"x\""));
    CHECK(s.themeMode() == Mode::dark);
}

TEST_CASE("settings: setThemeMode fails (false) when the file cannot be written")
{
    TempDir t;
    t.dir.replaceWithText("a file where the directory should be");
    SettingsStore s(t.dir);
    CHECK_FALSE(s.setThemeMode(Mode::dark));
    CHECK(s.themeMode() == Mode::automatic);
    t.dir.deleteFile();
}

TEST_CASE("settings: automatic update checks are on by default and the choice round-trips beside the theme")
{
    TempDir t;
    SettingsStore s(t.dir);
    CHECK(s.autoCheckUpdates());
    CHECK(s.setThemeMode(Mode::dark));
    CHECK(s.setAutoCheckUpdates(false));
    CHECK_FALSE(SettingsStore(t.dir).autoCheckUpdates());
    CHECK(SettingsStore(t.dir).themeMode() == Mode::dark);
    CHECK(s.setAutoCheckUpdates(true));
    CHECK(SettingsStore(t.dir).autoCheckUpdates());
}

TEST_CASE("settings: mute is off by default and round-trips beside the theme (#20)")
{
    TempDir t;
    SettingsStore s(t.dir);
    CHECK_FALSE(s.muted());
    CHECK(s.setThemeMode(Mode::dark));
    CHECK(s.setMuted(true));
    CHECK(SettingsStore(t.dir).muted());
    CHECK(SettingsStore(t.dir).themeMode() == Mode::dark);
    CHECK(s.setMuted(false));
    CHECK_FALSE(SettingsStore(t.dir).muted());
    s.file().replaceWithText("<<< not xml");
    CHECK_FALSE(s.muted());
}

TEST_CASE("settings: the mute shortcut defaults to Control-Option-Command-M and round-trips (#20)")
{
    TempDir t;
    SettingsStore s(t.dir);
    CHECK(s.muteShortcut() == MuteShortcut::controlOptionCommandM);
    for (auto v : { MuteShortcut::off, MuteShortcut::controlOptionCommandM, MuteShortcut::controlOptionCommand0, MuteShortcut::f13 })
    {
        CHECK(s.setMuteShortcut(v));
        CHECK(SettingsStore(t.dir).muteShortcut() == v);
    }
    s.file().replaceWithText("<settings muteShortcut=\"f99\"/>");
    CHECK(s.muteShortcut() == MuteShortcut::controlOptionCommandM);
}
