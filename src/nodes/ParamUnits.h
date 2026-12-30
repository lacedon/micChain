#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace micchain
{
// The whole text, apart from surrounding spaces, is one finite number. JUCE alone reads "nan" and "inf" as numbers and other text as 0.
inline bool isNumber(const juce::String& padded)
{
    const auto text = padded.trimCharactersAtStart(" ").trimCharactersAtEnd(" ");
    if (text.fromFirstOccurrenceOf("e", false, true).length() > 4) return false; // JUCE overflows on a huge exponent: 1e4294967297 would be 10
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
            const float v = text.getFloatValue(); // JUCE reads "nan" and "inf"; no range limits NaN
            return std::isfinite(v) ? v : 0.f;    // 0, as for any other text that is not a number
        });
}
}
