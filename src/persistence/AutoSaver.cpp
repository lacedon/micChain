#include "AutoSaver.h"
#include "persistence/ChainSerializer.h"
namespace micchain
{
AutoSaver::AutoSaver(ChainController& c, PresetStore& s, int d) : controller(c), store(s), debounceMs(d)
{
    savedXml = serialize();
    startTimer(250);
}
AutoSaver::~AutoSaver() = default;
void AutoSaver::setMonitorDeviceUid(const juce::String& u) { monUid = u; }
void AutoSaver::setMonitorGainDb(float db) { monDb = db; }
void AutoSaver::setBufferSize(int n) { bufSize = n; }
void AutoSaver::setProcessingEnabled(bool b) { procEnabled = b; }
void AutoSaver::setListenMode(ListenMode m) { listenMode = m; }
void AutoSaver::setSinkDeviceUid(const juce::String& u) { sinkUid = u; }
void AutoSaver::setSinkChannel(int c) { sinkCh = c; }
void AutoSaver::setInputDeviceUid(const juce::String& u) { uid = u; }
juce::ValueTree AutoSaver::tree() const
{
    auto t = toValueTree(controller);
    if (uid.isNotEmpty()) t.setProperty("inputDeviceUid", uid, nullptr);
    if (monUid.isNotEmpty()) t.setProperty("monitorDeviceUid", monUid, nullptr);
    if (monDb) t.setProperty("monitorGainDb", *monDb, nullptr);
    t.setProperty("sinkDeviceUid", sinkUid, nullptr);
    t.setProperty("sinkChannel", sinkCh, nullptr);
    if (bufSize > 0) t.setProperty("bufferSize", bufSize, nullptr);
    if (procEnabled) t.setProperty("processingEnabled", *procEnabled, nullptr);
    if (listenMode) t.setProperty("listenMode", *listenMode == ListenMode::Auto ? "auto" : *listenMode == ListenMode::On ? "on" : "off", nullptr);
    return t;
}
juce::String AutoSaver::serialize() const { return tree().toXmlString(); }

void AutoSaver::tick(juce::int64 now)
{
    const auto xml = serialize();
    if (xml == savedXml) { changing = false; return; }
    if (!changing || xml != seenXml) { seenXml = xml; changedAt = now; changing = true; return; }
    if (now - changedAt >= debounceMs) flush();
}
void AutoSaver::flush()
{
    const auto t = tree();
    const auto xml = t.toXmlString();
    changing = false;
    if (xml != savedXml && store.saveCurrent(t)) savedXml = xml;
}
void AutoSaver::timerCallback() { tick((juce::int64) juce::Time::getMillisecondCounter()); }

void restoreCurrent(ChainController& c, PresetStore& store, const juce::ValueTree& saved)
{
    juce::StringArray warnings;
    const bool restored = restore(c, saved, warnings);
    const bool complete = restored && c.size() == saved.getChildWithName("Chain").getNumChildren(); // restore() skips unknown nodes
    if (!restored || c.size() == 0) c.loadDefault();
    if (complete || !store.currentFile().existsAsFile() || !store.quarantineCurrent() || !restored) return;
    auto t = saved.createCopy(); // keep the settings and the nodes that did load, even if nothing is edited in this session
    t.removeChild(t.getChildWithName("Chain"), nullptr);
    t.addChild(toValueTree(c).getChildWithName("Chain").createCopy(), -1, nullptr);
    store.saveCurrent(t);
}
}
