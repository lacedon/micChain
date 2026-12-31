#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PumpUntil.h"

namespace micchain::test
{
// A window that is never on the screen: it only remembers whether it is focused and what was repainted. Real focus, Tab
// (press) and clicks work in it. Return it from createNewPeer() of the top-level component, and call setAccessible(false) on
// that component before addToDesktop(): there is no native view for screen readers.
struct OffscreenPeer : juce::ComponentPeer
{
    using juce::ComponentPeer::ComponentPeer;
    void* getNativeHandle() const override { return nullptr; }
    void setVisible(bool) override {}
    void setTitle(const juce::String&) override {}
    void setBounds(const juce::Rectangle<int>& b, bool) override { bounds = b; handleMovedOrResized(); }
    juce::Rectangle<int> getBounds() const override { return bounds; }
    juce::Point<float> localToGlobal(juce::Point<float> p) override { return p + bounds.getPosition().toFloat(); }
    juce::Point<float> globalToLocal(juce::Point<float> p) override { return p - bounds.getPosition().toFloat(); }
    void setMinimised(bool) override {}
    bool isMinimised() const override { return false; }
    bool isShowing() const override { return true; }
    void setFullScreen(bool) override {}
    bool isFullScreen() const override { return false; }
    void setIcon(const juce::Image&) override {}
    bool contains(juce::Point<int> p, bool) const override { return bounds.withZeroOrigin().contains(p); }
    OptionalBorderSize getFrameSizeIfPresent() const override { return OptionalBorderSize { juce::BorderSize<int>() }; }
    juce::BorderSize<int> getFrameSize() const override { return {}; }
    bool setAlwaysOnTop(bool) override { return true; }
    void toFront(bool) override {}
    void toBehind(juce::ComponentPeer*) override {}
    bool isFocused() const override { return focused; }
    void grabFocus() override { focused = true; }
    void textInputRequired(juce::Point<int>, juce::TextInputTarget&) override {}
    void repaint(const juce::Rectangle<int>& r) override { repainted.add(r); }
    void performAnyPendingRepaintsNow() override {}
    void setAlpha(float) override {}
    juce::StringArray getAvailableRenderingEngines() override { return {}; }

    bool press(const juce::KeyPress& k) { return handleKeyPress(k); }
    bool press(int keyCode, juce::ModifierKeys mods = {}) { return press(juce::KeyPress(keyCode, mods, 0)); }
    void click(juce::Component& c) { click(c, c.getLocalBounds().getCentre()); }
    void click(juce::Component& c, juce::Point<int> p)
    {
        const auto at = getComponent().getLocalPoint(&c, p).toFloat();
        for (auto mods : { juce::ModifierKeys(), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), juce::ModifierKeys() })
            handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse, at, mods, 0.f, 0.f, juce::Time::currentTimeMillis());
    }

    juce::Rectangle<int> bounds;
    bool focused = false;
    juce::RectangleList<int> repainted;
};

// Puts `child` (not owned) in an off-screen window of its size.
struct KeyboardFocusHost : juce::Component
{
    explicit KeyboardFocusHost(juce::Component& child)
    {
        setAccessible(false);
        setSize(child.getWidth(), child.getHeight());
        addAndMakeVisible(child);
        child.setTopLeftPosition(0, 0);
        setVisible(true);
        addToDesktop(0);
        peer().grabFocus();
    }
    ~KeyboardFocusHost() override { removeAllChildren(); removeFromDesktop(); }
    juce::ComponentPeer* createNewPeer(int flags, void*) override { return new OffscreenPeer(*this, flags); }
    OffscreenPeer& peer() { return *static_cast<OffscreenPeer*>(getPeer()); }

    // JUCE adds and removes the focus ring asynchronously. On a busy Mac a fixed time is too short for what is already posted,
    // so wait for a marker behind it first.
    static void settle()
    {
        const auto arrived = std::make_shared<bool>(false);
        juce::MessageManager::callAsync([arrived] { *arrived = true; });
        pumpUntil([&] { return *arrived; });
        juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    }
    juce::Image shot(juce::Rectangle<int> area) { settle(); return createComponentSnapshot(area); }
    // The control and the space its ring takes.
    juce::Image shot(juce::Component& c, int margin = 6) { return shot(getLocalArea(&c, c.getLocalBounds()).expanded(margin)); }
    // Presses Tab until `target` has the focus.
    bool tabTo(juce::Component& target)
    {
        if (!hasKeyboardFocus(true)) grabKeyboardFocus();
        for (int i = 0; i < 100; ++i)
        {
            peer().press(juce::KeyPress::tabKey);
            if (target.hasKeyboardFocus(false)) return true;
        }
        return false;
    }
};

inline bool sameImage(const juce::Image& a, const juce::Image& b)
{
    if (a.getBounds() != b.getBounds()) return false;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return false;
    return true;
}
}
