#pragma once
#include <juce_core/juce_core.h>

// Foundation's rules for text and links.
namespace micchain::mac
{
// Control and format characters (also zero-width and direction ones) and line separators.
bool isInvisible(juce::juce_wchar);
// `location` as a browser reads it on the page `from` (RFC 3986); empty if it is no URL.
juce::String resolveUrl(const juce::String& from, const juce::String& location);
}
