#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "app/AppVersion.h"
#include "persistence/ChainSerializer.h"
#include "persistence/PresetLink.h"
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
    bool keyPressed(const juce::KeyPress& k) override { return content.handleTab(k) || content.canvas.handleShortcut(k) || DocumentWindow::keyPressed(k); }
    void focusOfChildComponentChanged(FocusChangeType cause) override
    {
        DocumentWindow::focusOfChildComponentChanged(cause);
        if (!hasKeyboardFocus(true)) return;
        if (auto* tile = std::exchange(content.focusLater, {}).getComponent(); tile != nullptr && tile->isSelected())
        {
            content.canvas.focusTile(*tile);
            // JUCE may set the focus once more when the app becomes active, to the control it remembers: make that the tile
            if (auto* peer = getPeer()) { peer->handleFocusLoss(); peer->handleFocusGain(); }
        }
    }
    void closeButtonPressed() override { hideWindow(); juce::Process::setDockIconVisible(false); } // audio keeps running; quit via menu bar / Cmd-Q
    void showWindow()
    {
        juce::Process::setDockIconVisible(true);
        // the activation policy changes asynchronously; activate once it has settled or the window opens behind other apps
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainWindow>(this)]
        {
            if (safe == nullptr) return;
            juce::Process::makeForegroundProcess();
            safe->bringToFront();
        });
    }
    // The window calls of showWindow() and closeButtonPressed(), which tests must not call: they change the Dock icon.
    // A closed window opens with the focus on itself; an open one gives it back to the last control. An open dialog keeps it.
    void bringToFront()
    {
        const bool wasOpen = isVisible();
        setVisible(true);
        const bool dialogOpen = isCurrentlyBlockedByAnotherModalComponent();
        toFront(!dialogOpen); // JUCE keeps the dialog in front of it
        if (!wasOpen && !dialogOpen) grabKeyboardFocus();
    }
    void hideWindow()
    {
        if (hasKeyboardFocus(true))
        {
            grabKeyboardFocus();
            getPeer()->handleFocusLoss(); // or JUCE focuses the last control when the window is opened again
        }
        setVisible(false);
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
            : controller(c), store(s), known(k), canvas(c, r), addPanel(r, k), editors(c, showEditorWindows), scanJob(k, sc, xml)
        {
            addPanel.onScan = [this] { scanJob.start(); };
            addPanel.onAdd = [this](const juce::String& typeId) { appendNode(typeId); };
            scanJob.onStatus = [this](const juce::String& t) { showScanStatus(scanJob.isScanning(), t); };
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
            canvas.onRebuilt = [this] { updateMissing(); };
            addAndMakeVisible(canvas);
            addChildComponent(inspector);
            inspector.setController(&c);
            inspector.setRegistry(&r);
            inspector.onRetry = [this]
            {
                const auto id = canvas.selectedEntry();
                const auto index = controller.indexOf(id);
                if (index < 0) return;
                const bool fromKeyboard = usesKeyboard();
                if (onRetryPlugin) onRetryPlugin(controller.typeId(index));
                {
                    const juce::ScopedValueSetter<bool> now(retrying, true); // showResult() shows the screen; the button must stay until then
                    controller.reload();
                }
                showResult(id, fromKeyboard);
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
            micchain::theme::showKeyboardFocus(muteToggle);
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
            // From a plugin's message loop inside the change: the chain and `current` would end up as different presets.
            if (controller.isChanging())
                return "MicChain is still changing the chain, so the preset \"" + name + "\" was not loaded. Try again when the change is done.";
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
        }

        // Selects a sidebar item (or invalidId = Home) and shows its body screen.
        void select(micchain::ChainController::EntryId id) { canvas.setSelectedEntry(id); showBody(canvas.selectedEntry()); }
        // Add Chain item click: append before Output, then select the new node and show its screen.
        void appendNode(const juce::String& typeId)
        {
            const bool fromKeyboard = usesKeyboard();
            const auto id = controller.insert(controller.size(), typeId);
            if (id != micchain::ChainController::invalidId) showResult(id, fromKeyboard);
        }
        // A click does not focus a body button, so the keyboard is in use. Ask before the chain changes: plugins may move the focus.
        static bool usesKeyboard() { return dynamic_cast<juce::Button*>(getCurrentlyFocusedComponent()) != nullptr; }
        // The list moves when a scan starts and ends. A focused row that is in view stays in view.
        void showScanStatus(bool scanning, const juce::String& text)
        {
            juce::Component::SafePointer<juce::Component> row = micchain::theme::windowFocus(*this);
            auto* view = addPanel.isParentOf(row) ? row->findParentComponentOfClass<juce::Viewport>() : nullptr;
            const bool inView = view != nullptr && view->getLocalBounds().contains(view->getLocalArea(row, row->getLocalBounds()));
            const int y = row != nullptr ? row->getY() : 0;
            addPanel.setScanStatus(scanning, text);
            if (inView && row != nullptr && row->getY() != y) scrollTo(*row); // not on every progress text: the user may be scrolling
        }
        // Selects the node a body button added or reloaded. The button goes away, so from the keyboard its focus moves on to the tile,
        // unless the user moved it out of the body, which select() replaces, while the plugin was loading.
        void showResult(micchain::ChainController::EntryId id, bool fromKeyboard)
        {
            auto* now = micchain::theme::windowFocus(*this);
            if (auto* tile = canvas.tileForEntry(id); tile != nullptr && fromKeyboard && (now == nullptr || addPanel.isParentOf(now) || inspector.isParentOf(now) || tile->isParentOf(now)))
            {
                if (auto* peer = getPeer(); peer != nullptr && peer->isFocused()) canvas.focusTile(*tile); // before select(), in which a plugin's editor window takes the focus
                else focusLater = tile;
            }
            select(id);
        }
        // Set if a dialog or another app has the focus: MainWindow focuses the tile when it gets the focus back.
        juce::Component::SafePointer<micchain::NodeTile> focusLater;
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
                    updateMissing(); // creating the editor may run a message loop in which the chain changed and the plugin failed
                    break;
                }
                case Screen::addChain: addPanel.refresh(); break;
            }
            repaint();
        }
        // The selected plugin may load or fail now. Not showBody(): that opens the plugin's window, which takes the focus.
        void updateMissing()
        {
            const auto id = canvas.selectedEntry();
            auto* tile = canvas.tileForEntry(id);
            const bool shown = inspector.retryButton().getParentComponent() == &inspector;
            if (retrying || tile == nullptr || tile->isMissing() == shown) return;
            if (inspector.retryButton().hasKeyboardFocus(false)) canvas.focusTile(*tile); // the button goes away
            if (auto* ph = dynamic_cast<micchain::PlaceholderNode*>(controller.liveNode(id))) inspector.showMissing(tile->getDisplayName(), ph->reason());
            else inspector.showPluginMessage(tile->getDisplayName());
        }
        bool retrying = false;
        Screen screen = Screen::home;

        void paint(juce::Graphics& g) override
        {
            using namespace micchain;
            g.fillAll(juce::Colour(theme::current().surface));
            const auto body = getLocalBounds().withTrimmedLeft(sidebarW).toFloat();
            theme::drawShadow(g, getLocalBounds().withWidth(sidebarW).toFloat(), theme::sidebarEdgeShadow(), 0.f);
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
            const auto names = store.presetNames();
            presetsMenu(names).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(canvas.presetsBox),
                                             [safe = juce::Component::SafePointer<Content>(this), names](int r)
            {
                if (safe == nullptr) return;
                safe->canvas.presetsBox.hidePopup(); // ends the "open" look
                safe->menuChosen(r, names);
            });
        }
        juce::PopupMenu presetsMenu(const juce::StringArray& names) const
        {
            juce::PopupMenu m;
            for (int i = 0; i < names.size(); ++i) m.addItem(i + 1, names[i], true, names[i] == current);
            m.addSeparator();
            m.addItem(1000, "Save as...");
            m.addItem(1001, "Delete current", current.isNotEmpty());
            m.addSeparator();
            m.addItem(1002, "Import from file...");
            if (linkLoading) m.addItem(1005, "Cancel loading the link");
            else m.addItem(1003, "Import from link...");
            m.addItem(1004, "Export...");
            return m;
        }
        void menuChosen(int r, const juce::StringArray& names)
        {
            if (r >= 1 && r <= names.size())
            {
                if (const auto problem = loadPreset(names[r - 1]); problem.isNotEmpty()) showError(problem);
            }
            else if (r == 1000) saveAs();
            else if (r == 1001) deleteCurrent();
            else if (r == 1002) importFile();
            else if (r == 1003) importLink();
            else if (r == 1004) exportPreset();
            else if (r == 1005) cancelLink();
        }

        // Import and export. An imported preset is only saved: the chain, the current preset and the plugins are not touched.
        void importFile()
        {
            chooseFile(false, {}, [safe = juce::Component::SafePointer<Content>(this)](juce::File file)
            {
                if (safe == nullptr || file == juce::File()) return;
                juce::FileInputStream in(file);
                safe->offerImport(in.openedOk() ? micchain::readPreset(in) : micchain::ImportedPreset { {}, "The file cannot be read.", {} });
            });
        }
        void importLink()
        {
            askText("Import preset", "Direct link to a preset file (https://):", {}, "Load",
                    [safe = juce::Component::SafePointer<Content>(this)](const juce::String& link)
            {
                if (safe == nullptr) return;
                const int request = ++safe->linkRequest;
                safe->linkLoading = true;
                safe->loadLink(link.trim(), [safe, request](micchain::ImportedPreset p)
                {
                    if (safe == nullptr || request != safe->linkRequest) return; // cancelled, or another link since
                    safe->linkLoading = false;
                    safe->offerImport(std::move(p));
                });
            });
        }
        void cancelLink()
        {
            ++linkRequest;
            linkLoading = false;
            presetLink.cancel();
        }
        void offerImport(micchain::ImportedPreset preset)
        {
            if (preset.error.isNotEmpty()) { showError("Could not import the preset. " + preset.error); return; }
            const auto plugins = micchain::matchPlugins(preset.tree, known);
            auto text = plugins.used.isEmpty() ? juce::String("This preset uses no plugins.")
                                               : "This preset uses these plugins: " + micchain::shownList(plugins.used, true) + ".";
            if (!plugins.missing.isEmpty())
                text << "\nNot installed or not scanned: " << micchain::shownList(plugins.missing, true) << ". Their settings are kept.";
            askPresetName(text + "\n\nPreset name:", preset.name, saver(preset.tree, -1)); // -1: never becomes current
        }
        void exportPreset()
        {
            const auto hold = controller.holdGarbage(); // before `current`, as in saveAs()
            const auto name = current.isNotEmpty() && !controller.isChanging() ? current : juce::String("Preset");
            const auto json = micchain::presetToJson(name, toValueTree(controller)); // the chain as it is now
            const juce::MemoryBlock bytes(json.toRawUTF8(), json.getNumBytesAsUTF8());
            if (const auto problem = micchain::presetFromJson(bytes).error; problem.isNotEmpty()) // nothing we could not import
            {
                showError("Could not export the preset. " + problem);
                return;
            }
            chooseFile(true, name + ".json", [safe = juce::Component::SafePointer<Content>(this), bytes](juce::File file)
            {
                if (safe == nullptr || file == juce::File()) return;
                const auto written = micchain::writeInto(file, bytes.getData(), bytes.getSize());
                if (written == micchain::Written::all) return;
                safe->showError("Could not export the preset to " + file.getFullPathName()
                                + (written == micchain::Written::part
                                       ? ". The file is now incomplete: free some disk space and export again."
                                       : ". Check the free disk space, and that the file and its folder are not read-only."));
            });
        }
        // The tests replace these three: they open windows or go to the network.
        std::function<void(bool save, const juce::String& suggestedName, std::function<void(juce::File)>)> chooseFile =
            [this](bool save, const juce::String& suggestedName, std::function<void(juce::File)> done)
        {
            const auto folder = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
            chooser = std::make_unique<juce::FileChooser>(save ? "Export preset" : "Import preset",
                                                          save ? folder.getChildFile(suggestedName) : folder, "*.json");
            using F = juce::FileBrowserComponent;
            chooser->launchAsync(F::canSelectFiles | (save ? F::saveMode | F::warnAboutOverwriting : F::openMode),
                                 [then = std::move(done)](const juce::FileChooser& c) { then(c.getResult()); });
        };
        std::function<void(const juce::String&, std::function<void(micchain::ImportedPreset)>)> loadLink =
            [this](const juce::String& link, std::function<void(micchain::ImportedPreset)> done) { presetLink.load(link, std::move(done)); };
        std::function<void(const juce::String& title, const juce::String& message, const juce::String& initial, const juce::String& button,
                           std::function<void(const juce::String&)>)> askText = showTextDialog;
        static std::unique_ptr<juce::AlertWindow> makeTextDialog(const juce::String& title, const juce::String& message, const juce::String& initial,
                                                                 const juce::String& button)
        {
            struct TextDialog : juce::AlertWindow
            {
                using juce::AlertWindow::AlertWindow;
                void colourChanged() override // a theme change: the field stores the colours of its text and its outline
                {
                    auto* field = getTextEditor("text");
                    if (field == nullptr) return;
                    field->setColour(juce::TextEditor::outlineColourId, findColour(juce::ComboBox::outlineColourId));
                    field->applyColourToAllText(findColour(juce::TextEditor::textColourId), false); // true would store the colour for good
                }
            };
            std::unique_ptr<juce::AlertWindow> w = std::make_unique<TextDialog>(title, message, juce::MessageBoxIconType::NoIcon);
            w->addTextEditor("text", initial);
            // the undo history stores the colour too
            w->getTextEditor("text")->onTextChange = [f = w->getTextEditor("text")] { f->applyColourToAllText(f->findColour(juce::TextEditor::textColourId), false); };
            // for VoiceOver: the message's last line is what the field is for
            w->getTextEditor("text")->setTitle(message.fromLastOccurrenceOf("\n", false, false).trimCharactersAtEnd(":"));
            w->addButton(button, 1, juce::KeyPress(juce::KeyPress::returnKey));
            w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            for (int i = 0; i < w->getNumButtons(); ++i) micchain::theme::showKeyboardFocus(*w->getButton(i));
            return w;
        }
        static void showTextDialog(const juce::String& title, const juce::String& message, const juce::String& initial,
                                   const juce::String& button, std::function<void(const juce::String&)> done)
        {
            auto* w = makeTextDialog(title, message, initial, button).release(); // enterModalState() takes it
            w->enterModalState(true, juce::ModalCallbackFunction::create([w, then = std::move(done)](int r)
            {
                if (r == 1) then(w->getTextEditorContents("text"));
            }), true);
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
            const auto hold = controller.holdGarbage(); // first: closing an old plugin may run a message loop that loads another preset
            // Before prepareSave(), which may do so too. While a preset loads, `current` is still the one before it.
            const auto name = controller.isChanging() ? juce::String() : current;
            askPresetName("Preset name:", name, prepareSave());
        }
        void askPresetName(const juce::String& message, const juce::String& initial, std::function<void(const juce::String&)> save)
        {
            askText("Save preset", message, initial, "Save", std::move(save));
        }
        // Call the result with the typed name. The chain is fixed here: the status item menu can load another preset while the user answers.
        std::function<void(const juce::String&)> prepareSave()
        {
            const int load = loads; // before the chain: reading a plugin's state may run a message loop that loads a preset
            return saver(toValueTree(controller), load);
        }
        // The same for a given tree. It becomes the current preset only while `loads` is still `load`.
        std::function<void(const juce::String&)> saver(juce::ValueTree chain, int load)
        {
            return [safe = juce::Component::SafePointer<Content>(this), chain, load](const juce::String& typed)
            {
                if (safe == nullptr) return;
                const auto name = micchain::PresetStore::sanitizeName(typed);
                if (name.isEmpty())
                {
                    safe->showError("Illegal preset name (empty, starts with '.' or '~', or too long).");
                    return;
                }
                auto save = [safe, name, chain, load] { if (safe != nullptr) safe->savePreset(name, chain, load); };
                if (const auto old = safe->store.listedName(name); old.isNotEmpty()) safe->confirm("Overwrite preset \"" + old + "\"?", save);
                else save();
            };
        }
        // Tab enters the content when nothing in it has the focus (JUCE does not move it from the window itself), passes over the
        // scrolling lists, which show no focus, and scrolls to the control it reaches.
        bool handleTab(const juce::KeyPress& k)
        {
            const auto mods = k.getModifiers();
            if (!k.isKeyCode(juce::KeyPress::tabKey) || mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown()) return false;
            const auto focused = [this]() -> juce::Component*
            {
                auto* c = getCurrentlyFocusedComponent();
                return isParentOf(c) ? c : nullptr;
            };
            const auto move = [&]
            {
                auto* from = focused();
                (from != nullptr ? from : this)->moveKeyboardFocusToSibling(!mods.isShiftDown());
            };
            move();
            // Not setWantsKeyboardFocus(false) on the list: after a click on its scroll bar the arrow keys would not scroll it.
            if (dynamic_cast<juce::Viewport*>(focused()) != nullptr) move();
            if (auto* c = focused()) scrollTo(*c);
            return true;
        }
        // Shows the whole tile or row of a control in a scrolling list, with room for the focus ring.
        static void scrollTo(juce::Component& control)
        {
            auto* view = control.findParentComponentOfClass<juce::Viewport>();
            if (view == nullptr) return;
            auto* row = &control;
            while (row->getParentComponent() != nullptr && row->getParentComponent() != view->getViewedComponent()) row = row->getParentComponent();
            const auto wanted = row->getBounds().expanded(8);
            const auto area = view->getViewArea();
            view->setViewPosition(area.getX(), juce::jmin(wanted.getY(), juce::jmax(area.getY(), wanted.getBottom() - area.getHeight())));
        }
        micchain::HeaderBar header;
        micchain::ChainController& controller;
        micchain::PresetStore& store;
        juce::KnownPluginList& known;
        juce::String current;
        int loads = 0; // presets loaded so far
        micchain::NodeCanvas canvas;
        micchain::Inspector inspector;
        juce::ToggleButton muteToggle;
        micchain::AddChainPanel addPanel;
        micchain::PluginEditorManager editors;
        micchain::PluginScanJob scanJob;
        juce::TooltipWindow tooltips { nullptr, 700 }; // desktop tooltip window: without one no setTooltip text ever shows
        int linkRequest = 0; // links asked for or cancelled so far
        bool linkLoading = false;
        micchain::PresetLink presetLink;
        std::unique_ptr<juce::FileChooser> chooser; // last: its dialog is closed before anything else goes
    };
    Content& body() { return content; } // for the command line, see Cli.h

private:
    Content content;
};
