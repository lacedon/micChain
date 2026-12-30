#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <catch2/catch_session.hpp>
#include <juce_events/juce_events.h>
#include "app/Cli.h"
#include "platform/CommandPort.h"
#include <Carbon/Carbon.h>

// Keeps JUCE's message manager/singletons alive for the whole run so direct runs don't spew Timer/ShutdownDetector asserts.
int main(int argc, char* argv[])
{
    // The second process of "hot key: another app is refused ...": <key code> <modifiers>, asked for as any app would.
    if (argc == 4 && std::strcmp(argv[1], "--try-hot-key") == 0)
    {
        alarm(10);
        EventHotKeyRef key = nullptr;
        const auto status = RegisterEventHotKey((UInt32) std::atoi(argv[2]), (UInt32) std::atoi(argv[3]), { 'MCtt', 1 },
                                                GetEventDispatcherTarget(), kEventHotKeyExclusive, &key);
        if (status == noErr) UnregisterEventHotKey(key);
        return status == eventHotKeyExistsErr ? 3 : status == noErr ? 4 : 5;
    }
    // The second process of the "cli:" tests: <port> <seconds> <command...>, run as the app's main() does it.
    if (argc > 4 && std::strcmp(argv[1], "--command") == 0)
    {
        alarm(10);
        juce::StringArray args;
        for (int i = 4; i < argc; ++i) args.add(juce::CharPointer_UTF8(argv[i]));
        return micchain::commandMain(args, stdin, stdout, stderr, argv[2], std::atof(argv[3]));
    }
    juce::ScopedJuceInitialiser_GUI juceInit;
    // The second process of "command port: a port takes over ...": answers "first" on <port> for a moment.
    if (argc == 3 && std::strcmp(argv[1], "--hold-port") == 0)
    {
        alarm(10);
        micchain::platform::CommandPort port(argv[2], 100, [](const juce::MemoryBlock&) { return juce::MemoryBlock("first", 5); });
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1.5, false);
        return 0;
    }
    return Catch::Session().run(argc, argv);
}
