#pragma once
#include <functional>
#include <memory>
#include "app/MuteShortcut.h"

namespace micchain::mac
{
// One system-wide hot key (Carbon: needs no Accessibility permission). Main thread only; onPressed runs there too.
// No JUCE here: Carbon's global names (Point, Component) would clash with it.
class HotKey
{
public:
    explicit HotKey(std::function<void()> onPressed);
    ~HotKey(); // releases the shortcut
    // Registers `shortcut` instead of the current one. false: it is refused (another app holds it) and nothing changed.
    bool set(MuteShortcut shortcut);
    MuteShortcut current() const; // what is really registered

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
