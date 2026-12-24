#pragma once
#include <bit>
#include <cstdint>

namespace micchain
{
// +60 dBFS: far above any usable signal, low enough that no node's squares or filters overflow a float.
inline constexpr float kMaxSample = 1000.f;

// RT-safe. Replaces NaN, infinities and anything beyond +-kMaxSample with 0; every other sample keeps its exact bits.
// Compares the magnitude bits as integers (NaN and infinity sort above every finite value), so that
// -ffast-math, which lets the compiler assume NaN never occurs, cannot remove the check.
inline void sanitise(float* x, int n) noexcept
{
    constexpr auto limit = std::bit_cast<std::uint32_t>(kMaxSample);
    for (int i = 0; i < n; ++i)
        x[i] = (std::bit_cast<std::uint32_t>(x[i]) & 0x7fffffffu) <= limit ? x[i] : 0.f;
}
}
