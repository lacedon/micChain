#include "engine/AutoListen.h"
namespace micchain
{
AutoListen::Output AutoListen::update(bool consumer, juce::int64 now)
{
    if (now < cooldownUntil) return {};
    const auto emit = [&](Action a, State next) { s = next; cooldownUntil = now + cooldownMs; return Output { a }; };
    switch (s)
    {
        case State::Idle:    if (consumer) return emit(Action::Start, State::Running); break;
        case State::Running: if (!consumer) { s = State::Grace; graceSince = now; } break;
        case State::Grace:
            if (consumer) s = State::Running;
            else if (now - graceSince >= graceMs) return emit(Action::Stop, State::Idle);
            break;
    }
    return {};
}
}
