#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <catch2/catch_session.hpp>
#include <juce_events/juce_events.h>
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
    juce::ScopedJuceInitialiser_GUI juceInit;
    return Catch::Session().run(argc, argv);
}
