#include <catch2/catch_session.hpp>
#include <juce_events/juce_events.h>

// Keeps JUCE's message manager/singletons alive for the whole run so direct runs don't spew Timer/ShutdownDetector asserts.
int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    return Catch::Session().run(argc, argv);
}
