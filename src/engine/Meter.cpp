#include "Meter.h"
#include <algorithm>
#include <cmath>
namespace micchain
{
void Meter::update(const float* data, int n) noexcept
{
    float pk = 0.f;
    double sum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        pk = std::max(pk, std::abs(data[i]));
        sum += (double) data[i] * data[i];
    }
    peak.store(pk, std::memory_order_relaxed);
    rms.store(n > 0 ? (float) std::sqrt(sum / n) : 0.f, std::memory_order_relaxed);
}
}
