#include "engine/Onset.h"
#include <algorithm>
#include <cmath>
namespace micchain
{
float onsetThreshold(const float* x, int n, float factor, float minThreshold)
{
    float peak = 0.f;
    for (int i = 0; i < n; ++i) peak = std::max(peak, std::abs(x[i]));
    return std::max(peak * factor, minThreshold);
}
int findOnset(const float* x, int n, float threshold, int start)
{
    for (int i = std::max(start, 0); i < n; ++i)
        if (std::abs(x[i]) > threshold) return i;
    return -1;
}
double onsetDelayMs(long long a, long long b, double sampleRate) { return double(b - a) * 1000.0 / sampleRate; }
}
