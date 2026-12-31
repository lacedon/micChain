#include "ui/PluginEditorWindow.h"
#include <utility>
namespace micchain
{
ClampedEditor clampEditorBounds(juce::Point<int> e, juce::Rectangle<int> a)
{
    const juce::Point<int> size { juce::jmin(e.x, a.getWidth()), juce::jmin(e.y, a.getHeight()) };
    return { size, size != e };
}

PluginEditorWindow::PluginEditorWindow(const juce::String& t, std::function<void()> c)
    : juce::DocumentWindow(t, juce::Colours::black, closeButton), onClose(std::move(c)) {}
PluginEditorWindow::~PluginEditorWindow() { release(); }

std::unique_ptr<juce::Component> PluginEditorWindow::release()
{
    // Forget the editor in the plugin too, or a window opened before the editor is deleted would be given the same one.
    if (auto* ed = editor(); ed != nullptr && bound != nullptr) bound->editorBeingDeleted(ed);
    bound = nullptr;
    auto old = std::move(content); // first: taking it out runs plugin code, which may release or re-bind this window
    try { if (old != nullptr) removeChildComponent(old.get()); }
    catch (...) {} // from the plugin: the editor is out by then, and the caller must go on with the other windows
    // Unless a re-bind in there filled the window. Also when nested in an outer release(), or a resize would lay out the
    // editor that one is taking out.
    if (content == nullptr) clearContentComponent();
    return old;
}

void PluginEditorWindow::bind(PluginNode& n)
{
    auto* const p = bound = n.plugin();
    if (p == nullptr) return;
    const juce::ScopedValueSetter<juce::AudioProcessor*> inCall(inEditorCall, p);
    // The plugin must forget a dropped editor, also when its code throws below: it would be given out again.
    auto drop = [p](juce::AudioProcessorEditor* e) { p->editorBeingDeleted(e); delete e; };
    std::unique_ptr<juce::AudioProcessorEditor, decltype(drop)> created(nullptr, drop);
    // Plugin code may run a message loop that closes or re-binds this window: then the new editor is dropped.
    const auto gone = [&] { return bound != p; };
    {
        const juce::ScopedValueSetter<bool> creating(n.creatingEditor, true);
        if (p->hasEditor()) created.reset(p->createEditorAndMakeActive());
    }
    if (gone()) return;
    if (created == nullptr) created.reset(new juce::GenericAudioProcessorEditor(*p));
    auto* const ed = created.get();
    ed->setVisible(true); // now: inside setContentNonOwned() a close would leave the editor in the closed window
    if (gone()) return;
    auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
    area = area.withTrimmedTop(getTitleBarHeight()); // window frame; content must fit under the title bar
    const auto c = clampEditorBounds({ ed->getWidth(), ed->getHeight() }, area);
    // Once, while the window is still hidden: setResizable() also fronts a visible window and takes the keyboard focus,
    // which a re-bind (every chain edit) must not do.
    if (!std::exchange(resizableSet, true)) setResizable(ed->isResizable() || c.needsViewport, false);
    if (gone()) return;
    if (c.needsViewport)
    {
        auto* vp = new juce::Viewport();
        vp->setSize(c.size.x, c.size.y);
        content.reset(vp);
        setContentNonOwned(vp, true);
        vp->setViewedComponent(created.release(), true); // last: the editor must be where release() finds it when it is attached
    }
    else
    {
        content.reset(created.release());
        setContentNonOwned(ed, true);
    }
}

juce::AudioProcessor* PluginEditorWindow::boundProcessor() const { return bound; }
juce::AudioProcessorEditor* PluginEditorWindow::editor() const
{
    auto* c = getContentComponent();
    if (auto* vp = dynamic_cast<juce::Viewport*>(c)) c = vp->getViewedComponent();
    return dynamic_cast<juce::AudioProcessorEditor*>(c);
}
void PluginEditorWindow::closeButtonPressed() { auto f = onClose; if (f) f(); } // f may destroy this window

// On the stack around every call into a plugin's editor, which may run a message loop. Until the outermost one ends, removed
// windows and editors stay alive in `dying` and replaced plugins in the engine.
struct PluginEditorManager::Busy
{
    explicit Busy(PluginEditorManager& x) : m(x), hold(x.controller.holdGarbage()) { ++m.busy; }
    ~Busy()
    {
        // One at a time and still busy: a destructor may run a message loop that adds to the list.
        while (m.busy == 1 && !m.dying.empty()) { const auto last = std::move(m.dying.back()); m.dying.pop_back(); }
        --m.busy;
    }
    PluginEditorManager& m;
    const Engine::GarbageHold hold;
};

// Any resize, also by the user or the system, runs the plugin's code in resized().
struct PluginEditorManager::Window : PluginEditorWindow
{
    Window(PluginEditorManager& x, const juce::String& t, std::function<void()> c) : PluginEditorWindow(t, std::move(c)), m(x) {}
    void resized() override
    {
        auto b = std::make_unique<Busy>(m);
        {
            const juce::ScopedValueSetter<bool> inCall(showing, true); // close() must not delete the editor at once
            PluginEditorWindow::resized();
        }
        if (m.busy > 1 || m.dying.empty()) return;
        m.resizeHold = std::move(b); // JUCE and the system still use this window: delete it from the message loop
        m.triggerAsyncUpdate();
    }
    PluginEditorManager& m;
};
void PluginEditorManager::handleAsyncUpdate() { resizeHold.reset(); }

PluginEditorManager::PluginEditorManager(ChainController& c, bool s) : controller(c), show(s)
{
    controller.addChangeListener(this);
    controller.beforeChange = [this] // old plugin instances may die once the edit ends
    {
        const Busy b(*this);
        for (auto it = windows.begin(); it != windows.end();)
        {
            const auto id = it->first;
            auto& w = *it->second;
            auto* n = dynamic_cast<PluginNode*>(controller.liveNode(id));
            // Not an editor of the live plugin: a chain edit made while an earlier one was taken out has bound it already.
            if (n == nullptr || w.boundProcessor() != n->plugin()) dying.push_back(w.release());
            it = windows.upper_bound(id); // by id: taking an editor out runs plugin code too
        }
    };
}
PluginEditorManager::~PluginEditorManager()
{
    controller.beforeChange = nullptr;
    controller.removeChangeListener(this);
    closeAll();
    resizeHold.reset(); // the message loop may not run again
}

bool PluginEditorManager::open(ChainController::EntryId id)
{
    const Busy b(*this);
    auto* n = dynamic_cast<PluginNode*>(controller.liveNode(id));
    if (n == nullptr || n->plugin() == nullptr) return false;
    const bool isNew = !isOpen(id);
    if (isNew)
    {
        if (n->creatingEditor) return true; // a second createEditor() inside the first one crashes plugins
        // Listed before it is bound, so a close or a chain edit during bind() reaches it.
        auto& w = *(windows[id] = std::make_unique<Window>(*this, n->plugin()->getName(), [this, id] { close(id); }));
        if (!bind(id, w, *n)) return false;
    }
    if (auto* w = window(id); w != nullptr && show)
    {
        try
        {
            const juce::ScopedValueSetter<bool> inCall(w->showing, true);
            if (isNew) w->centreWithSize(w->getWidth(), w->getHeight());
            w->setVisible(true);
            if (window(id) == w) w->toFront(true); // showing it may have closed it
        }
        catch (...) // from the plugin
        {
            if (window(id) == w) close(id);
            return isOpen(id);
        }
    }
    return true;
}

// catch (...) also gets the NSException of a plugin's own view. MicChain's code in bind() throws nothing itself.
bool PluginEditorManager::bind(ChainController::EntryId id, PluginEditorWindow& w, PluginNode& n)
{
    auto* const p = n.plugin();
    try { w.bind(n); }
    catch (...)
    {
        // Unless a message loop in there closed or re-bound the window: then only a dropped editor failed.
        if (window(id) != &w || w.boundProcessor() != p) return true;
        close(id); // no empty window left behind: the next open() tries again
        return false;
    }
    return true;
}

bool PluginEditorManager::isOpen(ChainController::EntryId id) const { return windows.count(id) > 0; }
PluginEditorWindow* PluginEditorManager::window(ChainController::EntryId id) const
{
    auto it = windows.find(id);
    return it == windows.end() ? nullptr : it->second.get();
}
int PluginEditorManager::numOpen() const { return (int) windows.size(); }
void PluginEditorManager::close(ChainController::EntryId id)
{
    const Busy b(*this);
    auto it = windows.find(id);
    if (it == windows.end()) return;
    auto& w = *it->second;
    dying.push_back(std::move(it->second));
    windows.erase(it);
    auto* const p = w.boundProcessor();
    auto old = w.release();
    w.setVisible(false); // the user closed it: gone now, even if it is deleted later
    // Unless its code is on the stack, delete the editor now: a plugin may refuse a second one while it lives.
    if (w.showing || w.inEditorCall == p) dying.push_back(std::move(old));
}
void PluginEditorManager::closeAll()
{
    const Busy b(*this); // one hold for all: an edit made while one editor dies must not free the next one's plugin
    while (!windows.empty()) close(windows.begin()->first);
}

void PluginEditorManager::changeListenerCallback(juce::ChangeBroadcaster*)
{
    const Busy b(*this);
    // By id, not by iterator: bind() may run a message loop that closes, opens or re-binds windows.
    for (auto it = windows.begin(); it != windows.end();)
    {
        const auto id = it->first;
        auto& w = *it->second;
        auto* n = dynamic_cast<PluginNode*>(controller.liveNode(id));
        if (n == nullptr || n->plugin() == nullptr) close(id);
        else if (w.boundProcessor() != n->plugin()) bind(id, w, *n); // beforeChange has taken the old editor out
        it = windows.upper_bound(id);
    }
}
}
