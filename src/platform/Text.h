#pragma once
#include <juce_core/juce_core.h>

// The rules for text and links that JUCE does not have. One implementation per platform: platform/mac/Text.mm.
namespace micchain::platform
{
// A control or format character (also zero-width and direction ones) or a line separator: Unicode Cc, Cf, Zl, Zp.
bool isInvisible(juce::juce_wchar);
// `location` as a browser reads it on the page `from` (RFC 3986); empty if it is no URL.
juce::String resolveUrl(const juce::String& from, const juce::String& location);
}
