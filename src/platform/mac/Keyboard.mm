#include "platform/Keyboard.h"
#import <AppKit/AppKit.h>

namespace micchain::platform
{
bool isKeyRepeat()
{
    NSEvent* e = NSApp.currentEvent;
    return e.type == NSEventTypeKeyDown && e.isARepeat; // isARepeat throws if the event is not a key event
}
}
