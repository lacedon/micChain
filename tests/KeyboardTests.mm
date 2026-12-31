#include <catch2/catch_test_macros.hpp>
#include "platform/Keyboard.h"
#import <AppKit/AppKit.h>

TEST_CASE("platform: a held key is told from a new key press (#133)", "[platform][focus]")
{
    // An event in this process' own queue only; no other app sees it.
    const auto receive = [](NSEvent* e)
    {
        [NSApp postEvent:e atStart:YES];
        NSEvent* got = [NSApp nextEventMatchingMask:NSEventMaskFromType(e.type) untilDate:[NSDate dateWithTimeIntervalSinceNow:2]
                                             inMode:NSDefaultRunLoopMode dequeue:YES];
        REQUIRE(got != nil);
        REQUIRE(NSApp.currentEvent.type == e.type);
    };
    const auto key = [](NSEventType type, bool repeat)
    {
        return [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil
                              characters:@" " charactersIgnoringModifiers:@" " isARepeat:repeat keyCode:49];
    };
    @autoreleasepool
    {
        [NSApplication sharedApplication]; // made only when a test first needs it
        receive(key(NSEventTypeKeyDown, false));
        CHECK_FALSE(micchain::platform::isKeyRepeat());
        receive(key(NSEventTypeKeyDown, true));
        CHECK(micchain::platform::isKeyRepeat());
        receive(key(NSEventTypeKeyUp, false));
        CHECK_FALSE(micchain::platform::isKeyRepeat());
        // no key event at all; also leaves no held key behind for the other tests
        receive([NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0
                                    context:nil subtype:0 data1:0 data2:0]);
        CHECK_FALSE(micchain::platform::isKeyRepeat());
    }
}
