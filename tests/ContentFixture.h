#pragma once
#include "ChainHarness.h"
#include "FakePlugin.h"
#include "app/MainWindow.h"
#include "nodes/BuiltInNodes.h"

namespace micchain::test
{
// MainWindow::Content (sidebar + body) without a window: presets/plugins.xml live in a fresh temp dir (never the user's settings),
// plugin editor windows are created hidden. Call build() after adding plugins / chain entries you want present at construction.
struct ContentRig
{
    NodeRegistry r = [] { NodeRegistry x; registerBuiltInNodes(x); return x; }();
    Rig rig { 1.f };
    ChainController c { rig.e, r };
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("micchain-content-test", "");
    PresetStore store { dir };
    juce::KnownPluginList known;
    PluginScanner scanner { {}, 1000 };
    std::unique_ptr<MainWindow::Content> content;

    ContentRig() { dir.createDirectory(); }
    ~ContentRig() { content.reset(); dir.deleteRecursively(); }
    MainWindow::Content& build()
    {
        content = std::make_unique<MainWindow::Content>(c, r, store, known, scanner, dir.getChildFile("plugins.xml"), false);
        content->setSize(826, 720);
        content->setVisible(true);
        return *content;
    }
    // Registers a Fake plugin (also in the known list unless !listed) and returns its type id.
    juce::String addPlugin(const juce::String& name, const juce::String& maker, bool listed = true)
    {
        const auto d = desc(name, maker);
        if (listed) known.addType(d);
        r.registerNode(typeOf(d), name, [d, name] { return std::make_unique<PluginNode>(std::make_unique<Fake>(name), d); });
        return typeOf(d);
    }
};
}
