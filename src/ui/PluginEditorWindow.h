#pragma once
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include "engine/ChainController.h"
#include "engine/PluginNode.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace micchain
{
// Window size for an editor of editorSize: the editor size clamped to `available`; needsViewport when it had to shrink.
struct ClampedEditor { juce::Point<int> size; bool needsViewport; };
ClampedEditor clampEditorBounds(juce::Point<int> editorSize, juce::Rectangle<int> available);

// Window showing a hosted plugin's own editor (createEditorAndMakeActive) or a GenericAudioProcessorEditor when !hasEditor().
class PluginEditorWindow : public juce::DocumentWindow
{
public:
    PluginEditorWindow(const juce::String& title, std::function<void()> onClose);
    ~PluginEditorWindow() override;
    std::unique_ptr<juce::Component> release();   // takes the editor out; delete it before its plugin dies
    void bind(PluginNode&);                       // build an editor for this node; call release() first
    juce::AudioProcessor* boundProcessor() const; // plugin() of the bound node, nullptr if none
    juce::AudioProcessorEditor* editor() const;   // current content editor
    void closeButtonPressed() override;           // calls onClose
    juce::AudioProcessor* inEditorCall = nullptr; // plugin whose editor code, run by bind(), is on the stack (innermost)
    bool showing = false; // the window is being shown or resized: runs the code of whichever editor is in it by then
private:
    std::function<void()> onClose;
    juce::AudioProcessor* bound = nullptr;
    bool resizableSet = false;
    std::unique_ptr<juce::Component> content; // the editor or its viewport; owned here so release() can hand it over
};

// One window per chain entry id. Re-binds to the new live PluginNode on every controller change; closes windows of removed entries.
class PluginEditorManager : private juce::ChangeListener, private juce::AsyncUpdater
{
public:
    // showWindows=false: windows are created but never made visible/added to the desktop (tests).
    explicit PluginEditorManager(ChainController&, bool showWindows = true);
    ~PluginEditorManager() override;
    // True if the entry is a live PluginNode (window created or brought to front); false for built-ins / placeholders / unknown ids (no window),
    // and if the plugin threw: its window is closed, and the next open() tries again.
    // True without a window while that plugin's editor is still being created: closed and asked for again in there.
    bool open(ChainController::EntryId);
    bool isOpen(ChainController::EntryId) const;
    PluginEditorWindow* window(ChainController::EntryId) const;
    int numOpen() const;
    void close(ChainController::EntryId);
    void closeAll();
private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void handleAsyncUpdate() override;
    bool bind(ChainController::EntryId, PluginEditorWindow&, PluginNode&); // false if the plugin threw and its window was closed
    ChainController& controller;
    bool show;
    std::map<ChainController::EntryId, std::unique_ptr<PluginEditorWindow>> windows;
    struct Busy;
    struct Window;
    std::vector<std::unique_ptr<juce::Component>> dying; // see Busy
    int busy = 0;
    std::unique_ptr<Busy> resizeHold; // set after a resize in which something was removed
};
}
