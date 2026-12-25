#pragma once
#include <atomic>

namespace micchain
{
// Last-block level meter. update() on the audio thread (lock-free); UI reads. Hold/decay is UI side.
struct Meter
{
    std::atomic<float> peak { 0.f };          // linear abs max of last block
    std::atomic<float> rms { 0.f };           // linear RMS of last block
    std::atomic<float> gainReduction { 0.f }; // dB, >= 0 means reduction; set by nodes directly

    void update(const float* data, int n) noexcept;
    void clear() noexcept { peak.store(0.f); rms.store(0.f); gainReduction.store(0.f); }
};
}
