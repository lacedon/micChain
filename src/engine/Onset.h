#pragma once
namespace micchain
{
// Detection threshold: `factor` x peak |x| of the first `n` (noise-only) samples, but at least `minThreshold`.
float onsetThreshold(const float* x, int n, float factor, float minThreshold);
// Index of the first sample at/after `start` with |x| > threshold; -1 if none. Whole-sample resolution.
int findOnset(const float* x, int n, float threshold, int start);
// Delay from onset `a` to onset `b` (sample positions on one shared clock) in ms; negative if b precedes a.
double onsetDelayMs(long long a, long long b, double sampleRate);
}
