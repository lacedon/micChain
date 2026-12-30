#include <sys/stat.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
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

TEST_CASE("settings: the mute shortcut defaults to Control-Shift-Command-M and round-trips (#20)")
{
    TempDir t;
    SettingsStore s(t.dir);
    CHECK(s.muteShortcut() == MuteShortcut::controlShiftCommandM);
    for (auto v : { MuteShortcut::off, MuteShortcut::controlShiftCommandM, MuteShortcut::controlShiftCommand0, MuteShortcut::f13 })
    {
        CHECK(s.setMuteShortcut(v));
        CHECK(SettingsStore(t.dir).muteShortcut() == v);
    }
    s.file().replaceWithText("<settings muteShortcut=\"f99\"/>");
    CHECK(s.muteShortcut() == MuteShortcut::controlShiftCommandM);
}

TEST_CASE("settings: a file without the mute setting reads as unmuted (#20)")
{
    TempDir t;
    t.dir.createDirectory();
    SettingsStore s(t.dir);
    s.file().replaceWithText("<settings themeMode=\"dark\"/>");
    CHECK_FALSE(s.muted());
    CHECK(s.themeMode() == Mode::dark);
}

TEST_CASE("settings: a mute state that cannot be saved is reported until a later save works (#20)")
{
    TempDir t;
    SettingsStore s(t.dir);
    CHECK(s.problem().isEmpty());
    t.dir.replaceWithText("a file where the directory should be");
    CHECK_FALSE(s.setMuted(true));
    CHECK(s.problem() == "Mute is not being saved: MicChain may start unmuted next time.");
    s.retry();
    CHECK(s.problem().isNotEmpty());

    SECTION("retry writes it")
    {
        t.dir.deleteFile();
        s.retry();
        CHECK(s.problem().isEmpty());
        CHECK(SettingsStore(t.dir).muted());
    }
    SECTION("so does saving another setting")
    {
        t.dir.deleteFile();
        CHECK(s.setThemeMode(Mode::dark));
        CHECK(s.problem().isEmpty());
        CHECK(SettingsStore(t.dir).muted());
        CHECK(SettingsStore(t.dir).themeMode() == Mode::dark);
    }
    SECTION("unmuting again leaves nothing to warn about: the next launch is unmuted anyway")
    {
        CHECK_FALSE(s.setMuted(false));
        CHECK(s.problem().isEmpty());
    }
    t.dir.deleteRecursively();
}

TEST_CASE("settings: an unmute that cannot be saved says MicChain may start muted (#20)")
{
    TempDir t;
    SettingsStore s(t.dir);
    CHECK(s.setMuted(true));
    ::chmod(t.dir.getFullPathName().toRawUTF8(), 0555);
    CHECK_FALSE(s.setMuted(false));
    CHECK(s.problem() == "Unmute is not being saved: MicChain may start muted next time.");
    ::chmod(t.dir.getFullPathName().toRawUTF8(), 0755);
    s.retry();
    CHECK(s.problem().isEmpty());
    CHECK_FALSE(s.muted());
}

TEST_CASE("settings: a damaged file is kept as a copy and reported once, then reset (#20)")
{
    TempDir t;
    t.dir.createDirectory();
    SettingsStore s(t.dir);
    CHECK(s.resetIfUnreadable().isEmpty()); // no file
    s.file().replaceWithText("<settings muted=\"false\"/>");
    CHECK(s.resetIfUnreadable().isEmpty());

    // the last two are cut off after a whole attribute, which JUCE's parser accepts
    const juce::String damaged = GENERATE("<<< not xml", "", "<other/>", "<settings muted=\"true\"",
                                          "<?xml version=\"1.0\"?>\n<settings muted=\"true\" themeMode=\"dark\" ");
    s.file().replaceWithText(damaged);
    const auto before = s.file().loadFileAsString(); // replaceWithText changes the line endings
    const auto told = s.resetIfUnreadable();
    const auto copies = t.dir.findChildFiles(juce::File::findFiles, false, "settings.bad-*.xml");
    REQUIRE(copies.size() == 1);
    CHECK(copies[0].loadFileAsString() == before);
    CHECK(told.contains("mute"));
    CHECK(told.contains("reset"));
    CHECK(told.contains(copies[0].getFullPathName()));
    CHECK_FALSE(s.muted());
    CHECK(s.resetIfUnreadable().isEmpty());
}

TEST_CASE("settings: a damaged file is never replaced without keeping it (#20)")
{
    TempDir t;
    t.dir.createDirectory();
    SettingsStore s(t.dir);
    s.file().replaceWithText("<settings muted=\"true\" themeMode=\"dark\"");
    s.file().appendText(" <<<");
    const auto before = s.file().loadFileAsString();
    CHECK(s.setThemeMode(Mode::light)); // damaged while MicChain runs
    const auto copies = t.dir.findChildFiles(juce::File::findFiles, false, "settings.bad-*.xml");
    REQUIRE(copies.size() == 1);
    CHECK(copies[0].loadFileAsString() == before);
}

TEST_CASE("settings: a file that cannot be read is left alone and reported (#20)")
{
    TempDir t;
    SettingsStore s(t.dir);
    CHECK(s.setMuted(true));
    const auto before = s.file().loadFileAsString();
    ::chmod(s.file().getFullPathName().toRawUTF8(), 0);
    const auto told = s.resetIfUnreadable();
    CHECK(told.contains("mute"));
    CHECK(told.contains("permissions"));
    CHECK_FALSE(s.muted());
    CHECK_FALSE(s.setThemeMode(Mode::dark));
    CHECK_FALSE(s.setMuted(true));
    ::chmod(s.file().getFullPathName().toRawUTF8(), 0644);
    CHECK(s.file().loadFileAsString() == before);
}

TEST_CASE("settings: a damaged file in a read-only folder is not said to be reset (#20)")
{
    TempDir t;
    t.dir.createDirectory();
    SettingsStore s(t.dir);
    s.file().replaceWithText("<<< not xml");
    SECTION("no copy can be made") {}
    SECTION("a copy from before exists, but the file cannot be replaced")
    {
        t.dir.getChildFile("settings.bad-20260101-000000.xml").replaceWithText("<<< not xml");
    }
    ::chmod(t.dir.getFullPathName().toRawUTF8(), 0555);
    const auto told = s.resetIfUnreadable();
    ::chmod(t.dir.getFullPathName().toRawUTF8(), 0755);
    CHECK_FALSE(told.contains("were reset"));
    CHECK(told.contains("mute"));
    CHECK(told.contains("not replaced"));
    CHECK(s.file().loadFileAsString() == "<<< not xml");
}

TEST_CASE("settings: a saved mute state is not written again by every retry (#20)")
{
    TempDir t;
    SettingsStore s(t.dir);
    t.dir.replaceWithText("a file where the directory should be");
    CHECK_FALSE(s.setMuted(true));
    t.dir.deleteFile();
    s.retry();
    REQUIRE(s.file().deleteFile());
    s.retry(); // runs 4 times a second
    CHECK_FALSE(s.file().existsAsFile());
    CHECK(s.setMuted(true));
    REQUIRE(s.file().deleteFile());
    s.retry();
    CHECK_FALSE(s.file().existsAsFile());
}
