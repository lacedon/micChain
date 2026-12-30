#include "platform/Text.h"
#import <Foundation/Foundation.h>

namespace micchain::platform
{
bool isInvisible(juce::juce_wchar c)
{
    // controlCharacterSet is the Unicode categories Cc and Cf
    return [NSCharacterSet.controlCharacterSet longCharacterIsMember:(UTF32Char) c]
        || [NSCharacterSet.newlineCharacterSet longCharacterIsMember:(UTF32Char) c];
}

juce::String resolveUrl(const juce::String& from, const juce::String& location)
{
    @autoreleasepool
    {
        NSURL* base = [NSURL URLWithString:[NSString stringWithUTF8String:from.toRawUTF8()]];
        NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:location.toRawUTF8()] relativeToURL:base];
        // standardizedURL: NSURL keeps the "." and ".." of a path that starts with "/"
        return url == nil ? juce::String() : juce::String::fromUTF8(url.absoluteURL.standardizedURL.absoluteString.UTF8String);
    }
}
}
