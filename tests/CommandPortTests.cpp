// Issue #100: the port between a command in a terminal and the app. Every test uses a random name, never the app's.
#include <atomic>
#include <thread>
#include <catch2/catch_test_macros.hpp>
#include <CoreFoundation/CoreFoundation.h>
#include <juce_events/juce_events.h>
#include "PumpUntil.h"
#include "platform/CommandPort.h"

using namespace micchain::platform;

namespace
{
juce::String randomName() { return "micchain.tests." + juce::Uuid().toString(); }
juce::MemoryBlock bytes(const char* text) { return { text, std::strlen(text) }; }

struct Answer { Sent sent = Sent::noAnswer; juce::MemoryBlock reply; double seconds = 0; };
// Sends from a second thread, as the command's process would, while the message loop runs here (unless `!pump`: a hung app).
Answer send(const juce::String& name, const juce::MemoryBlock& request, double timeout = 5, bool pump = true)
{
    Answer a;
    std::atomic<bool> done { false };
    std::thread command([&]
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        a.sent = sendCommand(name, request, a.reply, timeout);
        a.seconds = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
        done = true;
    });
    if (pump) pumpUntil([&] { return done.load(); });
    command.join();
    return a;
}
}

TEST_CASE("command port: a request gets its reply")
{
    const auto name = randomName();
    CommandPort port(name, 65 * 1024 * 1024, [](const juce::MemoryBlock& request)
    {
        CHECK(juce::MessageManager::getInstance()->isThisTheMessageThread());
        auto reply = request;
        reply.append("!", 1);
        return reply;
    });
    for (const size_t size : { (size_t) 0, (size_t) 5, (size_t) 65 * 1024 * 1024 })
    {
        CAPTURE(size);
        juce::MemoryBlock request(size);
        request.fillWith(7);
        const auto a = send(name, request);
        CHECK(a.sent == Sent::answered);
        request.append("!", 1);
        CHECK((a.reply == request)); // not expanded: Catch would print 65 MB
    }
}

TEST_CASE("command port: nothing listens -> notRunning at once")
{
    const auto a = send(randomName(), bytes("hello"), 5, false);
    CHECK(a.sent == Sent::notRunning);
    CHECK(a.seconds < 1);
}

TEST_CASE("command port: no answer in time -> noAnswer")
{
    const auto name = randomName();
    int handled = 0;
    CommandPort port(name, 100, [&](const juce::MemoryBlock&) { ++handled; return bytes("late"); });
    const auto a = send(name, bytes("hello"), 0.2, false);
    CHECK(a.sent == Sent::noAnswer);
    CHECK(a.seconds < 1);
    CHECK(handled == 0);
}

TEST_CASE("command port: a request over the limit does not reach the handler")
{
    const auto name = randomName();
    int handled = 0;
    CommandPort port(name, 5, [&](const juce::MemoryBlock&) { ++handled; return bytes("yes"); });
    CHECK(send(name, bytes("123456")).sent == Sent::noAnswer);
    CHECK(handled == 0);
    CHECK(send(name, bytes("12345")).sent == Sent::answered);
    CHECK(handled == 1);
}

TEST_CASE("command port: the handler may destroy the port") // quitting inside a plugin's message loop does this
{
    const auto name = randomName();
    std::unique_ptr<CommandPort> port;
    const auto kept = std::make_shared<juce::String>("still here");
    port = std::make_unique<CommandPort>(name, 100, [&port, kept](const juce::MemoryBlock&)
    {
        port.reset();
        return bytes(kept->toRawUTF8()); // what the handler holds must have survived
    });
    const auto a = send(name, bytes("quit"));
    CHECK(port == nullptr);
    CHECK(kept.use_count() == 1);
    CHECK((a.sent == Sent::noAnswer || a.reply == bytes("still here")));
    CHECK(send(name, bytes("again")).sent == Sent::notRunning);
}

TEST_CASE("command port: the first of two keeps the name")
{
    const auto name = randomName();
    CommandPort first(name, 100, [](const juce::MemoryBlock&) { return bytes("first"); });
    { CommandPort second(name, 100, [](const juce::MemoryBlock&) { return bytes("second"); }); }
    const auto a = send(name, bytes("who"));
    CHECK(a.sent == Sent::answered);
    CHECK(a.reply == bytes("first"));
}

TEST_CASE("command port: a port takes over the name when the other process ends")
{
    const auto name = randomName();
    juce::ChildProcess other;
    REQUIRE(other.start(juce::StringArray { juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName(), "--hold-port", name }));
    REQUIRE(pumpUntil([&] { return send(name, bytes("who")).reply == bytes("first"); }));
    CommandPort port(name, 100, [](const juce::MemoryBlock&) { return bytes("second"); });
    CHECK(send(name, bytes("who")).reply == bytes("first"));
    REQUIRE(other.waitForProcessToFinish(5000));
    CHECK(pumpUntil([&] { return send(name, bytes("who")).reply == bytes("second"); }));
}

TEST_CASE("command port: answers in every common run loop mode, as while a menu is open")
{
    const auto mode = CFSTR("micchain.tests.menu"); // AppKit makes its menu and alert modes common in the same way
    CFRunLoopAddCommonMode(CFRunLoopGetMain(), mode);
    const auto name = randomName();
    CommandPort port(name, 100, [](const juce::MemoryBlock&) { return bytes("yes"); });
    Answer a;
    std::atomic<bool> done { false };
    std::thread command([&] { a.sent = sendCommand(name, bytes("hello"), a.reply, 2); done = true; });
    while (!done) CFRunLoopRunInMode(mode, 0.01, false);
    command.join();
    CHECK(a.sent == Sent::answered);
}
