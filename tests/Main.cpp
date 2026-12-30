#include <cstring>
#include <unistd.h>
#include <catch2/catch_session.hpp>
#include <juce_events/juce_events.h>
#include "platform/mac/HotKey.h"

// Keeps JUCE's message manager/singletons alive for the whole run so direct runs don't spew Timer/ShutdownDetector asserts.
int main(int argc, char* argv[])
{
    if (argc == 2 && std::strcmp(argv[1], "--try-hot-key") == 0) // the second process of "hot key: ... exclusive"
    {
        alarm(10);
        micchain::mac::HotKey key([] {});
        return key.set(micchain::MuteShortcut::f13) ? 4 : 3;
    }
    juce::ScopedJuceInitialiser_GUI juceInit;
    return Catch::Session().run(argc, argv);
}
