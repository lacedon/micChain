#pragma once
#include <functional>
#include <memory>
#include <juce_core/juce_core.h>

// Request and reply between a `micchain <command>` in a terminal and the running app. Local to the login session: no network,
// no permission prompt. It does not tell who sent a request, so the handler must treat it as a stranger's.
// One implementation per platform: platform/mac/CommandPort.mm.
namespace micchain::platform
{
// The app's side. Message thread only; the handler runs there too, also while a menu is open.
class CommandPort
{
public:
    using Handler = std::function<juce::MemoryBlock(const juce::MemoryBlock&)>; // never returns an empty reply; may destroy the port
    // A request over `maxBytes` is dropped. If another process holds `name`, this one takes over when that ends.
    CommandPort(const juce::String& name, size_t maxBytes, Handler);
    ~CommandPort();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

enum class Sent { answered, notRunning, noAnswer };
// The command's side. Blocks until the reply is there, but never starts an app and never waits longer than the time limit.
Sent sendCommand(const juce::String& name, const juce::MemoryBlock& request, juce::MemoryBlock& reply, double timeoutSeconds);
}
