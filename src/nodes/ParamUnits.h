#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace micchain
{
// Float-param attributes: unit label (shown by the Inspector) and clean value text (no float noise).
inline juce::AudioParameterFloatAttributes units(const juce::String& unit)
{
    return juce::AudioParameterFloatAttributes()
        .withLabel(unit)
        .withStringFromValueFunction([unit](float v, int)
        {
            return juce::String(v, unit.isEmpty() ? 2 : (unit == "Hz" && std::abs(v) >= 100.f) ? 0 : 1);
        });
}
}
