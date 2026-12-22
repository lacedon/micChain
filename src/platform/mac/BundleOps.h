#pragma once
#include <juce_core/juce_core.h>

namespace micchain::mac
{
struct BundleInfo
{
    juce::String bundleId, version;
    juce::StringArray architectures; // "arm64", "x86_64"
};
BundleInfo readBundleInfo(const juce::File& app); // empty fields for whatever cannot be read (never cached)
bool isOnReadOnlyVolume(const juce::File&);
// Starts argv[0] with the rest as arguments, no output, and lets it outlive this process.
bool launchDetached(const juce::StringArray& argv);
}
