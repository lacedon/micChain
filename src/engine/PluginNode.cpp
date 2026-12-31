#include "PluginNode.h"
#include "PlaceholderNode.h"
namespace micchain
{
namespace
{
// Not RAII on purpose: if the plugin throws, the marker stays and the next launch skips it.
template <typename Load> void guarded(PluginLoadGuard* guard, const juce::String& typeId, Load&& load)
{
    if (guard != nullptr) guard->begin(typeId);
    load();
    if (guard != nullptr) guard->end();
}
}

PluginNode::PluginNode(std::unique_ptr<juce::AudioPluginInstance> p, const juce::PluginDescription& d)
    : NodeBase({}), instance(std::move(p)), desc(d) {}

PluginNode::~PluginNode() { if (instance != nullptr) instance->releaseResources(); }

std::unique_ptr<PluginNode> PluginNode::create(const juce::PluginDescription& d, juce::AudioPluginFormatManager& formats, juce::String& error)
{
    if (!isUsableEffect(d)) { error = "Not an audio effect (instrument or no inputs)"; return nullptr; }
    std::unique_ptr<juce::AudioPluginInstance> p;
    try { p = formats.createPluginInstance(d, 48000.0, 512, error); }
    catch (...) { error = "Exception while creating plugin"; }
    if (p == nullptr) { if (error.isEmpty()) error = "Could not create plugin"; return nullptr; }
    auto n = std::make_unique<PluginNode>(std::move(p), d);
    if (!n->configureLayout()) { error = "Plugin supports neither mono nor stereo effect layout"; return nullptr; }
    return n;
}

bool PluginNode::configureLayout()
{
    using CS = juce::AudioChannelSet;
    if (layoutDone) return layoutOk; // negotiated once, before the instance is ever active
    layoutDone = true;
    if (instance->getBusCount(true) < 1 || instance->getBusCount(false) < 1) return false;
    const bool defaultStereo = instance->getMainBusNumInputChannels() == 2 && instance->getMainBusNumOutputChannels() == 2;
    // Other buses off; only if the plugin refuses that in both layouts (every Audio Unit does), keep them and feed them silence.
    // Not for Audio Unit mixers, splitters and mergers: they stay refused (a mixer starts silent).
    const bool mayKeep = desc.pluginFormatName != "AudioUnit" || desc.category == "Effect";
    for (bool keepOthers : { false, true })
        for (bool wantStereo : { defaultStereo, !defaultStereo })
        {
            if (keepOthers && !mayKeep) return false;
            auto l = instance->getBusesLayout();
            const auto cs = wantStereo ? CS::stereo() : CS::mono();
            l.inputBuses.set(0, cs); l.outputBuses.set(0, cs);
            for (int i = 1; !keepOthers && i < l.inputBuses.size(); ++i) l.inputBuses.set(i, CS::disabled());
            for (int i = 1; !keepOthers && i < l.outputBuses.size(); ++i) l.outputBuses.set(i, CS::disabled());
            const int n = wantStereo ? 2 : 1;
            if (instance->setBusesLayout(l) && instance->getMainBusNumInputChannels() == n && instance->getMainBusNumOutputChannels() == n
                && totalChannels() < kMaxChannels)
            { stereo = wantStereo; return layoutOk = true; }
        }
    return false;
}

juce::ValueTree PluginNode::getStateTree()
{
    juce::ValueTree t("Plugin");
    if (auto xml = desc.createXml()) t.setProperty("description", xml->toString(), nullptr);
    juce::MemoryBlock mb;
    try { instance->getStateInformation(mb); }
    catch (...) { mb.reset(); } // what was written before the throw is not a state
    if (mb.getSize() > 0) lastState = mb.toBase64Encoding(); // empty: also how JUCE's Audio Unit host reports a plugin error
    t.setProperty("state", lastState, nullptr);
    return t;
}

bool PluginNode::setStateTree(const juce::ValueTree& t)
{
    if (!t.hasType("Plugin")) return false;
    juce::PluginDescription saved;
    auto xml = juce::XmlDocument::parse(t["description"].toString());
    if (xml == nullptr || !saved.loadFromXml(*xml) || !saved.isDuplicateOf(desc)) return false;
    juce::MemoryBlock mb;
    const auto s = t["state"].toString();
    if (s.isNotEmpty() && !mb.fromBase64Encoding(s)) return false;
    if (mb.getSize() > 0)
    {
        lastState = s;
        guarded(guard, getTypeId(), [&] { instance->setStateInformation(mb.getData(), (int) mb.getSize()); });
    }
    return true;
}

void PluginNode::prepareToPlay(double sr, int block) { guarded(guard, getTypeId(), [&] { preparePlugin(sr, block); }); }

void PluginNode::preparePlugin(double sr, int block)
{
    const juce::ScopedValueSetter<bool> busy(preparing, true);
    ready = false; // processNode passes audio through unless everything below checks out
    rate = sr;
    maxBlock = block;
    if (!configureLayout() || block <= 0) return;
    if (prepared) instance->releaseResources(); // never re-prepare a live instance
    instance->setRateAndBufferSizeDetails(sr, block);
    instance->prepareToPlay(sr, block);
    prepared = true;
    const int n = stereo ? 2 : 1;
    if (instance->getMainBusNumInputChannels() != n || instance->getMainBusNumOutputChannels() != n
        || totalChannels() >= kMaxChannels) return; // never feed a mismatched buffer
    ready = true;
    scratch.setSize(totalChannels(), block);
    midi.ensureSize(2048);
    // shortcut: latency is read once here; a plugin whose latency changes later is not tracked. Upgrade: poll/listen in the controller.
    setLatencySamples(instance->getLatencySamples());
}

int PluginNode::totalChannels() const
{
    return juce::jmax(instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels());
}

void PluginNode::releaseResources() { instance->releaseResources(); prepared = false; }

void PluginNode::setBypassed(bool b)
{
    // Nothing can restart: leave the lock alone, or the audio thread could skip the plugin for a block. The same if it is
    // still heard after a bypass: it holds nothing old, and a restart would cut it off in the middle of the crossfade.
    if (b || !isBypassed() || !missedAudio()) { NodeBase::setBypassed(b); return; }
    // Not taken: the audio thread is still in the last block before the bypass, or this is a nested call during a restart,
    // so there is nothing old to forget. Waiting here would freeze the app if the plugin hangs.
    const juce::SpinLock::ScopedTryLockType lock(inUse);
    const bool restart = lock.isLocked() && prepared && !preparing;
    NodeBase::setBypassed(b); // before the restart, so a bypass clicked while the plugin runs a message loop wins
    if (!restart) return;
    // That message loop may also start the audio device with other values: then prepare again with those.
    double r; int n;
    do { r = rate; n = maxBlock; prepareToPlay(r, n); } while (r != rate || n != maxBlock);
}

void PluginNode::processNode(juce::AudioBuffer<float>& b)
{
    const juce::SpinLock::ScopedTryLockType lock(inUse);
    if (!lock.isLocked() || !ready) { passedThrough = true; return; } // restarting: pass the audio through
    midi.clear();
    auto* io = b.getWritePointer(0);
    const int total = b.getNumSamples();
    for (int pos = 0; pos < total; pos += maxBlock)
    {
        const int n = juce::jmin(maxBlock, total - pos);
        if (scratch.getNumChannels() == 1)
        {
            float* ch[1] = { io + pos };
            juce::AudioBuffer<float> view(ch, 1, n);
            instance->processBlock(view, midi);
            continue;
        }
        scratch.copyFrom(0, 0, io + pos, n);
        if (stereo) scratch.copyFrom(1, 0, io + pos, n);
        for (int c = stereo ? 2 : 1; c < scratch.getNumChannels(); ++c) scratch.clear(c, 0, n); // sidechain etc: silence
        juce::AudioBuffer<float> view(scratch.getArrayOfWritePointers(), scratch.getNumChannels(), n);
        instance->processBlock(view, midi);
        auto* l = scratch.getReadPointer(0); auto* r = scratch.getReadPointer(stereo ? 1 : 0);
        for (int i = 0; i < n; ++i) io[pos + i] = 0.5f * (l[i] + r[i]);
    }
}

NodeRegistry::Fallback makePluginFallback(juce::KnownPluginList& list, juce::AudioPluginFormatManager& formats, PluginLoadGuard* guard)
{
    return [&list, &formats, guard](const juce::String& typeId) -> std::unique_ptr<NodeBase>
    {
        if (!typeId.startsWith("plugin:")) return nullptr;
        const auto ident = typeId.fromFirstOccurrenceOf("plugin:", false, false);
        juce::String err = "Plugin not found", name;
        for (auto& d : list.getTypes())
            if (d.createIdentifierString() == ident)
            {
                name = d.name;
                if (guard != nullptr && guard->isSkipped(typeId)) break;
                std::unique_ptr<PluginNode> n;
                guarded(guard, typeId, [&] { n = PluginNode::create(d, formats, err); });
                if (n != nullptr) { n->setLoadGuard(guard); return n; }
                break;
            }
        if (guard != nullptr && guard->isSkipped(typeId)) err = skippedReason;
        return std::make_unique<PlaceholderNode>(typeId, err, name);
    };
}
}
