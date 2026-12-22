#include "update/UpdateLogic.h"
#include <array>

namespace micchain::update
{
namespace
{
juce::String withoutV(const juce::String& v) { return v.startsWithIgnoreCase("v") ? v.substring(1) : v; }

std::array<int, 3> numbers(const juce::String& v)
{
    const auto parts = juce::StringArray::fromTokens(withoutV(v), ".-+", "");
    return { parts[0].getIntValue(), parts[1].getIntValue(), parts[2].getIntValue() };
}

bool isNumber(const juce::String& s) { return s.isNotEmpty() && s.length() < 9 && s.containsOnly("0123456789"); }
}

bool isStableVersion(const juce::String& v)
{
    const auto parts = juce::StringArray::fromTokens(withoutV(v), ".", "");
    return parts.size() == 3 && isNumber(parts[0]) && isNumber(parts[1]) && isNumber(parts[2]);
}

bool isNewer(const juce::String& candidate, const juce::String& current) { return numbers(candidate) > numbers(current); }

ParsedRelease parseRelease(const juce::String& json, const juce::String& arch, bool allowLocal)
{
    const auto root = juce::JSON::parse(json);
    const auto tag = root["tag_name"].toString();
    if (tag.isEmpty())
    {
        const auto message = root["message"].toString(); // GitHub's error body
        return { {}, message.isNotEmpty() ? "GitHub: " + message : juce::String("The release information could not be read.") };
    }
    if ((bool) root["draft"] || (bool) root["prerelease"] || !isStableVersion(tag))
        return { {}, "The latest release (" + tag + ") is not a stable release." };

    Release r;
    r.version = withoutV(tag);
    r.zipName = "MicChain-" + r.version + "-macOS-" + arch + ".zip";
    if (const auto* assets = root["assets"].getArray())
        for (const auto& a : *assets)
        {
            const auto name = a["name"].toString(), url = a["browser_download_url"].toString();
            if (!(url.startsWith("https://") || (allowLocal && url.startsWith("file:")))) continue;
            if (name == r.zipName) r.zipUrl = url;
            else if (name == "SHA256SUMS.txt") r.sumsUrl = url;
        }
    if (r.zipUrl.isEmpty() || r.sumsUrl.isEmpty())
        return { {}, "Release " + tag + " has no download for this Mac (" + arch + ")." };
    return { r, {} };
}

juce::String checksumFor(const juce::String& sums, const juce::String& fileName)
{
    for (const auto& line : juce::StringArray::fromLines(sums))
    {
        const auto hash = line.upToFirstOccurrenceOf(" ", false, false).toLowerCase();
        const auto name = line.fromFirstOccurrenceOf(" ", false, false).trimStart().trimCharactersAtStart("*").trimEnd();
        if (name == fileName && hash.length() == 64 && hash.containsOnly("0123456789abcdef")) return hash;
    }
    return {};
}
}
