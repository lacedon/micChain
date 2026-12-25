#pragma once
#include <catch2/catch_test_macros.hpp>
#include <juce_events/juce_events.h>

// Runs the message loop until done() is true, for at most 5 s: how long a result takes depends on how busy the Mac is.
template <typename Done>
bool pumpUntil(Done&& done)
{
    const auto end = juce::Time::getMillisecondCounter() + 5000;
    while (!done() && juce::Time::getMillisecondCounter() < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    const bool ok = done();
    if (!ok) UNSCOPED_INFO("timed out after 5 s waiting for the result");
    return ok;
}
