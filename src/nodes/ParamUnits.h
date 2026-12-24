#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace micchain
{
// The whole text is one finite number. JUCE alone reads "nan" and "inf" as numbers and other text as 0.
inline bool isNumber(const juce::String& text)
{
    auto rest = text.getCharPointer();
    const double v = juce::CharacterFunctions::readDoubleValue(rest);
    return rest.isEmpty() && text.containsAnyOf("0123456789") && text.containsOnly("0123456789+-.eE") && std::isfinite((float) v);
}

// Float-param attributes: unit label (shown by the Inspector) and clean value text (no float noise).
inline juce::AudioParameterFloatAttributes units(const juce::String& unit)
{
    return juce::AudioParameterFloatAttributes()
        .withLabel(unit)
        .withStringFromValueFunction([unit](float v, int)
        {
            return juce::String(v, unit.isEmpty() ? 2 : (unit == "Hz" && std::abs(v) >= 100.f) ? 0 : 1);
        })
        .withValueFromStringFunction([](const juce::String& text)
        {
            const float v = text.getFloatValue(); // no range limits NaN
            return std::isnan(v) ? 0.f : v;       // 0, as for any other text that is not a number
        });
}
}
