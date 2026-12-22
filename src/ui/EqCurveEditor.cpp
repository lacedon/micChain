#include "ui/EqCurveEditor.h"
#include <cmath>
#include "ui/Theme.h"
namespace micchain
{
namespace
{
juce::String pid(int band, const char* s) { return "b" + juce::String(band + 1) + "_" + s; }
}
EqCurveEditor::EqCurveEditor(juce::AudioProcessorValueTreeState& a, double sr) : apvts(a), sampleRate(sr)
{
    setTitle("EQ curve");
    startTimerHz(30);
}
EqCurveEditor::~EqCurveEditor() = default;

float EqCurveEditor::freqToX(double hz, float w) { return (float) (std::log(hz / kMinHz) / std::log(kMaxHz / kMinHz)) * w; }
double EqCurveEditor::xToFreq(float x, float w)
{
    return juce::jlimit(kMinHz, kMaxHz, kMinHz * std::pow(kMaxHz / kMinHz, (double) x / w));
}
float EqCurveEditor::gainToY(double db, float h) { return (float) ((kRangeDb - db) / (2 * kRangeDb)) * h; }
double EqCurveEditor::yToGain(float y, float h) { return juce::jlimit(-kRangeDb, kRangeDb, kRangeDb - 2 * kRangeDb * (double) y / h); }

namespace
{
float val(juce::AudioProcessorValueTreeState& a, const juce::String& id, float def)
{
    auto* v = a.getRawParameterValue(id);
    return v ? v->load() : def;
}
void write(juce::AudioProcessorValueTreeState& a, const juce::String& id, float real)
{
    if (auto* p = a.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(real));
}
}

juce::Point<float> EqCurveEditor::handlePosition(int band) const
{
    const float gain = apvts.getParameter(pid(band, "gain")) ? val(apvts, pid(band, "gain"), 0.f) : 0.f;
    return { freqToX(val(apvts, pid(band, "freq"), 1000.f), (float) getWidth()), gainToY(gain, (float) getHeight()) };
}

int EqCurveEditor::bandAt(juce::Point<float> pt, float radius) const
{
    int best = -1; float bestD = radius;
    for (int b = 0; b < EqNode::kNumBands; ++b)
    {
        if (val(apvts, pid(b, "on"), 0.f) < 0.5f) continue;
        const auto d = handlePosition(b).getDistanceFrom(pt);
        if (d <= bestD) { bestD = d; best = b; }
    }
    return best;
}

void EqCurveEditor::dragBandTo(int band, juce::Point<float> pt)
{
    auto gesture = [&](const juce::String& id, float v)
    {
        auto* p = apvts.getParameter(id);
        if (p == nullptr) return;
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(v));
        p->endChangeGesture();
    };
    gesture(pid(band, "freq"), (float) xToFreq(pt.x, (float) getWidth()));
    gesture(pid(band, "gain"), (float) yToGain(pt.y, (float) getHeight()));
}

void EqCurveEditor::scrollBandQ(int band, float d)
{
    auto* p = apvts.getParameter(pid(band, "q"));
    if (p == nullptr) return;
    p->beginChangeGesture();
    write(apvts, pid(band, "q"), juce::jlimit(0.1f, 10.f, val(apvts, pid(band, "q"), 1.f) * std::exp(d * 0.5f)));
    p->endChangeGesture();
}

void EqCurveEditor::paint(juce::Graphics& g)
{
    const auto w = (float) getWidth(), h = (float) getHeight();
    const juce::Colour ink(theme::current().ink);
    juce::Path clip;
    clip.addRoundedRectangle(getLocalBounds().toFloat(), theme::radius);
    g.reduceClipRegion(clip);
    g.fillAll(ink.withAlpha(0.1f));
    g.setColour(ink.withAlpha(0.15f));
    for (double f : { 20., 50., 100., 200., 500., 1000., 2000., 5000., 10000., 20000. }) g.drawVerticalLine((int) freqToX(f, w), 0.f, h);
    for (int db = -18; db <= 18; db += 6) g.drawHorizontalLine((int) gainToY(db, h), 0.f, w);
    g.setColour(ink.withAlpha(0.4f));
    g.drawHorizontalLine((int) gainToY(0, h), 0.f, w);
    g.setColour(ink.withAlpha(0.6f));
    g.setFont(theme::font(10.f));
    for (auto [f, t] : { std::pair { 100., "100" }, { 1000., "1k" }, { 10000., "10k" } })
        g.drawText(t, (int) freqToX(f, w) + 2, (int) h - 14, 30, 12, juce::Justification::left);
    for (int db : { -12, -6, 0, 6, 12 })
        g.drawText((db > 0 ? "+" : "") + juce::String(db), 2, (int) gainToY(db, h) - 12, 30, 12, juce::Justification::left);

    auto specs = EqNode::defaultSpecs();
    for (int b = 0; b < EqNode::kNumBands; ++b)
    {
        auto& s = specs[(size_t) b];
        s.on = val(apvts, pid(b, "on"), 0.f) > 0.5f;
        s.freq = val(apvts, pid(b, "freq"), (float) s.freq);
        s.gainDb = val(apvts, pid(b, "gain"), 0.f);
        s.q = val(apvts, pid(b, "q"), (float) s.q);
    }
    juce::Path path;
    for (int x = 0; x <= (int) w; ++x)
    {
        const auto y = gainToY(juce::jlimit(-kRangeDb, kRangeDb, EqNode::magnitudeDb(specs, xToFreq((float) x, w), sampleRate)), h);
        x == 0 ? path.startNewSubPath(0.f, y) : path.lineTo((float) x, y);
    }
    g.setColour(ink);
    g.strokePath(path, juce::PathStrokeType(2.f));
    for (int b = 0; b < EqNode::kNumBands; ++b)
        if (specs[(size_t) b].on)
        {
            const auto r = juce::Rectangle<float>(12.f, 12.f).withCentre(handlePosition(b));
            g.setColour(juce::Colour(b == dragged ? theme::select : theme::accent));
            g.fillEllipse(r);
            if (b == dragged) { g.setColour(ink); g.drawEllipse(r.reduced(0.5f), 1.f); }
        }
}

void EqCurveEditor::mouseDown(const juce::MouseEvent& e) { dragged = bandAt(e.position); }
void EqCurveEditor::mouseDrag(const juce::MouseEvent& e) { if (dragged >= 0) dragBandTo(dragged, e.position); }
void EqCurveEditor::mouseUp(const juce::MouseEvent&) { dragged = -1; }
void EqCurveEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (auto b = bandAt(e.position, 12.f); b >= 0) scrollBandQ(b, w.deltaY);
}
}
