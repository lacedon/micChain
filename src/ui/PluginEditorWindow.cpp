#include "ui/PluginEditorWindow.h"
namespace micchain
{
ClampedEditor clampEditorBounds(juce::Point<int> e, juce::Rectangle<int> a)
{
    const juce::Point<int> size { juce::jmin(e.x, a.getWidth()), juce::jmin(e.y, a.getHeight()) };
    return { size, size != e };
}

PluginEditorWindow::PluginEditorWindow(const juce::String& t, PluginNode& n, std::function<void()> c)
    : juce::DocumentWindow(t, juce::Colours::black, closeButton), onClose(std::move(c))
{
    bind(n);
}
PluginEditorWindow::~PluginEditorWindow() { release(); }

void PluginEditorWindow::release()
{
    bound = nullptr;
    clearContentComponent(); // the editor must die before its plugin instance
}

void PluginEditorWindow::bind(PluginNode& n)
{
    release();
    bound = n.plugin();
    if (bound == nullptr) return;
    juce::AudioProcessorEditor* ed = bound->hasEditor() ? bound->createEditorIfNeeded() : nullptr;
    if (ed == nullptr) ed = new juce::GenericAudioProcessorEditor(*bound);
    auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
    area = area.withTrimmedTop(getTitleBarHeight()); // window frame; content must fit under the title bar
    const auto c = clampEditorBounds({ ed->getWidth(), ed->getHeight() }, area);
    setResizable(ed->isResizable() || c.needsViewport, false);
    if (c.needsViewport)
    {
        auto* vp = new juce::Viewport();
        vp->setViewedComponent(ed, true);
        vp->setSize(c.size.x, c.size.y);
        setContentOwned(vp, true);
    }
    else
        setContentOwned(ed, true);
}

juce::AudioProcessor* PluginEditorWindow::boundProcessor() const { return bound; }
juce::AudioProcessorEditor* PluginEditorWindow::editor() const
{
    auto* c = getContentComponent();
    if (auto* vp = dynamic_cast<juce::Viewport*>(c)) c = vp->getViewedComponent();
    return dynamic_cast<juce::AudioProcessorEditor*>(c);
}
void PluginEditorWindow::closeButtonPressed() { auto f = onClose; if (f) f(); } // f may destroy this window

PluginEditorManager::PluginEditorManager(ChainController& c, bool s) : controller(c), show(s)
{
    controller.addChangeListener(this);
    controller.beforeChange = [this] { for (auto& w : windows) w.second->release(); }; // old plugin instances may die once the edit ends
}
PluginEditorManager::~PluginEditorManager()
{
    controller.beforeChange = nullptr;
    controller.removeChangeListener(this);
    closeAll();
}

bool PluginEditorManager::open(ChainController::EntryId id)
{
    auto* n = dynamic_cast<PluginNode*>(controller.liveNode(id));
    if (n == nullptr || n->plugin() == nullptr) return false;
    auto& w = windows[id];
    if (w == nullptr)
    {
        w = std::make_unique<PluginEditorWindow>(n->plugin()->getName(), *n, [this, id] { close(id); });
        if (show) w->centreWithSize(w->getWidth(), w->getHeight());
    }
    if (show) { w->setVisible(true); w->toFront(true); }
    return true;
}

bool PluginEditorManager::isOpen(ChainController::EntryId id) const { return windows.count(id) > 0; }
PluginEditorWindow* PluginEditorManager::window(ChainController::EntryId id) const
{
    auto it = windows.find(id);
    return it == windows.end() ? nullptr : it->second.get();
}
int PluginEditorManager::numOpen() const { return (int) windows.size(); }
void PluginEditorManager::close(ChainController::EntryId id) { windows.erase(id); }
void PluginEditorManager::closeAll() { windows.clear(); }

void PluginEditorManager::changeListenerCallback(juce::ChangeBroadcaster*)
{
    for (auto it = windows.begin(); it != windows.end();)
    {
        auto* n = dynamic_cast<PluginNode*>(controller.liveNode(it->first));
        if (n == nullptr || n->plugin() == nullptr) it = windows.erase(it);
        else { it->second->bind(*n); ++it; }
    }
}
}
