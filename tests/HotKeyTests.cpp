// Issue #20: the system-wide mute shortcut. These register real hot keys for a moment (the destructor releases them) and send
// no key events: a press is a Carbon event posted to this process only.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <juce_core/juce_core.h>
#include <Carbon/Carbon.h>
#include "platform/mac/HotKey.h"

using micchain::MuteShortcut;
using micchain::mac::HotKey;

namespace
{
void deliverHotKeyEvent(OSType signature, MuteShortcut id)
{
    EventRef event = nullptr;
    REQUIRE(CreateEvent(nullptr, kEventClassKeyboard, kEventHotKeyPressed, 0, kEventAttributeNone, &event) == noErr);
    const EventHotKeyID hotKey { signature, (UInt32) id };
    REQUIRE(SetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, sizeof(hotKey), &hotKey) == noErr);
    SendEventToEventTarget(event, GetEventDispatcherTarget());
    ReleaseEvent(event);
}
}

TEST_CASE("hot key: changing the shortcut releases the old one") // first: a leaked key would make the others skip
{
    HotKey a([] {}), b([] {});
    if (!a.set(MuteShortcut::f13) || !a.set(MuteShortcut::controlShiftCommandM))
        SKIP("the shortcuts cannot be registered: in use, or no window server session");
    CHECK(b.set(MuteShortcut::f13));
}

TEST_CASE("hot key: the key and the modifiers of each choice")
{
    const auto check = [](MuteShortcut s, int code, int modifiers)
    {
        const auto chord = micchain::mac::keyChord(s);
        CHECK(chord.keyCode == (unsigned) code);
        CHECK(chord.modifiers == (unsigned) modifiers);
    };
    // nothing with Control-Option: that is VoiceOver's own modifier
    check(MuteShortcut::controlShiftCommandM, kVK_ANSI_M, controlKey | shiftKey | cmdKey);
    check(MuteShortcut::controlShiftCommand0, kVK_ANSI_0, controlKey | shiftKey | cmdKey);
    check(MuteShortcut::f13, kVK_F13, 0);
}

// What is really registered. Only an exclusive registration refuses another app's, and macOS shows that only between two
// processes: the second one (see tests/Main.cpp) asks for the key and modifiers that each choice stands for.
TEST_CASE("hot key: another app is refused exactly the chosen key and modifiers")
{
    const auto [choice, code, modifiers] = GENERATE(table<MuteShortcut, int, int>({
        { MuteShortcut::controlShiftCommandM, kVK_ANSI_M, controlKey | shiftKey | cmdKey },
        { MuteShortcut::controlShiftCommand0, kVK_ANSI_0, controlKey | shiftKey | cmdKey },
        { MuteShortcut::f13, kVK_F13, 0 },
    }));
    CAPTURE((int) choice);
    HotKey key([] {});
    if (!key.set(choice)) SKIP("in use, or no window server session");
    const auto self = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
    juce::ChildProcess other;
    REQUIRE(other.start(juce::StringArray { self, "--try-hot-key", juce::String(code), juce::String(modifiers) }));
    const bool finished = other.waitForProcessToFinish(10000);
    if (!finished) other.kill();
    REQUIRE(finished);
    CHECK(other.getExitCode() == 3); // refused; 4 = it got the shortcut too, so MicChain holds something else
}

TEST_CASE("hot key: a refused shortcut keeps the previous one; Off releases it")
{
    HotKey a([] {}), b([] {});
    CHECK(a.current() == MuteShortcut::off);
    if (!a.set(MuteShortcut::f13) || !b.set(MuteShortcut::controlShiftCommand0))
        SKIP("the shortcuts cannot be registered: in use, or no window server session");
    CHECK(a.set(MuteShortcut::f13)); // unchanged
    CHECK_FALSE(b.set(MuteShortcut::f13));
    CHECK(b.current() == MuteShortcut::controlShiftCommand0);
    REQUIRE(a.set(MuteShortcut::off));
    CHECK(a.current() == MuteShortcut::off);
    CHECK(b.set(MuteShortcut::f13));
    CHECK(b.current() == MuteShortcut::f13);
}

TEST_CASE("hot key: destroying it releases the shortcut")
{
    {
        HotKey a([] {});
        if (!a.set(MuteShortcut::f13)) SKIP("F13 cannot be registered");
    }
    HotKey b([] {});
    CHECK(b.set(MuteShortcut::f13));
}

TEST_CASE("hot key: only a press of its own registered shortcut calls back")
{
    int presses = 0;
    HotKey key([&presses] { ++presses; });
    if (!key.set(MuteShortcut::f13)) SKIP("F13 cannot be registered");
    deliverHotKeyEvent('MCmu', MuteShortcut::f13);
    CHECK(presses == 1);
    deliverHotKeyEvent('plug', MuteShortcut::f13); // a hosted plugin's own hot key
    deliverHotKeyEvent('MCmu', MuteShortcut::controlShiftCommandM);
    CHECK(presses == 1);
    REQUIRE(key.set(MuteShortcut::off));
    deliverHotKeyEvent('MCmu', MuteShortcut::f13); // already queued when the shortcut was released
    CHECK(presses == 1);
}

TEST_CASE("hot key: each shortcut registers and answers its own press")
{
    int presses = 0;
    HotKey key([&presses] { ++presses; });
    for (auto v : { MuteShortcut::controlShiftCommandM, MuteShortcut::controlShiftCommand0, MuteShortcut::f13 })
    {
        CAPTURE((int) v);
        if (!key.set(v)) SKIP("in use, or no window server session");
        const int before = presses;
        deliverHotKeyEvent('MCmu', v);
        CHECK(presses == before + 1);
    }
}
