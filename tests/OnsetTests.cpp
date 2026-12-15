#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <vector>
#include "engine/Onset.h"
using namespace micchain;
using Catch::Matchers::WithinAbs;

TEST_CASE("onset: threshold is factor x noise peak, but never below the minimum")
{
    std::vector<float> noise(100, 0.f); noise[10] = -0.02f;
    CHECK_THAT(onsetThreshold(noise.data(), 100, 4.f, 0.01f), WithinAbs(0.08f, 1e-6));
    std::vector<float> silent(100, 0.f);
    CHECK_THAT(onsetThreshold(silent.data(), 100, 4.f, 0.01f), WithinAbs(0.01f, 1e-6));
}
TEST_CASE("onset: finds first sample above threshold, either polarity")
{
    std::vector<float> s(1000, 0.001f);
    s[400] = -0.5f; s[401] = 0.9f;
    CHECK(findOnset(s.data(), 1000, 0.1f, 0) == 400);
    CHECK(findOnset(s.data(), 1000, 0.1f, 401) == 401);
}
TEST_CASE("onset: not found / empty / exact-threshold is not a crossing")
{
    std::vector<float> s(50, 0.1f);
    CHECK(findOnset(s.data(), 50, 0.1f, 0) == -1);
    CHECK(findOnset(s.data(), 0, 0.1f, 0) == -1);
    CHECK(findOnset(s.data(), 50, 0.1f, 60) == -1);
}
TEST_CASE("onset: delay between two onsets in ms")
{
    CHECK_THAT(onsetDelayMs(1000, 1000 + 240, 48000.0), WithinAbs(5.0, 1e-9));
    CHECK_THAT(onsetDelayMs(1000, 1000, 48000.0), WithinAbs(0.0, 1e-9));
    CHECK_THAT(onsetDelayMs(5000, 4000, 44100.0), WithinAbs(-1000.0 * 1000 / 44100.0, 1e-9));
}
TEST_CASE("onset: synthetic click delayed by 7 ms is measured as 7 ms")
{
    const double sr = 48000; const int delay = 336, N = 9600;
    std::vector<float> a(N, 0.f), b(N, 0.f);
    for (int i = 0; i < 20; ++i) { a[2000 + i] = 0.5f; b[2000 + delay + i] = 0.5f; }
    a[30] = 0.01f; // noise
    const float thr = onsetThreshold(a.data(), 1000, 4.f, 0.05f);
    CHECK_THAT(onsetDelayMs(findOnset(a.data(), N, thr, 0), findOnset(b.data(), N, thr, 0), sr), WithinAbs(7.0, 1e-9));
}
