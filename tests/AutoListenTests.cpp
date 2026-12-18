#include <catch2/catch_test_macros.hpp>
#include <vector>
#include "engine/AutoListen.h"
using namespace micchain;
using A = AutoListen::Action;
using S = AutoListen::State;

namespace
{
struct Step { juce::int64 t; bool consumer; A expect; S state; };
void run(AutoListen& a, const std::vector<Step>& steps)
{
    for (auto& s : steps)
    {
        INFO("t=" << s.t << " consumer=" << s.consumer);
        CHECK(a.update(s.consumer, s.t).action == s.expect);
        CHECK(a.state() == s.state);
    }
}
}

TEST_CASE("autolisten: idle without consumer does nothing")
{
    AutoListen a;
    run(a, { { 0, false, A::None, S::Idle }, { 10000, false, A::None, S::Idle } });
}

TEST_CASE("autolisten: consumer appears -> Start once, stays running while present")
{
    AutoListen a;
    run(a, { { 100, true, A::Start, S::Running }, { 200, true, A::None, S::Running }, { 9000, true, A::None, S::Running } });
}

TEST_CASE("autolisten: consumer leaves -> Grace, Stop only after 5000 ms")
{
    AutoListen a;
    run(a, { { 0, true, A::Start, S::Running },
             { 2000, false, A::None, S::Grace },          // after cooldown; grace begins at 2000
             { 6999, false, A::None, S::Grace },
             { 7000, false, A::Stop, S::Idle } });
}

TEST_CASE("autolisten: consumer returns during Grace -> Running, no restart, and grace restarts next time")
{
    AutoListen a;
    run(a, { { 0, true, A::Start, S::Running },
             { 2000, false, A::None, S::Grace },
             { 5000, true, A::None, S::Running },          // back: no Start
             { 5100, false, A::None, S::Grace },
             { 10000, false, A::None, S::Grace },          // only 4900 ms since the new Grace
             { 10100, false, A::Stop, S::Idle } });
}

TEST_CASE("autolisten: flips within 1500 ms after our own Start are ignored")
{
    AutoListen a;
    run(a, { { 1000, true, A::Start, S::Running },
             { 1200, false, A::None, S::Running },         // HAL noise from our start
             { 2499, false, A::None, S::Running },
             { 2500, false, A::None, S::Grace } });        // cooldown over, still absent -> Grace
}

TEST_CASE("autolisten: consumer flips within cooldown after our own Stop are ignored, then honoured")
{
    AutoListen a;
    run(a, { { 0, true, A::Start, S::Running }, { 2000, false, A::None, S::Grace }, { 7000, false, A::Stop, S::Idle },
             { 7500, true, A::None, S::Idle },             // our own release looks like a consumer: ignored
             { 8499, true, A::None, S::Idle },
             { 8500, true, A::Start, S::Running } });      // cooldown over and consumer still there
}

TEST_CASE("autolisten: reset returns to Idle and a present consumer starts again immediately")
{
    AutoListen a;
    a.update(true, 0);
    a.reset();
    CHECK(a.state() == S::Idle);
    CHECK(a.update(true, 10).action == A::Start);
}
