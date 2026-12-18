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

TEST_CASE("routing: monitor channels follow the BlackHole outputs (input, BlackHole, monitor)")
{
    struct Row { int micIn, micOut, sinkOut, mon; std::vector<int> sinkCh, monCh; };
    const std::vector<Row> rows {
        { 1, 0, 2, 2, { 0, 1 }, { 2, 3 } },
        { 2, 2, 2, 2, { 2, 3 }, { 4, 5 } },
        { 1, 0, 2, 1, { 0, 1 }, { 2 } },            // mono monitor -> one channel
        { 1, 0, 2, 8, { 0, 1 }, { 2, 3 } },         // only the first two monitor channels
        { 1, 0, 2, 0, { 0, 1 }, {} },               // no monitor
        { 1, 2, 16, 2, { 2, 3 }, { 18, 19 } },      // offset counts all BlackHole channels, not just the two used
        { 1, 0, 0, 2, {}, { 0, 1 } },               // no BlackHole outputs
    };
    for (auto& r : rows)
    {
        INFO(r.micIn << "," << r.micOut << "," << r.sinkOut << "," << r.mon);
        auto x = computeRouting(r.micIn, r.micOut, r.sinkOut, r.mon);
        CHECK(x.inputChannel == 0);
        CHECK(x.outputChannels == r.sinkCh);
        CHECK(x.monitorChannels == r.monCh);
    }
}
TEST_CASE("routing: three-argument form has no monitor channels")
{
    CHECK(computeRouting(1, 0, 2).monitorChannels.empty());
}

TEST_CASE("routing: sinkFirstChannel selects the pair, clamped to the sink")
{
    CHECK(computeRouting(1, 2, 8, 0, 2).outputChannels == std::vector<int>{ 4, 5 });
    CHECK(computeRouting(1, 0, 3, 0, 2).outputChannels == std::vector<int>{ 2 });        // odd last -> mono
    CHECK(computeRouting(1, 0, 2, 0, 5).outputChannels == std::vector<int>{ 0, 1 });     // out of range -> reset to 0
    CHECK(computeRouting(1, 0, 2, 0, -1).outputChannels == std::vector<int>{ 0, 1 });
    CHECK(computeRouting(1, 0, 4, 2, 2).monitorChannels == std::vector<int>{ 4, 5 });    // monitor after all sink channels
}
