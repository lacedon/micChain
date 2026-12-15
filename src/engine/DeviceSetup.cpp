#include "engine/DeviceSetup.h"
#include <CoreAudio/CoreAudio.h>
namespace micchain
{
static juce::String coreAudioName(AudioObjectID id)
{
    AudioObjectPropertyAddress a { kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    CFStringRef s = nullptr; UInt32 sz = sizeof(s);
    if (AudioObjectGetPropertyData(id, &a, 0, nullptr, &sz, &s) != noErr || s == nullptr) return {};
    char buf[512] {};
    CFStringGetCString(s, buf, sizeof(buf), kCFStringEncodingUTF8);
    CFRelease(s);
    return juce::String::fromUTF8(buf);
}

bool openAggregate(juce::AudioDeviceManager& dm, const mac::AggregateDevice& agg, double sr, int bufferSize, juce::String& error)
{
    const auto name = coreAudioName(agg.audioObjectId());
    if (name.isEmpty()) { error = "Cannot read aggregate device name"; return false; }

    juce::AudioIODeviceType* type = nullptr;
    for (auto* t : dm.getAvailableDeviceTypes())
        if (t->getTypeName() == "CoreAudio") type = t;
    if (type == nullptr) { error = "CoreAudio device type unavailable"; return false; }
    type->scanForDevices(); // the aggregate was created after JUCE's last scan
    dm.setCurrentAudioDeviceType("CoreAudio", true);

    auto setup = dm.getAudioDeviceSetup();
    setup.inputDeviceName = setup.outputDeviceName = name;
    setup.sampleRate = sr;
    setup.bufferSize = bufferSize;
    setup.useDefaultInputChannels = setup.useDefaultOutputChannels = false;
    setup.inputChannels.setRange(0, 256, true);  // clipped to the device's real channel count
    setup.outputChannels.setRange(0, 256, true);
    error = dm.setAudioDeviceSetup(setup, true);
    if (error.isNotEmpty()) return false;
    if (dm.getCurrentAudioDevice() == nullptr) { error = "Device did not open: " + name; return false; }
    if (dm.getCurrentAudioDevice()->getCurrentSampleRate() != sr)
    {
        error = "Sample rate " + juce::String(dm.getCurrentAudioDevice()->getCurrentSampleRate()) + " != requested " + juce::String(sr);
        return false;
    }
    return true;
}
}
