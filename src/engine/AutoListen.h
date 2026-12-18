#pragma once
#include <juce_core/juce_core.h>

namespace micchain
{
// Pure state machine for ListenMode::Auto. Call update() whenever the consumer flag changes AND periodically (~500 ms) with the last
// known flag: the Grace countdown only advances through update() calls. Time is the caller's (ms, monotonic).
//  Idle    + consumer           -> Start (Running)
//  Running + no consumer        -> Grace (no action)
//  Grace   + consumer           -> Running (no action, no restart)
//  Grace   + no consumer >= graceMs since Grace began -> Stop (Idle)
// After every Start/Stop we emit, flips are ignored for cooldownMs (our own start/stop causes HAL events).
class AutoListen
{
public:
    enum class State { Idle, Running, Grace };
    enum class Action { None, Start, Stop };
    struct Output { Action action = Action::None; };
    static constexpr juce::int64 graceMs = 5000, cooldownMs = 1500;

    Output update(bool consumerPresent, juce::int64 nowMs);
    State state() const { return s; }
    void reset() { s = State::Idle; cooldownUntil = 0; } // mode left Auto

private:
    State s = State::Idle;
    juce::int64 cooldownUntil = 0, graceSince = 0;
};
}
