#pragma once

// What JUCE does not tell about the keyboard. One implementation per platform: platform/mac/Keyboard.mm.
namespace micchain::platform
{
// Whether the key press being handled now is a repeated one, because the key is held down. Message thread.
bool isKeyRepeat();
}
