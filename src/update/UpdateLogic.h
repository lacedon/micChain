#pragma once
#include <optional>
#include <juce_core/juce_core.h>

// Pure parts of the in-app updater: no network, no files.
namespace micchain::update
{
// "X.Y.Z" or "vX.Y.Z" and nothing else. Local builds ("0.1.0-5-gabc-dirty", "0.0.0-dev") are not stable versions.
bool isStableVersion(const juce::String&);
// Numeric X.Y.Z comparison; anything after the numbers is ignored.
bool isNewer(const juce::String& candidate, const juce::String& current);

struct Release
{
    juce::String version; // without the "v"
    juce::String zipName, zipUrl, sumsUrl;
};
struct ParsedRelease
{
    std::optional<Release> release;
    juce::String error; // set when release is empty
};
// Parses the GitHub "get a release" JSON. allowLocal also accepts file: asset links (local test feed).
ParsedRelease parseRelease(const juce::String& json, const juce::String& arch, bool allowLocal = false);

// The lower-case SHA-256 of fileName in a `shasum -a 256` listing; empty if it is not there.
juce::String checksumFor(const juce::String& sums, const juce::String& fileName);
}
