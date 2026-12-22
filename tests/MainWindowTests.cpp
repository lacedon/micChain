#include <catch2/catch_test_macros.hpp>
#include "ContentFixture.h"
using namespace micchain;
using namespace micchain::test;

TEST_CASE("Content: removing the selected node goes Home with the inspector cleared", "[ui][window]")
{
    ContentRig f;
    f.c.insert(0, "gain");
    const auto comp = f.c.insert(1, "compressor");
    auto& w = f.build();
    w.select(comp);
    REQUIRE(w.screen == MainWindow::Screen::node);
    REQUIRE(w.inspector.control("threshold") != nullptr);

    f.c.remove(comp);
    CHECK(w.canvas.selectedEntry() == ChainController::invalidId);
    CHECK(w.screen == MainWindow::Screen::home);
    CHECK_FALSE(w.inspector.isVisible());
    CHECK(w.inspector.node() == nullptr);
    CHECK(w.inspector.shownEntry() == ChainController::invalidId);
    CHECK(w.inspector.control("threshold") == nullptr); // rows (and their parameter attachments) are gone
    CHECK(w.inspector.titleText().isEmpty());
    f.c.insert(1, "gate"); // a later rebuild must not re-bind the inspector to anything
    CHECK(w.screen == MainWindow::Screen::home);
    CHECK(w.inspector.node() == nullptr);
}

TEST_CASE("Content: Processing checkbox and R fire onRawCompareChanged(!processing); the model's rawCompare syncs the checkbox", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    std::vector<bool> raw;
    w.header.onRawCompareChanged = [&](bool r) { raw.push_back(r); };
    auto& box = w.canvas.processingToggle;
    REQUIRE(box.getToggleState());

    box.setToggleState(false, juce::dontSendNotification); // a user click
    box.onClick();
    CHECK(raw == std::vector<bool> { true });
    CHECK(w.canvas.handleShortcut(juce::KeyPress('r', {}, 'r')));
    CHECK(raw == std::vector<bool> { true, false });
    CHECK(box.getToggleState());

    HeaderBar::Model m;
    m.rawCompare = true;
    w.header.pollModel = [&] { w.setModel(m); return m; };
    w.header.refresh();
    CHECK_FALSE(box.getToggleState());
    CHECK(box.getButtonText() == "Processing is off (raw mic)");
    m.rawCompare = false;
    w.header.refresh();
    CHECK(box.getToggleState());
    CHECK(raw.size() == 2); // model sync never fires
}

TEST_CASE("MainWindow: opens at 826x720, min 826x560", "[ui][window]")
{
    ContentRig f;
    MainWindow win(f.c, f.r, f.store, f.known, f.scanner, f.dir.getChildFile("plugins.xml"), false);
    CHECK_FALSE(win.isVisible());
    CHECK(win.getContentComponent()->getWidth() == 826);
    CHECK(win.getContentComponent()->getHeight() == 720);
    REQUIRE(win.getConstrainer() != nullptr);
    CHECK(win.getConstrainer()->getMinimumWidth() == 826);
    CHECK(win.getConstrainer()->getMinimumHeight() == 560);
}

TEST_CASE("Content: has a tooltip window, non-opaque so its rounded corners stay clear", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    CHECK_FALSE(w.tooltips.isOpaque());
}
