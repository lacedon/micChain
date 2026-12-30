#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "app/AppVersion.h"
#include "persistence/ChainSerializer.h"
#include "persistence/PresetStore.h"
#include "engine/PlaceholderNode.h"
#include "ui/AddChainPanel.h"
#include "ui/HeaderBar.h"
#include "ui/Inspector.h"
#include "ui/NodeCanvas.h"
#include "ui/PluginEditorWindow.h"
#include "ui/PluginScanJob.h"

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow(micchain::ChainController&, const micchain::NodeRegistry&, micchain::PresetStore&,
               juce::KnownPluginList&, micchain::PluginScanner&, juce::File pluginsXml, bool show = true); // show=false: tests
    void setPresetsEnabled(bool e) { content.canvas.setPresetsEnabled(e); }
    // Keeps the sidebar (tiles, processing checkbox, footer) and the inspector's mic/output panels in step with the header's model.
    void setModel(const micchain::HeaderBar::Model& m) { content.setModel(m); }
    void setOutputNote(const juce::String& s) { content.inspector.setOutputNote(s); content.canvas.setOutputNote(s); }
    void setLevelMeters(const micchain::Meter* in, const micchain::Meter* out) { content.canvas.setLevelMeters(in, out); }
    micchain::HeaderBar& header() { return content.header; }
    void setSaveWarning(const juce::String& s) { content.setSaveWarning(s); }
    void setUpdate(const juce::String& label, bool clickable) { content.setUpdate(label, clickable); }
    void onUpdateClicked(std::function<void()> f) { content.onUpdateClicked = std::move(f); }
    void onRetryPlugin(std::function<void(const juce::String&)> f) { content.onRetryPlugin = std::move(f); }
    void reportUnfinishedLoad(const juce::StringArray& plugins) { content.reportUnfinishedLoad(plugins); }
    void showError(const juce::String& message) { content.showError(message); }
    void closePluginWindows() { content.editors.closeAll(); }
    const juce::String& currentPreset() const { return content.current; }
    // From the status item menu: the window may be closed and another app in front, so a message must bring MicChain forward.
    void loadPreset(const juce::String& name)
    {
        const auto problem = content.loadPreset(name);
        if (problem.isEmpty()) return;
        juce::Process::makeForegroundProcess();
        showError(problem);
    }
    void lookAndFeelChanged() override { setBackgroundColour(juce::Colour(micchain::theme::current().surface)); }
    bool keyPressed(const juce::KeyPress& k) override { return content.canvas.handleShortcut(k) || DocumentWindow::keyPressed(k); }
    void closeButtonPressed() override { setVisible(false); juce::Process::setDockIconVisible(false); } // audio keeps running; quit via menu bar / Cmd-Q
    void showWindow()
    {
        juce::Process::setDockIconVisible(true);
        // the activation policy changes asynchronously; activate once it has settled or the window opens behind other apps
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainWindow>(this)]
        {
            if (safe == nullptr) return;
            juce::Process::makeForegroundProcess();
            safe->setVisible(true);
            safe->toFront(true);
            safe->grabKeyboardFocus();
        });
    }

    // Body screens (REDESIGN_PLAN §4). Exactly one is shown; it follows the sidebar selection (NodeCanvas::selectedEntry()).
    enum class Screen { home, input, node, output, addChain };
    static Screen screenFor(micchain::ChainController::EntryId id)
    {
        using C = micchain::NodeCanvas;
        return id == micchain::ChainController::invalidId ? Screen::home : id == C::sourceEntryId ? Screen::input
             : id == C::sinkEntryId ? Screen::output : id == C::addChainEntryId ? Screen::addChain : Screen::node;
    }

    // The window content: sidebar (NodeCanvas) + body screens. Public so tests can build and snapshot it without a window
    // (showEditorWindows=false keeps plugin editor windows off the desktop).
    struct Content : juce::Component
    {
        static constexpr int sidebarW = 320;
        static constexpr int versionStripH = 30; // body bottom strip that holds the version label (y = h - 24)
        Content(micchain::ChainController& c, const micchain::NodeRegistry& r, micchain::PresetStore& s,
                juce::KnownPluginList& k, micchain::PluginScanner& sc, juce::File xml, bool showEditorWindows = true)
            : controller(c), store(s), canvas(c, r), addPanel(r, k), editors(c, showEditorWindows), scanJob(k, sc, xml)
        {
            addPanel.onScan = [this] { scanJob.start(); };
            addPanel.onAdd = [this](const juce::String& typeId) { appendNode(typeId); };
            scanJob.onStatus = [this](const juce::String& t) { addPanel.setScanStatus(scanJob.isScanning(), t); };
            scanJob.onError = [this](const juce::String& e) { showError(e); };
            // body controls end up in the model hub's callbacks (wired by Main.cpp)
            inspector.onMicChanged = [this](juce::String u) { if (header.onMicChanged) header.onMicChanged(u); };
            inspector.onListenModeChanged = [this](micchain::ListenMode m) { if (header.onListenModeChanged) header.onListenModeChanged(m); };
            inspector.onSinkChanged = [this](juce::String u) { if (header.onSinkChanged) header.onSinkChanged(u); };
            inspector.onSinkChannelChanged = [this](int ch) { if (header.onSinkChannelChanged) header.onSinkChannelChanged(ch); };
            inspector.onMonitorChanged = [this](juce::String u) { if (header.onMonitorChanged) header.onMonitorChanged(u); };
            inspector.onMonitorGainChanged = [this](float db) { if (header.onMonitorGainChanged) header.onMonitorGainChanged(db); };
            inspector.onBufferSizeChanged = [this](int n) { if (header.onBufferSizeChanged) header.onBufferSizeChanged(n); };
            canvas.presetsBox.onShowMenu = [this] { showMenu(); };
            canvas.onProcessingChanged = [this](bool on) { if (header.onRawCompareChanged) header.onRawCompareChanged(!on); };
            canvas.onOpen = [this](micchain::ChainController::EntryId id) { showBody(id); };
            addAndMakeVisible(canvas);
            addChildComponent(inspector);
            inspector.setController(&c);
            inspector.setRegistry(&r);
            inspector.onRetry = [this]
            {
                const auto id = canvas.selectedEntry();
                const auto index = controller.indexOf(id);
                if (index < 0) return;
                if (onRetryPlugin) onRetryPlugin(controller.typeId(index));
                controller.reload();
                select(id);
            };
            addChildComponent(addPanel);
            saveWarning.setFont(micchain::theme::font(micchain::theme::fontBody));
            saveWarning.setColour(juce::Label::textColourId, juce::Colour(micchain::theme::danger));
            saveWarning.setBorderSize({}); // lines up with the screen titles
            saveWarning.setMinimumHorizontalScale(1.f);
            addChildComponent(saveWarning);
            muteToggle.setTooltip("Other apps receive silence. Choose a system-wide shortcut in Settings > Mute Shortcut.");
            muteToggle.onClick = [this] { if (header.onMutedChanged) header.onMutedChanged(muteToggle.getToggleState()); };
            showMuted(false);
            addAndMakeVisible(muteToggle);
            version.onClick = [this] { if (onUpdateClicked) onUpdateClicked(); };
            addAndMakeVisible(version); // added last: stays above every body screen
            tooltips.setOpaque(false); // TooltipWindow forces opaque; the LookAndFeel paints radius-4 corners that must stay clear
        }
        // Shows an update beside the version: an "update" link if clickable, else the label (download progress). Empty: version only.
        void setUpdate(const juce::String& label, bool clickable)
        {
            version.set(label, clickable);
            resized();
        }
        std::function<void()> onUpdateClicked;
        // A lasting warning above every body screen (empty: none). Autosave retries by itself, so there is no popup.
        void setSaveWarning(const juce::String& text)
        {
            // never move the screens under a held button (a dragged EQ handle would jump the gain); the next poll applies it
            if (text == saveWarning.getText() || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return;
            saveWarning.setText(text, juce::dontSendNotification);
            saveWarning.setTooltip(text);
            saveWarning.setVisible(text.isNotEmpty());
            resized();
            if (text.isNotEmpty()) juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::medium);
        }
        juce::Label saveWarning;
        std::function<void(const juce::String&)> onRetryPlugin; // lets a skipped plugin load again, before the chain is rebuilt
        // Shown once, at the launch after MicChain died while loading `plugins`. A plugin that was being added has no tile.
        void reportUnfinishedLoad(const juce::StringArray& plugins)
        {
            const bool one = plugins.size() == 1;
            showError(juce::String("MicChain closed while loading the plugin") + (one ? " \"" : "s \"") + plugins.joinIntoString("\", \"")
                      + (one ? "\", so it is" : "\", so they are") + " now skipped. Any saved state is kept.\n\n"
                      "To load a skipped plugin again, select its \"Missing\" tile and click Try again. "
                      "If it has no tile, add it again from + Add Chain first.");
        }
        // Returns at once. Does not bring MicChain to the front: a scan can end while the user works or talks in another app.
        static void showAlert(const juce::String& message)
        {
            // without a callback JUCE runs a nested message loop here until the alert is closed (JUCE_MODAL_LOOPS_PERMITTED)
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "MicChain", message, {}, nullptr,
                                                   juce::ModalCallbackFunction::create([](int) {}));
        }
        std::function<void(const juce::String&)> showError = showAlert;
        void savePreset(const juce::String& name, const juce::ValueTree& chain, int load)
        {
            if (store.savePreset(name, chain)) { if (load == loads) current = store.listedName(name); } // else the window shows another preset by now
            else showError("Could not save the preset \"" + name + "\". Check the free disk space, and that the files are not locked or read-only in "
                           + store.presetsDir().getFullPathName() + ".");
        }

        // Returns what to tell the user; empty if the whole preset was loaded.
        juce::String loadPreset(const juce::String& name)
        {
            const auto tree = store.loadPreset(name);
            juce::StringArray corrected; // not shown: a replaced value was unusable, so nothing is lost
            if (!restore(controller, tree, corrected))
                return "Could not open the preset \"" + name + "\". Its file may be missing, damaged, not readable, or saved by a newer version of "
                       "MicChain. The chain was not changed.\n\nThe presets are in " + store.presetsDir().getFullPathName() + ".";
            current = name;
            ++loads;
            const auto unknown = unknownNodes(controller, tree);
            if (unknown.isEmpty()) return {};
            return "The preset \"" + name + "\" has nodes that this version of MicChain does not know, so they were left out: " + unknown + "."
                   + (controller.size() == 0 ? " The chain is now empty." : "")
                   + "\n\nThe preset itself still has them. If you save over it, they are lost.";
        }

        // Sidebar + the shown body screen follow the model hub's model. Never fires a callback.
        void setModel(const micchain::HeaderBar::Model& m)
        {
            canvas.setModel(m);
            inspector.setInputModel(m);
            inspector.setOutputModel(m);
            showMuted(m.muted);
        }
        void showMuted(bool muted)
        {
            muteToggle.setToggleState(muted, juce::dontSendNotification);
            muteToggle.setButtonText(muted ? "Microphone is muted" : "Mute microphone");
            // black on the danger colour behind it (see paint): danger-coloured text is too faint on either theme's surface
            if (muted) muteToggle.setColour(juce::ToggleButton::textColourId, juce::Colours::black);
            else muteToggle.removeColour(juce::ToggleButton::textColourId);
        }

        // Selects a sidebar item (or invalidId = Home) and shows its body screen.
        void select(micchain::ChainController::EntryId id) { canvas.setSelectedEntry(id); showBody(canvas.selectedEntry()); }
        // Add Chain item click: append before Output, then select the new node and show its screen.
        void appendNode(const juce::String& typeId)
        {
            const auto id = controller.insert(controller.size(), typeId);
            if (id != micchain::ChainController::invalidId) select(id);
        }
        // The body switch. Called for every sidebar selection change, including invalidId when the selected node was removed.
        void showBody(micchain::ChainController::EntryId id)
        {
            screen = screenFor(id);
            inspector.showEntry(micchain::ChainController::invalidId); // forget the bound entry (else it re-binds on changes)
            inspector.setNode(nullptr);
            inspector.setVisible(screen == Screen::input || screen == Screen::output || screen == Screen::node);
            addPanel.setVisible(screen == Screen::addChain);
            switch (screen)
            {
                case Screen::home: break; // watermark, painted below
                case Screen::input: inspector.showInput(header.currentModel()); break;
                case Screen::output: inspector.showOutput(header.currentModel()); break;
                case Screen::node:
                {
                    auto* tile = canvas.tileForEntry(id);
                    const auto name = tile != nullptr ? tile->getDisplayName() : juce::String();
                    if (auto* ph = dynamic_cast<micchain::PlaceholderNode*>(controller.liveNode(id))) inspector.showMissing(name, ph->reason());
                    else if (editors.open(id)) inspector.showPluginMessage(name); // opens or raises the editor window
                    else inspector.showEntry(id);                                // built-in, or a plugin without a GUI
                    break;
                }
                case Screen::addChain: addPanel.refresh(); break;
            }
            repaint();
        }
        Screen screen = Screen::home;

        void paint(juce::Graphics& g) override
        {
            using namespace micchain;
            g.fillAll(juce::Colour(theme::current().surface));
            const auto body = getLocalBounds().withTrimmedLeft(sidebarW).toFloat();
            theme::drawShadow(g, getLocalBounds().withWidth(sidebarW).toFloat(), theme::sidebarEdgeShadow(), 0.f);
            if (muteToggle.getToggleState())
            {
                const auto label = juce::GlyphArrangement::getStringWidth(theme::font(theme::fontBody), muteToggle.getButtonText());
                g.setColour(juce::Colour(theme::danger)); // behind the label, not the box, which starts 4 px left of it
                g.fillRoundedRectangle(muteToggle.getBounds().toFloat().withTrimmedLeft(18.f).withWidth(label + 4.f), theme::radius);
            }
            if (screen == Screen::home)
            {
                g.setColour(juce::Colour(theme::current().watermark));
                g.setFont(theme::font(theme::fontWatermark, true));
                g.drawText("MicChain", body.translated(0.f, 8.f), juce::Justification::centred, false); // design: 8 px below centre
            }
        }
        void resized() override
        {
            auto b = getLocalBounds();
            canvas.setBounds(b.removeFromLeft(sidebarW));
            b.removeFromBottom(versionStripH); // scrolled body content (and scrollbars) end 6 px above the version label
            if (saveWarning.isVisible()) saveWarning.setBounds(b.removeFromTop(60).reduced(12, 6));
            inspector.setBounds(b);
            addPanel.setBounds(b);
            muteToggle.setBounds(sidebarW + 12, getHeight() - 26, 150, 18); // bottom-left of the version strip
            // bottom-right, body's 12 px padding, on the sidebar footer's line (NodeCanvas::layoutFooter: y = h - 24, h 15)
            const int w = (int) std::ceil(juce::GlyphArrangement::getStringWidth(version.font, version.text)) + 1;
            version.setBounds(getWidth() - 12 - w, getHeight() - 24, w, 15);
        }
        // The app version, ink @25% like the Home watermark, 12 Regular like the footer's values. Click-through, except while it
        // offers an update: then an underlined "update" link in ink follows the version.
        struct VersionLabel : juce::Component
        {
            VersionLabel() { setInterceptsMouseClicks(false, false); }
            void set(const juce::String& update, bool clickable)
            {
                link = update.isNotEmpty() && clickable;
                extra = link ? juce::String("update") : update;
                text = micchain::appVersionLabel() + (extra.isNotEmpty() ? " " + extra : juce::String());
                setInterceptsMouseClicks(link, false);
                setMouseCursor(link ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
                repaint();
            }
            void click() { if (link && onClick) onClick(); }
            void mouseUp(const juce::MouseEvent& e) override { if (getLocalBounds().contains(e.getPosition())) click(); }
            void paint(juce::Graphics& g) override
            {
                const auto& p = micchain::theme::current();
                auto area = getLocalBounds().toFloat();
                if (extra.isNotEmpty())
                {
                    const auto f = link ? font.withStyle(juce::Font::underlined) : font;
                    g.setColour(juce::Colour(p.ink));
                    g.setFont(f);
                    g.drawText(extra, area, juce::Justification::centredRight, false);
                    area.removeFromRight(juce::GlyphArrangement::getStringWidth(f, " " + extra));
                }
                g.setColour(juce::Colour(p.watermark));
                g.setFont(font);
                g.drawText(micchain::appVersionLabel(), area, juce::Justification::centredRight, false);
            }
            std::function<void()> onClick;
            juce::String text = micchain::appVersionLabel(); // everything shown: the version, then `extra`
            juce::String extra;
            const juce::Font font = micchain::theme::font(micchain::theme::fontBody);
            bool link = false;
        } version;
        void showMenu()
        {
            juce::PopupMenu m;
            const auto names = store.presetNames();
            for (int i = 0; i < names.size(); ++i) m.addItem(i + 1, names[i], true, names[i] == current);
            m.addSeparator();
            m.addItem(1000, "Save as...");
            m.addItem(1001, "Delete current", current.isNotEmpty());
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(canvas.presetsBox), [safe = juce::Component::SafePointer<Content>(this), names](int r)
            {
                if (safe == nullptr) return;
                auto& c = *safe;
                c.canvas.presetsBox.hidePopup(); // ends the "open" look
                if (r >= 1 && r <= names.size())
                {
                    if (const auto problem = c.loadPreset(names[r - 1]); problem.isNotEmpty()) c.showError(problem);
                }
                else if (r == 1001) c.deleteCurrent();
                else if (r == 1000) c.saveAs();
            });
        }
        void deleteCurrent()
        {
            // the name is fixed here: the status item menu can load another preset while the question is open
            confirm("Delete preset \"" + current + "\"?", [safe = juce::Component::SafePointer<Content>(this), name = current]
            {
                if (safe != nullptr && safe->store.deletePreset(name) && safe->current == name) safe->current.clear();
            });
        }
        std::function<void(const juce::String&, std::function<void()>)> confirm = ask;
        static void ask(const juce::String& text, std::function<void()> yes)
        {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon).withTitle("MicChain")
                                             .withMessage(text).withButton("Yes").withButton("Cancel"),
                                         [yes = std::move(yes)](int r) { if (r == 1) yes(); });
        }
        void saveAs()
        {
            auto* w = new juce::AlertWindow("Save preset", "Preset name:", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor("name", current);
            w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
            w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            w->enterModalState(true, juce::ModalCallbackFunction::create([w, save = prepareSave()](int r)
            {
                if (r == 1) save(w->getTextEditorContents("name"));
            }), true);
        }
        // Call the result with the typed name. The chain is fixed here: the status item menu can load another preset while the user answers.
        std::function<void(const juce::String&)> prepareSave()
        {
            const int load = loads; // before the chain: reading a plugin's state may run a message loop that loads a preset
            return [safe = juce::Component::SafePointer<Content>(this), chain = toValueTree(controller), load](const juce::String& typed)
            {
                if (safe == nullptr) return;
                const auto name = micchain::PresetStore::sanitizeName(typed);
                if (name.isEmpty())
                {
                    safe->showError("Illegal preset name (empty, starts with '.', or too long).");
                    return;
                }
                auto save = [safe, name, chain, load] { if (safe != nullptr) safe->savePreset(name, chain, load); };
                if (const auto old = safe->store.listedName(name); old.isNotEmpty()) safe->confirm("Overwrite preset \"" + old + "\"?", save);
                else save();
            };
        }
        micchain::HeaderBar header;
        micchain::ChainController& controller;
        micchain::PresetStore& store;
        juce::String current;
        int loads = 0; // presets loaded so far
        micchain::NodeCanvas canvas;
        micchain::Inspector inspector;
        juce::ToggleButton muteToggle;
        micchain::AddChainPanel addPanel;
        micchain::PluginEditorManager editors;
        micchain::PluginScanJob scanJob;
        juce::TooltipWindow tooltips { nullptr, 700 }; // desktop tooltip window: without one no setTooltip text ever shows
    };

private:
    Content content;
};
