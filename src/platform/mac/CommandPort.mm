#include "platform/CommandPort.h"
#include <juce_events/juce_events.h>
#include <cerrno>
#include <cmath>
#include <poll.h>
#include <unistd.h>
#import <CoreFoundation/CoreFoundation.h>

namespace micchain::platform
{
namespace
{
CFMessagePortRef connect(const juce::String& name) // nullptr: nobody holds the name. Only looks it up: never starts anything
{
    const auto cfName = name.toCFString();
    const auto port = CFMessagePortCreateRemote(nullptr, cfName);
    CFRelease(cfName);
    return port;
}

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

struct CommandPort::Impl : private juce::Timer
{
    Impl(const juce::String& n, Receiver r) : name(n), receiver(std::make_shared<Receiver>(std::move(r)))
    {
        if (!open()) startTimer(1000);
    }
    ~Impl() override
    {
        if (port == nullptr) return;
        CFMessagePortInvalidate(port); // also removes the run loop source
        CFRelease(port);
    }
    bool open()
    {
        CFMessagePortContext context { 0, &receiver, nullptr, nullptr, nullptr };
        const auto cfName = name.toCFString();
        Boolean taken = false; // by this process: CoreFoundation then hands out the port that exists. nullptr: by another one
        port = CFMessagePortCreateLocal(nullptr, cfName, received, &context, &taken);
        CFRelease(cfName);
        if (port != nullptr && taken) CFRelease(std::exchange(port, nullptr));
        if (port == nullptr) return false;
        const auto source = CFMessagePortCreateRunLoopSource(nullptr, port, 0);
        CFRunLoopAddSource(CFRunLoopGetMain(), source, kCFRunLoopCommonModes); // common: also while a menu or an alert is open
        CFRelease(source);
        return true;
    }
    void timerCallback() override
    {
        if (const auto holder = connect(name)) CFRelease(holder); // asked first: a refused open() writes to the system log
        else if (open()) stopTimer();
    }
    const juce::String name;
    std::shared_ptr<Receiver> receiver;
    CFMessagePortRef port = nullptr;
};

CommandPort::CommandPort(const juce::String& name, size_t maxBytes, Handler handler)
    : impl(new Impl(name, { maxBytes, std::move(handler) })) {}
CommandPort::~CommandPort() = default;

Sent sendCommand(const juce::String& name, const juce::MemoryBlock& request, juce::MemoryBlock& reply, double timeoutSeconds)
{
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes() / 1000.0; };
    const auto end = now() + timeoutSeconds;
    const auto port = connect(name);
    if (port == nullptr) return Sent::notRunning;

    const auto data = CFDataCreateWithBytesNoCopy(nullptr, static_cast<const UInt8*>(request.getData()), (CFIndex) request.getSize(), kCFAllocatorNull);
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

bool isServed(const juce::String& name)
{
    const auto port = connect(name);
    if (port != nullptr) CFRelease(port);
    return port != nullptr;
}

bool isTerminal(FILE* f) { return isatty(fileno(f)) != 0; }

Input readInput(FILE* f, size_t maxBytes, double seconds, juce::MemoryBlock& data)
{
    const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
    data.setSize(maxBytes + 1); // only the pages that are written to take memory
    size_t size = 0;
    while (size < data.getSize())
    {
        const auto left = end - juce::Time::getMillisecondCounterHiRes();
        pollfd waiting { fileno(f), POLLIN, 0 };
        if (left <= 0 || poll(&waiting, 1, (int) std::ceil(left)) == 0) return Input::late;
        // an error of poll() is ignored: read() reports it, and works for a file that poll() does not know
        const auto n = read(fileno(f), static_cast<char*>(data.getData()) + size, data.getSize() - size);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return Input::failed;
        if (n == 0) break;
        size += (size_t) n;
    }
    data.setSize(size);
    return Input::complete;
}
}
