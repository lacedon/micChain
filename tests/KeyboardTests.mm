#include <catch2/catch_test_macros.hpp>
#include "platform/Keyboard.h"
#import <AppKit/AppKit.h>

TEST_CASE("platform: a held key is told from a new key press (#133)", "[platform][focus]")
{
    // An event in this process' own queue only; no other app sees it.
    const auto receive = [](NSEventType type, bool repeat)
    {
        NSEvent* e = [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil
                                    characters:@" " charactersIgnoringModifiers:@" " isARepeat:repeat keyCode:49];
        [NSApp postEvent:e atStart:YES];
        NSEvent* got = [NSApp nextEventMatchingMask:NSEventMaskKeyDown | NSEventMaskKeyUp untilDate:[NSDate dateWithTimeIntervalSinceNow:2]
                                             inMode:NSDefaultRunLoopMode dequeue:YES];
        REQUIRE(got != nil);
        REQUIRE(NSApp.currentEvent.type == type);
    };
    @autoreleasepool
    {
        [NSApplication sharedApplication]; // made only when a test first needs it
        receive(NSEventTypeKeyDown, false);
        CHECK_FALSE(micchain::platform::isKeyRepeat());
        receive(NSEventTypeKeyDown, true);
        CHECK(micchain::platform::isKeyRepeat());
        receive(NSEventTypeKeyUp, false); // also leaves no held key behind for the other tests
        CHECK_FALSE(micchain::platform::isKeyRepeat());
    }
}
