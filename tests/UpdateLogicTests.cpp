// Issue #6: version comparison, release metadata and checksum parsing.
#include <catch2/catch_test_macros.hpp>
#include "update/UpdateLogic.h"
using namespace micchain::update;

namespace
{
juce::String releaseJson(const juce::String& tag, const juce::String& extra = {},
                         const juce::String& base = "https://github.com/lacedon/micChain/releases/download/x/")
{
    const auto v = tag.trimCharactersAtStart("v");
    juce::StringArray assets;
    for (auto name : { "MicChain-" + v + "-macOS-arm64.zip", "MicChain-" + v + "-macOS-x86_64.zip", juce::String("SHA256SUMS.txt") })
        assets.add("{\"name\":\"" + name + "\",\"browser_download_url\":\"" + base + name + "\"}");
    return "{\"tag_name\":\"" + tag + "\"," + extra + "\"assets\":[" + assets.joinIntoString(",") + "]}";
}
}

TEST_CASE("update: stable versions are vX.Y.Z only", "[update]")
{
    CHECK(isStableVersion("0.1.0"));
    CHECK(isStableVersion("v12.3.45"));
    for (auto* s : { "0.1.0-5-gabc123-dirty", "0.0.0-dev", "abc1234", "1.2", "1.2.3.4", "1.2.x", "" })
    {
        INFO(s);
        CHECK_FALSE(isStableVersion(s));
    }
}

TEST_CASE("update: versions compare numerically, and a local build counts as its base version", "[update]")
{
    CHECK(isNewer("0.2.0", "0.1.0"));
    CHECK(isNewer("0.10.0", "0.9.9"));
    CHECK(isNewer("v1.0.0", "0.99.99"));
    CHECK_FALSE(isNewer("0.1.0", "0.1.0"));
    CHECK_FALSE(isNewer("0.1.0", "0.2.0"));
    CHECK_FALSE(isNewer("0.1.0", "0.1.0-5-gabc-dirty"));
    CHECK(isNewer("0.1.1", "0.1.0-5-gabc-dirty"));
    CHECK(isNewer("0.0.1", "0.0.0-dev"));
}

TEST_CASE("update: a release yields the zip of the running architecture and the checksum file", "[update]")
{
    for (juce::String arch : { "arm64", "x86_64" })
    {
        const auto r = parseRelease(releaseJson("v0.2.0"), arch);
        REQUIRE(r.release.has_value());
        CHECK(r.error.isEmpty());
        CHECK(r.release->version == "0.2.0");
        CHECK(r.release->zipName == "MicChain-0.2.0-macOS-" + arch + ".zip");
        CHECK(r.release->zipUrl.endsWith(r.release->zipName));
        CHECK(r.release->sumsUrl.endsWith("SHA256SUMS.txt"));
    }
}

TEST_CASE("update: drafts, prereleases, odd tags, missing assets and junk are rejected with a reason", "[update]")
{
    for (const auto& json : { releaseJson("v0.2.0", "\"draft\":true,"), releaseJson("v0.2.0", "\"prerelease\":true,"),
                              releaseJson("v0.2.0-rc1"), releaseJson("nightly"), juce::String("{\"tag_name\":\"v0.2.0\",\"assets\":[]}"),
                              juce::String("{\"message\":\"API rate limit exceeded\"}"), juce::String("<html>"), juce::String() })
    {
        INFO(json);
        const auto r = parseRelease(json, "arm64");
        CHECK_FALSE(r.release.has_value());
        CHECK(r.error.isNotEmpty());
    }
}

TEST_CASE("update: asset links must be https, unless a local test feed is in use", "[update]")
{
    for (juce::String base : { "http://example.com/", "file:///tmp/x/" })
        CHECK_FALSE(parseRelease(releaseJson("v0.2.0", {}, base), "arm64").release.has_value());
    CHECK(parseRelease(releaseJson("v0.2.0", {}, "file:///tmp/x/"), "arm64", true).release.has_value());
}

TEST_CASE("update: the checksum is looked up by exact file name", "[update]")
{
    const auto a = juce::String::repeatedString("a", 64), b = juce::String::repeatedString("B", 64);
    const auto sums = a + "  MicChain-0.2.0-macOS-arm64.zip\n" + b + " *MicChain-0.2.0-macOS-x86_64.zip\r\nshort  other.zip\n";
    CHECK(checksumFor(sums, "MicChain-0.2.0-macOS-arm64.zip") == a);
    CHECK(checksumFor(sums, "MicChain-0.2.0-macOS-x86_64.zip") == b.toLowerCase());
    CHECK(checksumFor(sums, "arm64.zip").isEmpty());
    CHECK(checksumFor(sums, "other.zip").isEmpty());
    CHECK(checksumFor({}, "other.zip").isEmpty());
}
