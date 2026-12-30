// Issue #20: the system-wide mute shortcut. These register real hot keys for a moment (the destructor releases them) and send
// no key events: a press is a Carbon event posted to this process only.
#include <catch2/catch_test_macros.hpp>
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

TEST_CASE("hot key: a refused shortcut keeps the previous one; Off releases it")
{
    HotKey a([] {}), b([] {});
    CHECK(a.current() == MuteShortcut::off);
    if (!a.set(MuteShortcut::f13) || !b.set(MuteShortcut::controlOptionCommand0))
        SKIP("the shortcuts cannot be registered: in use, or no window server session");
    CHECK(a.set(MuteShortcut::f13)); // unchanged
    CHECK_FALSE(b.set(MuteShortcut::f13));
    CHECK(b.current() == MuteShortcut::controlOptionCommand0);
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
    deliverHotKeyEvent('MCmu', MuteShortcut::controlOptionCommandM);
    CHECK(presses == 1);
    REQUIRE(key.set(MuteShortcut::off));
    deliverHotKeyEvent('MCmu', MuteShortcut::f13); // already queued when the shortcut was released
    CHECK(presses == 1);
}

TEST_CASE("hot key: each shortcut registers and answers its own press")
{
    int presses = 0;
    HotKey key([&presses] { ++presses; });
    for (auto v : { MuteShortcut::controlOptionCommandM, MuteShortcut::controlOptionCommand0, MuteShortcut::f13 })
    {
        CAPTURE((int) v);
        if (!key.set(v)) SKIP("in use, or no window server session");
        const int before = presses;
        deliverHotKeyEvent('MCmu', v);
        CHECK(presses == before + 1);
    }
}
