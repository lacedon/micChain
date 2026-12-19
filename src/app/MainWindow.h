#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "persistence/ChainSerializer.h"
#include "persistence/PresetStore.h"
#include "ui/HeaderBar.h"
#include "ui/Inspector.h"
#include "ui/NodeCanvas.h"
#include "ui/PluginEditorWindow.h"
#include "ui/PluginScanJob.h"

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow(micchain::ChainController&, const micchain::NodeRegistry&, micchain::PresetStore&,
               juce::KnownPluginList&, micchain::PluginScanner&, juce::File pluginsXml);
    void setPresetsEnabled(bool e) { content.header.presetsButton.setEnabled(e); }
    // Keeps Mic/Output tile names and the inspector's mic/output panels in step with the header's model.
    void setModel(const micchain::HeaderBar::Model& m)
    {
        juce::String mic, out;
        for (auto& d : m.devices) { if (d.uid == m.micUid) mic = d.name; if (d.uid == m.sinkUid) out = d.name; }
        content.canvas.setSourceName(mic);
        content.canvas.setSinkName(out);
        content.inspector.setMicModel(m.devices, m.micUid, m.sinkUid);
        content.inspector.setOutputModel(m);
    }
    void setOutputNote(const juce::String& s) { content.inspector.setOutputNote(s); }
    void setSinkHandlers(std::function<void(juce::String)> sink, std::function<void(int)> ch)
    { content.inspector.onSinkChanged = std::move(sink); content.inspector.onSinkChannelChanged = std::move(ch); }
    void setMicChangedHandler(std::function<void(juce::String)> f) { content.inspector.onMicChanged = std::move(f); }
    micchain::HeaderBar& header() { return content.header; }
    bool keyPressed(const juce::KeyPress& k) override { return content.header.handleShortcut(k) || DocumentWindow::keyPressed(k); }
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

private:
    struct Content : juce::Component
    {
        Content(micchain::ChainController& c, const micchain::NodeRegistry& r, micchain::PresetStore& s,
                juce::KnownPluginList& k, micchain::PluginScanner& sc, juce::File xml)
            : controller(c), store(s), canvas(c, r), editors(c), scanJob(k, sc, xml)
        {
            canvas.setKnownPlugins(&k);
            header.scanButton.onClick = [this] { scanJob.start(); };
            scanJob.onStatus = [this](const juce::String& t)
            {
                auto& scan = header.scanButton;
                scan.setButtonText(scanJob.isScanning() ? t : "Scan Plugins");
                scan.setEnabled(!scanJob.isScanning());
                if (!scanJob.isScanning()) scan.setTooltip(t);
            };
            header.presetsButton.onClick = [this] { showMenu(); };
            addAndMakeVisible(header);
            canvasView.setViewedComponent(&canvas, false);
            canvasView.setScrollBarsShown(false, true);
            addAndMakeVisible(canvasView);
            addAndMakeVisible(inspector);
            inspector.setController(&c);
            inspector.setRegistry(&r);
            canvas.onOpen = [this](int id)
            {
                if (id == micchain::NodeCanvas::sourceEntryId) inspector.showMic(header.currentDevices(), header.currentMicUid(), header.currentModel().sinkUid);
                else if (id == micchain::NodeCanvas::sinkEntryId) inspector.showOutput(header.currentModel());
                else if (!editors.open(id)) inspector.showEntry(id);
            };
        }
        void resized() override
        {
            auto b = getLocalBounds();
            header.setBounds(b.removeFromTop(64));
            canvasView.setBounds(b.removeFromTop(150));
            canvas.fitToViewport();
            inspector.setBounds(b);
        }
        void showMenu()
        {
            juce::PopupMenu m;
            const auto names = store.presetNames();
            for (int i = 0; i < names.size(); ++i) m.addItem(i + 1, names[i], true, names[i] == current);
            m.addSeparator();
            m.addItem(1000, "Save as...");
            m.addItem(1001, "Delete current", current.isNotEmpty());
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(header.presetsButton), [safe = juce::Component::SafePointer<Content>(this), names](int r)
            {
                if (safe == nullptr) return;
                auto& c = *safe;
                if (r >= 1 && r <= names.size())
                {
                    juce::StringArray warnings;
                    if (restore(c.controller, c.store.loadPreset(names[r - 1]), warnings)) c.current = names[r - 1];
                }
                else if (r == 1001) c.confirm("Delete preset \"" + c.current + "\"?", [safe] { if (safe != nullptr && safe->store.deletePreset(safe->current)) safe->current.clear(); });
                else if (r == 1000) c.saveAs();
            });
        }
        void confirm(const juce::String& text, std::function<void()> yes)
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
            w->enterModalState(true, juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<Content>(this), w](int r)
            {
                if (r != 1 || safe == nullptr) return;
                const auto name = micchain::PresetStore::sanitizeName(w->getTextEditorContents("name"));
                if (name.isEmpty())
                {
                    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon).withTitle("MicChain")
                                                     .withMessage("Illegal preset name (empty, starts with '.', or too long).").withButton("OK"), nullptr);
                    return;
                }
                auto save = [safe, name] { if (safe != nullptr && safe->store.savePreset(name, toValueTree(safe->controller))) safe->current = name; };
                if (safe->store.presetNames().contains(name, true)) safe->confirm("Overwrite preset \"" + name + "\"?", save);
                else save();
            }), true);
        }
        micchain::HeaderBar header;
        micchain::ChainController& controller;
        micchain::PresetStore& store;
        juce::String current;
        micchain::NodeCanvas canvas;
        juce::Viewport canvasView;
        micchain::Inspector inspector;
        micchain::PluginEditorManager editors;
        micchain::PluginScanJob scanJob;
    } content;
};
