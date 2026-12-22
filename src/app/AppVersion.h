#pragma once
#include <juce_core/juce_core.h>

namespace micchain
{
// "v" + the build's version (JUCE_APPLICATION_VERSION_STRING, set by CMake for the app and the tests).
inline juce::String appVersionLabel()
{
#ifdef JUCE_APPLICATION_VERSION_STRING
    const juce::String v(JUCE_APPLICATION_VERSION_STRING);
#else
    const juce::String v;
#endif
    return "v" + (v.isNotEmpty() ? v : juce::String("0.0.0-dev"));
}
}
