#include "platform/CommandPort.h"
#import <CoreFoundation/CoreFoundation.h>

namespace micchain::platform
{
namespace
{
struct Receiver { size_t maxBytes; CommandPort::Handler handler; };

CFDataRef received(CFMessagePortRef, SInt32, CFDataRef data, void* info)
{
    const auto receiver = *static_cast<std::shared_ptr<Receiver>*>(info); // kept alive: the handler may destroy the port, and `info` with it
    const auto size = data != nullptr ? (size_t) CFDataGetLength(data) : 0;
    if (size > receiver->maxBytes) return nullptr;
    const auto reply = receiver->handler({ size > 0 ? CFDataGetBytePtr(data) : nullptr, size });
    return CFDataCreate(nullptr, static_cast<const UInt8*>(reply.getData()), (CFIndex) reply.getSize()); // the port releases it
}
}

struct CommandPort::Impl
{
    std::shared_ptr<Receiver> receiver;
    CFMessagePortRef port = nullptr;
};

CommandPort::CommandPort(const juce::String& name, size_t maxBytes, Handler handler)
    : impl(new Impl { std::make_shared<Receiver>(Receiver { maxBytes, std::move(handler) }) })
{
    CFMessagePortContext context { 0, &impl->receiver, nullptr, nullptr, nullptr };
    const auto cfName = name.toCFString();
    Boolean taken = false; // by this process: CoreFoundation then hands out the port that exists. nullptr: by another one
    impl->port = CFMessagePortCreateLocal(nullptr, cfName, received, &context, &taken);
    CFRelease(cfName);
    if (impl->port == nullptr) return;
    if (taken) { CFRelease(std::exchange(impl->port, nullptr)); return; }
    const auto source = CFMessagePortCreateRunLoopSource(nullptr, impl->port, 0);
    CFRunLoopAddSource(CFRunLoopGetMain(), source, kCFRunLoopCommonModes); // common: also while a menu or an alert is open
    CFRelease(source);
}

CommandPort::~CommandPort()
{
    if (impl->port == nullptr) return;
    CFMessagePortInvalidate(impl->port); // also removes the run loop source
    CFRelease(impl->port);
}

Sent sendCommand(const juce::String& name, const juce::MemoryBlock& request, juce::MemoryBlock& reply, double timeoutSeconds)
{
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes() / 1000.0; };
    const auto end = now() + timeoutSeconds;
    const auto cfName = name.toCFString();
    const auto port = CFMessagePortCreateRemote(nullptr, cfName); // only looks the name up: never starts anything
    CFRelease(cfName);
    if (port == nullptr) return Sent::notRunning;

    const auto data = CFDataCreate(nullptr, static_cast<const UInt8*>(request.getData()), (CFIndex) request.getSize());
    CFDataRef answer = nullptr;
    SInt32 status;
    do // Sending waits only if the app is hung and its queue is full. In short steps: the two time limits would add up.
        status = CFMessagePortSendRequest(port, 0, data, 0.1, juce::jmax(0.0, end - now()), CFSTR("micchain.reply"), &answer);
    while (status == kCFMessagePortSendTimeout && now() < end);
    CFRelease(data);
    CFRelease(port);
    if (status != kCFMessagePortSuccess || answer == nullptr) return Sent::noAnswer;
    reply.replaceAll(CFDataGetBytePtr(answer), (size_t) CFDataGetLength(answer));
    CFRelease(answer);
    return reply.isEmpty() ? Sent::noAnswer : Sent::answered; // empty: the request was dropped
}
}
