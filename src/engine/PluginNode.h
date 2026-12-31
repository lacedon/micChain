#pragma once
#include <functional>
#include "NodeBase.h"
#include "NodeRegistry.h"
#include "PluginLoadGuard.h"

namespace micchain
{
// Hosts a juce::AudioPluginInstance as a mono node with a mono or stereo main bus (mono input duplicated to both channels,
// output = average of both). Extra buses the plugin will not switch off get silence in and are ignored out. State tree: type "Plugin", properties "description" (PluginDescription XML string)
// and "state" (base64 of plugin getStateInformation,
// or the last state read or restored if that throws or gives nothing).
class PluginNode : public NodeBase
{
public:
    ~PluginNode() override;
    PluginNode(std::unique_ptr<juce::AudioPluginInstance>, const juce::PluginDescription&);
    // Message thread, synchronous. nullptr + error on failure.
    static std::unique_ptr<PluginNode> create(const juce::PluginDescription&, juce::AudioPluginFormatManager&, juce::String& error);

    juce::String getTypeId() const override { return "plugin:" + desc.createIdentifierString(); }
    // Non-RT. Negotiated once (cached; later calls never touch the instance). Prefers the plugin's default main-bus layout (stereo if default is stereo, else mono), with other buses disabled, or left as they are if the plugin refuses that (not for Audio Unit mixers, splitters and mergers). False = plugin unusable (node then passes audio through).
    bool configureLayout();
    juce::AudioPluginInstance* plugin() noexcept { return instance.get(); }
    bool creatingEditor = false; // message thread: set while plugin()'s editor is being created
    juce::ValueTree getStateTree() override;
    bool setStateTree(const juce::ValueTree&) override;
    // Forwards to the plugin and calls setLatencySamples(plugin->getLatencySamples()) so Chain::totalLatencySamples() sees it.
    void prepareToPlay(double sr, int maxBlock) override;
    void releaseResources() override;
    // Enabling restarts a plugin that missed audio while it was bypassed: it still holds the sound it heard last. Runs
    // plugin code, so the caller needs an Engine::GarbageHold.
    void setBypassed(bool) override;
    // No reset() override on purpose: it runs on the audio thread, and JUCE's VST3 host takes a lock in reset().
    void setLoadGuard(PluginLoadGuard* g) { guard = g; } // told while the plugin's own load code runs
protected:
    void processNode(juce::AudioBuffer<float>&) override;
private:
    void preparePlugin(double sr, int maxBlock);
    int totalChannels() const; // what processBlock() must be given
    static constexpr int kMaxChannels = 32; // from 32 channels on, a juce::AudioBuffer view allocates on the audio thread
    PluginLoadGuard* guard = nullptr;
    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::PluginDescription desc;
    juce::String lastState; // base64, last read or restored: saved instead when the plugin's state cannot be read
    juce::AudioBuffer<float> scratch;
    juce::MidiBuffer midi;
    // Only ever tried, never waited for. Taken: the audio thread is in processNode(), or the plugin is restarting.
    juce::SpinLock inUse;
    double rate = 0.0; // of the last prepareToPlay()
    bool preparing = false; // message thread: preparePlugin() is on the stack
    bool stereo = false, ready = false, layoutDone = false, layoutOk = false, prepared = false;
    int maxBlock = 0;
};

// Audio effects only: no instruments, at least one input channel.
inline bool isUsableEffect(const juce::PluginDescription& d) { return !d.isInstrument && d.numInputChannels > 0; }

// Standard registry fallback: known plugin id (in `list`) -> PluginNode; creation failure, unknown id or an id `guard` skips
// -> PlaceholderNode. The guard must outlive the nodes.
NodeRegistry::Fallback makePluginFallback(juce::KnownPluginList& list, juce::AudioPluginFormatManager& formats, PluginLoadGuard* guard = nullptr);
}
