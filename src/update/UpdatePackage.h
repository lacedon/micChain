#pragma once
#include <functional>
#include "update/UpdateLogic.h"

// The file side of the updater: download, verify, unpack and swap. Everything here blocks; errors are returned as text.
namespace micchain::update
{
using Progress = std::function<bool(double)>; // 0..1; return false to cancel

// https: (or file:, for the local test feed) to a file. Empty on success.
juce::String download(const juce::String& url, const juce::File& dest, const Progress&);

struct Prepared
{
    juce::File zip, app; // app is only set when everything checked out
    juce::String error;
};
// Downloads the release into workDir (emptied first), checks its SHA-256, unpacks it and verifies the app.
Prepared prepare(const Release&, const juce::File& workDir, const juce::String& bundleId, const juce::String& arch, const Progress&);

// Signature, bundle id, version and architecture. Empty if all match.
juce::String verifyApp(const juce::File& app, const juce::String& bundleId, const juce::String& version, const juce::String& arch);

// Empty if the bundle can be replaced in place, else the reason.
juce::String whyCannotReplace(const juce::File& app);

// Starts a detached helper that waits for process `pid` to exit, replaces `target` with a copy of `staged` (keeping the old app if
// that fails) and runs `opener -n target`. Empty if the helper started.
juce::String startInstall(const juce::File& staged, const juce::File& target, int pid, const juce::File& opener);

// True only if the tool ended normally with exit code 0. Exposed for tests.
bool runTool(const juce::StringArray& args);
}
