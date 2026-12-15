#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include "platform/mac/AggregateDevice.h"

namespace micchain
{
// JUCE's CoreAudio type identifies devices by NAME, so this looks up the JUCE device name for `agg`
// (via its CoreAudio name / uid), selects it for input+output, and requests sr / bufferSize.
// Returns true on success; otherwise false with `error` set. Caller reads the actual rate/buffer from
// dm.getCurrentAudioDevice().
bool openAggregate(juce::AudioDeviceManager& dm, const mac::AggregateDevice& agg, double sr, int bufferSize, juce::String& error);
}
