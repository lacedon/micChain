#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "nodes/EqNode.h"

namespace micchain
{
// Summed EQ magnitude curve (EqNode::magnitudeDb) with one draggable handle per ON band. Log freq axis 20 Hz..20 kHz, +-18 dB.
// Handle position: x = freqToX(freq), y = gainToY(gain) (low cut, band 0: y = gainToY(0)). Bands are 0-based (band 0 = "b1_*").
class EqCurveEditor : public juce::Component, private juce::Timer
{
public:
    explicit EqCurveEditor(juce::AudioProcessorValueTreeState&, double sampleRate = 48000.0);
    ~EqCurveEditor() override;

    static constexpr double kMinHz = 20.0, kMaxHz = 20000.0, kRangeDb = 18.0;
    static float freqToX(double hz, float width);   // 20 Hz -> 0, 20 kHz -> width, log
    static double xToFreq(float x, float width);    // inverse, clamped to [kMinHz, kMaxHz]
    static float gainToY(double db, float height);  // +18 -> 0, -18 -> height, linear
    static double yToGain(float y, float height);   // inverse, clamped to +-18

    juce::Point<float> handlePosition(int band) const;   // from current param values, in this component's coordinates
    int bandAt(juce::Point<float>, float radius = 8.f) const; // nearest ON band's handle within radius, else -1
    // Drag a handle: X -> freq (param range-clamped), Y -> gain (not for band 0). Wrapped in begin/endChangeGesture.
    void dragBandTo(int band, juce::Point<float>);
    void scrollBandQ(int band, float wheelDelta);        // wheelDelta > 0 raises Q (multiplicative), clamped to param range

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void timerCallback() override { repaint(); }
    juce::AudioProcessorValueTreeState& apvts;
    double sampleRate;
    int dragged = -1;
};
}
