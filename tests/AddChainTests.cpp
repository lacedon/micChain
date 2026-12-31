#include <catch2/catch_test_macros.hpp>
#include "ContentFixture.h"
#include "ui/AddChainPanel.h"
#include "ui/MicChainLookAndFeel.h"
using namespace micchain;
using namespace micchain::test;

namespace
{
juce::Rectangle<int> boundsIn(juce::Component& parent, juce::Component& c) { return parent.getLocalArea(&c, c.getLocalBounds()); }
}

TEST_CASE("AddChainPanel: one outlined button per built-in, registry order, at x 12 from y 65 with a 31 px pitch", "[ui][addchain]")
{
    ContentRig f;
    AddChainPanel p(f.r, f.known);
    p.setSize(506, 720);
    int y = 65;
    for (auto& id : f.r.ids())
    {
        auto* b = p.itemButton("+ " + f.r.displayName(id));
        REQUIRE(b != nullptr);
        CHECK(boundsIn(p, *b) == juce::Rectangle<int>(12, y, 172, 23));
        y += 31;
    }
    juce::String got;
    p.onAdd = [&](const juce::String& t) { got = t; };
    p.itemButton("+ Compressor")->onClick();
    CHECK(got == "compressor");
}

TEST_CASE("AddChainPanel: manufacturer groups start collapsed, toggle on click, keep their state across refreshes; no maker = Other", "[ui][addchain]")
{
    ContentRig f;
    f.addPlugin("AUFilter", "Apple"); f.addPlugin("AUDelay", "Apple"); f.addPlugin("Anon", "");
    AddChainPanel p(f.r, f.known);
    p.setSize(506, 720);
    REQUIRE(p.groupButton("Apple") != nullptr);
    REQUIRE(p.groupButton("Other") != nullptr);
    CHECK_FALSE(p.isExpanded("Apple"));
    CHECK(p.itemButton("+ AUFilter") == nullptr); // hidden while collapsed
    const int otherY = p.groupButton("Other")->getY();

    p.groupButton("Apple")->onClick();
    CHECK(p.isExpanded("Apple"));
    auto* filter = p.itemButton("+ AUFilter");
    REQUIRE(filter != nullptr);
    CHECK(filter->getX() == 24);
    CHECK(p.groupButton("Other")->getY() > otherY); // pushed down by the open group
    juce::String got;
    p.onAdd = [&](const juce::String& t) { got = t; };
    filter->onClick();
    CHECK(got == typeOf(desc("AUFilter", "Apple")));

    p.refresh();
    CHECK(p.isExpanded("Apple"));
    CHECK(p.itemButton("+ AUFilter") != nullptr);
    p.groupButton("Apple")->onClick();
    CHECK_FALSE(p.isExpanded("Apple"));
    CHECK(p.itemButton("+ AUFilter") == nullptr);
    CHECK(p.groupButton("Other")->getY() == otherY);
}

TEST_CASE("AddChainPanel: Scan states (no plugins, known, scanning, done)", "[ui][addchain]")
{
    ContentRig f;
    AddChainPanel p(f.r, f.known);
    p.setSize(506, 720);
    int scans = 0;
    p.onScan = [&] { ++scans; };
    // never scanned / none found
    CHECK(p.showsNoPlugins());
    CHECK(p.scanButton().getButtonText() == "Scan Plugins");
    CHECK(p.scanButton().getWidth() == 172);
    CHECK(p.scanButton().isEnabled());
    p.scanButton().onClick();
    CHECK(scans == 1);
    // scanning: does nothing, shows the progress text; stays enabled, or it would lose the keyboard focus (#135)
    p.setScanStatus(true, "Scanning 3/40");
    CHECK(p.scanButton().isEnabled());
    p.scanButton().onClick();
    CHECK(scans == 1);
    CHECK(p.scanButton().getButtonText() == "Scanning 3/40");
    // done with plugins found: list refreshed, small Rescan on the heading line, final status in the tooltip
    f.addPlugin("AUFilter", "Apple");
    p.setScanStatus(false, "Found 1 plugins, 0 failed");
    p.scanButton().onClick();
    CHECK(scans == 2);
    CHECK_FALSE(p.showsNoPlugins());
    CHECK(p.groupButton("Apple") != nullptr);
    CHECK(p.scanButton().getButtonText() == "Rescan");
    CHECK(p.scanButton().getWidth() == 64);
    CHECK(p.scanButton().getTooltip() == "Found 1 plugins, 0 failed");
    CHECK(p.scanButton().getY() < p.groupButton("Apple")->getY());
}

TEST_CASE("AddChainPanel: a scan that finds a plugin under a new name shows the new name (#135)", "[ui][addchain]")
{
    ContentRig f;
    f.addPlugin("Old", "Apple");
    AddChainPanel p(f.r, f.known);
    p.setSize(506, 720);
    p.groupButton("Apple")->onClick();
    REQUIRE(p.itemButton("+ Old") != nullptr);
    auto renamed = desc("Old", "Apple"); // the same file and ID
    renamed.name = "New";
    f.known.clear();
    f.known.addType(renamed);
    p.setScanStatus(false, "Found");
    CHECK(p.itemButton("+ Old") == nullptr);
    REQUIRE(p.itemButton("+ New") != nullptr);
    CHECK(p.itemButton("+ New")->getTitle() == "Add New");
    juce::String added;
    p.onAdd = [&](const juce::String& id) { added = id; };
    p.itemButton("+ New")->onClick();
    CHECK(added == typeOf(renamed));
}

TEST_CASE("AddChainPanel: Scan button is an accent CTA (fill, no border); dimmed while scanning; Plugins heading has a help icon", "[ui][addchain]")
{
    ContentRig f;
    AddChainPanel p(f.r, f.known);
    p.setSize(506, 720);
    auto pixel = [&](juce::Button& b, int x)
    {
        juce::Image img(juce::Image::ARGB, b.getWidth(), b.getHeight(), true);
        juce::Graphics g(img);
        b.paintEntireComponent(g, false);
        return img.getPixelAt(x, b.getHeight() / 2);
    };
    auto& scan = p.scanButton();
    const auto fill = pixel(scan, 4); // left padding, clear of the text
    CHECK(fill == juce::Colour(theme::accent));
    CHECK(pixel(scan, 0).getAlpha() == 255); // filled to the edge: no ink border
    CHECK(pixel(scan, 0).getRed() > 200);
    CHECK(scan.hasShadow());
    p.setScanStatus(true, "Scanning 3/40");
    CHECK_FALSE(scan.hasShadow());
    CHECK(pixel(scan, 4).getAlpha() < 200); // 50%
    const auto painted = [&](bool over, bool down)
    {
        juce::Image img(juce::Image::ARGB, scan.getWidth(), scan.getHeight(), true);
        juce::Graphics g(img);
        scan.paintButton(g, over, down);
        return img.getPixelAt(4, scan.getHeight() / 2);
    };
    CHECK(painted(true, false) == painted(false, false)); // no hover
    CHECK(painted(true, true) == painted(false, false));
    CHECK(MicChainLookAndFeel().getMouseCursorFor(scan) != juce::MouseCursor::PointingHandCursor);
    // list items stay outlined: transparent inside
    CHECK(pixel(*p.itemButton("+ Gain"), 4).getAlpha() == 0);

    auto& help = p.pluginsHelp();
    CHECK(help.isVisible());
    CHECK(help.getTooltip() == AddChainPanel::pluginsHelpText());
    CHECK(help.getTooltip().contains("VST3"));
    CHECK(help.getTooltip().contains("~/Library/Audio/Plug-Ins/VST3"));
    // after the heading, before the Rescan button, centred on the heading line
    p.setScanStatus(false, "done");
    f.addPlugin("AUFilter", "Apple"); p.refresh();
    const auto head = boundsIn(p, help);
    CHECK(head.getX() > 12 + 40);
    CHECK(head.getRight() < boundsIn(p, scan).getX());
    CHECK(std::abs(head.getCentreY() - (boundsIn(p, scan).getCentreY())) <= 1);
}

TEST_CASE("AddChainPanel: the scan result and the names of failed plugins are visible, hidden while scanning", "[ui][addchain]")
{
    ContentRig f;
    f.addPlugin("AUFilter", "Apple");
    AddChainPanel p(f.r, f.known);
    p.setSize(506, 440); // the minimum window's body with the warning band shown
    auto& result = p.scanResult();
    CHECK_FALSE(result.isVisible());
    const int groupY = p.groupButton("Apple")->getY();

    f.known.addToBlacklist("/x/Acme Verb.vst3");
    p.refresh();
    CHECK(result.isVisible());
    CHECK(result.getText() == "Failed to scan (scan again to retry):\nAcme Verb (VST3)");
    CHECK(p.groupButton("Apple")->getY() >= result.getBottom());

    p.setScanStatus(true, "Scanning 1/2");
    CHECK_FALSE(result.isVisible());
    CHECK(p.groupButton("Apple")->getY() == groupY);

    p.setScanStatus(false, "Found 1 plugins, 1 failed");
    CHECK(result.getText() == "Found 1 plugins, 1 failed\nFailed to scan (scan again to retry):\nAcme Verb (VST3)");

    f.known.clearBlacklistedFiles();
    p.setScanStatus(false, "Found 1 plugins, 0 failed");
    CHECK(result.getText() == "Found 1 plugins, 0 failed");

    // the longest fixed line is shown whole at the minimum width, clear of the scrollbar
    const juce::String noHelper = "The plugin scanner could not start. Reinstall MicChain, then scan again.";
    p.setScanStatus(false, noHelper);
    CHECK(juce::GlyphArrangement::getStringWidth(result.getFont(), noHelper) <= (float) result.getWidth());
    CHECK(result.getRight() <= 506 - 8);

    const juce::String notSaved = "Found 1234 plugins, 123 failed. The list could not be saved.";
    p.setScanStatus(false, notSaved);
    CHECK(juce::GlyphArrangement::getStringWidth(result.getFont(), notSaved) <= (float) result.getWidth());
}

TEST_CASE("AddChainPanel: each failed plugin keeps one line, long names are cut before the format", "[ui][addchain]")
{
    ContentRig f;
    AddChainPanel p(f.r, f.known);
    p.setSize(506, 440);
    const auto longName = juce::String::repeatedString("Wide Plugin ", 12);
    f.known.addToBlacklist("/x/" + longName + ".vst3");
    for (int i = 0; i < 49; ++i) f.known.addToBlacklist("/x/B" + juce::String(i) + ".vst3");
    p.refresh();
    auto& result = p.scanResult();
    REQUIRE(result.getHeight() == 16 * 51);

    const auto render = [&] { return result.createComponentSnapshot(result.getLocalBounds()); };
    const auto inkRight = [](const juce::Image& img, int line) // rightmost painted x of a 16 px line, -1 if blank
    {
        for (int x = img.getWidth() - 1; x >= 0; --x)
            for (int y = 16 * line; y < 16 * (line + 1); ++y)
                if (img.getPixelAt(x, y).getAlpha() > 64) return x;
        return -1;
    };
    auto img = render();
    CHECK(inkRight(img, 1) > 300);                                  // the long name, cut at the edge
    for (int line : { 2, 50 }) { CHECK(inkRight(img, line) > 0); CHECK(inkRight(img, line) < 150); } // "Bn (VST3)" on its own line

    const auto row = [&](const juce::String& text)
    {
        result.setText(text, juce::dontSendNotification);
        auto i = render();
        juce::String s;
        for (int y = 0; y < 16; ++y) for (int x = 0; x < i.getWidth(); ++x) s << (i.getPixelAt(x, y).getAlpha() > 64 ? '1' : '0');
        return s;
    };
    CHECK(row(longName + " (AU)") != row(longName + " (VST3)"));

    // hovering a cut line shows it whole
    result.setText("head\n" + longName + " (AU)", juce::dontSendNotification);
    const juce::Point<float> at(10.f, 24.f);
    const auto now = juce::Time::getCurrentTime();
    result.mouseMove({ juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0.f, 0.f, 0.f, 0.f, 0.f,
                       &result, &result, now, at, now, 0, false });
    CHECK(dynamic_cast<juce::TooltipClient&>(result).getTooltip() == longName + " (AU)");
}

TEST_CASE("Add Chain screen: an item appends to the end of the chain, selects the new tile and shows its screen", "[ui][addchain]")
{
    ContentRig f;
    f.c.insert(0, "gain"); f.c.insert(1, "gate");
    auto& w = f.build();
    w.canvas.addButton.onClick();
    CHECK(w.canvas.selectedEntry() == NodeCanvas::addChainEntryId);
    CHECK(w.screen == MainWindow::Screen::addChain);
    CHECK(w.addPanel.isVisible());
    CHECK_FALSE(w.inspector.isVisible());

    w.addPanel.itemButton("+ Compressor")->onClick();
    REQUIRE(f.c.size() == 3);
    CHECK(f.c.typeId(2) == "compressor");
    const auto id = f.c.entryId(2);
    CHECK(w.canvas.selectedEntry() == id);
    CHECK(w.canvas.tileForEntry(id)->isSelected());
    CHECK(w.screen == MainWindow::Screen::node);
    CHECK_FALSE(w.addPanel.isVisible());
    CHECK(w.inspector.isVisible());
    CHECK(w.inspector.titleText() == "MicChain: Compressor");
    CHECK(w.inspector.shownEntry() == id);
}

TEST_CASE("Add Chain screen: De-esser is listed after EQ and appends to the chain", "[ui][addchain]")
{
    ContentRig f;
    const auto ids = f.r.ids();
    const auto eq = std::find(ids.begin(), ids.end(), juce::String("eq"));
    REQUIRE(eq != ids.end());
    REQUIRE(eq + 1 != ids.end());
    CHECK(*(eq + 1) == "deesser");
    f.c.insert(0, "gain");
    auto& w = f.build();
    w.canvas.addButton.onClick();
    auto* add = w.addPanel.itemButton("+ De-esser");
    REQUIRE(add != nullptr);
    add->onClick();
    REQUIRE(f.c.size() == 2);
    CHECK(f.c.typeId(1) == "deesser");
    CHECK(w.inspector.titleText() == "MicChain: De-esser");
}

TEST_CASE("Add Chain screen: Pitch Shift is listed after De-esser and appends to the chain", "[ui][addchain]")
{
    ContentRig f;
    const auto ids = f.r.ids();
    const auto deesser = std::find(ids.begin(), ids.end(), juce::String("deesser"));
    REQUIRE(deesser != ids.end());
    REQUIRE(deesser + 1 != ids.end());
    CHECK(*(deesser + 1) == "pitch");
    f.c.insert(0, "gain");
    auto& w = f.build();
    w.canvas.addButton.onClick();
    auto* add = w.addPanel.itemButton("+ Pitch Shift");
    REQUIRE(add != nullptr);
    add->onClick();
    REQUIRE(f.c.size() == 2);
    CHECK(f.c.typeId(1) == "pitch");
    CHECK(w.inspector.titleText() == "MicChain: Pitch Shift");
}

TEST_CASE("Add Chain screen: a plugin item appends the plugin and opens its editor", "[ui][addchain][plugin]")
{
    ContentRig f;
    const auto type = f.addPlugin("AUFilter", "Apple");
    auto& w = f.build();
    w.select(NodeCanvas::addChainEntryId);
    w.addPanel.groupButton("Apple")->onClick();
    w.addPanel.itemButton("+ AUFilter")->onClick();
    REQUIRE(f.c.size() == 1);
    CHECK(f.c.typeId(0) == type);
    CHECK(w.canvas.selectedEntry() == f.c.entryId(0));
    CHECK(w.editors.isOpen(f.c.entryId(0)));
    CHECK(w.inspector.titleText() == "MicChain: AUFilter");
}

TEST_CASE("Add Chain screen: appending to a scrolled-to-top long chain scrolls the sidebar to the new tile", "[ui][addchain]")
{
    ContentRig f;
    for (int i = 0; i < 10; ++i) f.c.insert(i, "gain");
    auto& w = f.build();
    auto& vp = w.canvas.chainView();
    w.select(NodeCanvas::addChainEntryId);
    vp.setViewPosition(0, 0);
    w.addPanel.itemButton("+ Compressor")->onClick();
    REQUIRE(f.c.size() == 11);
    CHECK(vp.getViewPositionY() > 0);
    CHECK(vp.getViewArea().contains(w.canvas.tileForEntry(f.c.entryId(10))->getBounds()));
}
