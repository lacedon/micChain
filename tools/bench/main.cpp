// micchain_bench: default chain at 48 kHz / 64-sample blocks over 60 s of noise+sine; prints % of one core.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
#include "nodes/BuiltInNodes.h"

int main()
{
    using namespace micchain;
    constexpr double sr = 48000.0; constexpr int block = 64, seconds = 60;
    constexpr int total = (int) sr * seconds;
    NodeRegistry reg; registerBuiltInNodes(reg);
    auto chain = makeDefaultChain(reg);
    chain->prepare(sr, block);

    std::mt19937 rng(1); std::uniform_real_distribution<float> noise(-0.05f, 0.05f);
    std::vector<float> src((size_t) total);
    for (int i = 0; i < total; ++i) src[(size_t) i] = 0.2f * std::sin(6.2831853f * 220.f * (float) i / (float) sr) + noise(rng);

    std::vector<float> buf(block);
    double sink = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i + block <= total; i += block)
    {
        std::copy(src.begin() + i, src.begin() + i + block, buf.begin());
        chain->process(buf.data(), block);
        sink += buf[0];
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const double pct = 100.0 * wall / seconds;
    std::printf("processed %d s in %.3f s -> %.3f %% of one core (sink %g)\n", seconds, wall, pct, sink);
    std::printf("%s (< 2 %%)\n", pct < 2.0 ? "PASS" : "FAIL");
    return pct < 2.0 ? 0 : 1;
}
