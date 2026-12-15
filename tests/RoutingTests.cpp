#include <catch2/catch_test_macros.hpp>
#include "engine/Routing.h"
using namespace micchain;

TEST_CASE("routing: USB mic (1 in, 0 out) + BlackHole 2ch -> in 0, out {0,1}")
{
    auto r = computeRouting(1, 0, 2);
    CHECK(r.inputChannel == 0);
    CHECK(r.outputChannels == std::vector<int>{ 0, 1 });
}
TEST_CASE("routing: BlackHole offset = mic's output channels")
{
    auto r = computeRouting(2, 2, 2);
    CHECK(r.inputChannel == 0);
    CHECK(r.outputChannels == std::vector<int>{ 2, 3 });
}
TEST_CASE("routing: BlackHole 16ch still only uses first two")
{
    CHECK(computeRouting(1, 0, 16).outputChannels == std::vector<int>{ 0, 1 });
}
TEST_CASE("routing: mono BlackHole gives one output; none gives none")
{
    CHECK(computeRouting(1, 0, 1).outputChannels == std::vector<int>{ 0 });
    CHECK(computeRouting(1, 0, 0).outputChannels.empty());
}
TEST_CASE("routing: mic without inputs -> inputChannel -1")
{
    CHECK(computeRouting(0, 2, 2).inputChannel == -1);
}
