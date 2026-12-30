#include "HotKey.h"
#import <Carbon/Carbon.h>
#include <utility>

namespace micchain::mac
{
namespace
{
constexpr OSType signature = 'MCmu'; // with the shortcut as the id: tells our presses from those of a hosted plugin's hot keys
}

struct HotKey::Impl
{
    std::function<void()> onPressed;
    MuteShortcut current = MuteShortcut::off;
    EventHotKeyRef key = nullptr;
    EventHandlerRef handler = nullptr;

    static OSStatus pressed(EventHandlerCallRef, EventRef event, void* self)
    {
        const auto& impl = *static_cast<Impl*>(self);
        EventHotKeyID id {};
        if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, nullptr, sizeof(id), nullptr, &id) != noErr
            || id.signature != signature || impl.current == MuteShortcut::off || id.id != (UInt32) impl.current)
            return eventNotHandledErr;
        impl.onPressed();
        return noErr;
    }
};

HotKey::HotKey(std::function<void()> onPressed) : impl(std::make_unique<Impl>())
{
    impl->onPressed = std::move(onPressed);
    const EventTypeSpec type { kEventClassKeyboard, kEventHotKeyPressed };
    InstallEventHandler(GetEventDispatcherTarget(), &Impl::pressed, 1, &type, impl.get(), &impl->handler);
}

HotKey::~HotKey()
{
    set(MuteShortcut::off);
    if (impl->handler != nullptr) RemoveEventHandler(impl->handler);
}

bool HotKey::set(MuteShortcut shortcut)
{
    if (shortcut == impl->current) return true;
    EventHotKeyRef key = nullptr;
    if (shortcut != MuteShortcut::off)
    {
        const auto chord = keyChord(shortcut);
        // Exclusive: the only mode in which macOS says that another app holds the shortcut.
        if (impl->handler == nullptr
            || RegisterEventHotKey(chord.keyCode, chord.modifiers, { signature, (UInt32) shortcut }, GetEventDispatcherTarget(),
                                   kEventHotKeyExclusive, &key) != noErr)
            return false;
    }
    if (impl->key != nullptr) UnregisterEventHotKey(impl->key);
    impl->key = key;
    impl->current = shortcut;
    return true;
}

MuteShortcut HotKey::current() const { return impl->current; }

KeyChord keyChord(MuteShortcut shortcut)
{
    // Not Control-Option: that is VoiceOver's modifier, and VO-Command-M is one of its commands.
    constexpr unsigned modifiers = controlKey | shiftKey | cmdKey;
    switch (shortcut)
    {
        case MuteShortcut::controlShiftCommandM: return { kVK_ANSI_M, modifiers };
        case MuteShortcut::controlShiftCommand0: return { kVK_ANSI_0, modifiers };
        case MuteShortcut::f13: return { kVK_F13, 0 };
        case MuteShortcut::off: break;
    }
    return {};
}
}
