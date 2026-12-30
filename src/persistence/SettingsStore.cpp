#include "persistence/SettingsStore.h"
#include "persistence/PresetStore.h"

namespace micchain
{
namespace
{
using Mode = theme::ThemeMode;
const char* const themeKey = "themeMode";
const char* const autoCheckKey = "autoCheckUpdates";
const char* const mutedKey = "muted";
const char* const muteShortcutKey = "muteShortcut";
const char* const shortcutText[] = { "off", "ctrl-shift-cmd-m", "ctrl-shift-cmd-0", "f13" }; // in MuteShortcut's order

const char* toText(Mode m) { return m == Mode::light ? "light" : m == Mode::dark ? "dark" : "auto"; }

std::unique_ptr<juce::XmlElement> readRoot(const juce::File& f)
{
    const auto text = f.loadFileAsString();
    if (isCut(text)) return nullptr;
    auto xml = juce::parseXML(text);
    return xml != nullptr && xml->hasTagName("settings") ? std::move(xml) : nullptr;
}
}

theme::ThemeMode SettingsStore::themeMode() const
{
    const auto root = readRoot(file());
    const auto text = root != nullptr ? root->getStringAttribute(themeKey) : juce::String();
    return text == "light" ? Mode::light : text == "dark" ? Mode::dark : Mode::automatic;
}

bool SettingsStore::autoCheckUpdates() const
{
    const auto root = readRoot(file());
    return root == nullptr || root->getStringAttribute(autoCheckKey) != "false";
}

bool SettingsStore::setThemeMode(Mode m) { return set(themeKey, toText(m)); }
bool SettingsStore::setAutoCheckUpdates(bool on) { return set(autoCheckKey, on ? "true" : "false"); }

bool SettingsStore::muted() const
{
    const auto root = readRoot(file());
    return root != nullptr && root->getStringAttribute(mutedKey) == "true";
}

MuteShortcut SettingsStore::muteShortcut() const
{
    const auto root = readRoot(file());
    const auto text = root != nullptr ? root->getStringAttribute(muteShortcutKey) : juce::String();
    for (int i = 0; i < juce::numElementsInArray(shortcutText); ++i)
        if (text == shortcutText[i]) return (MuteShortcut) i;
    return MuteShortcut::controlShiftCommandM;
}

bool SettingsStore::setMuted(bool on)
{
    unsavedMute = on;
    return set(mutedKey, on ? "true" : "false");
}
bool SettingsStore::setMuteShortcut(MuteShortcut s) { return set(muteShortcutKey, shortcutText[(int) s]); }

juce::String SettingsStore::problem() const
{
    if (!unsavedMute || *unsavedMute == muted()) return {};
    return *unsavedMute ? "Mute is not being saved: MicChain may start unmuted next time."
                        : "Unmute is not being saved: MicChain may start muted next time.";
}

void SettingsStore::retry()
{
    if (unsavedMute) setMuted(*unsavedMute);
}

juce::String SettingsStore::resetIfUnreadable()
{
    if (!file().existsAsFile() || readRoot(file()) != nullptr) return {};
    juce::File copy;
    if (!keepCopy(file(), &copy) || !set(mutedKey, "false")) // set(): a fresh file, so that a reset is said once
        return "The settings file could not be read, so the settings, including mute, are at their defaults: the microphone is not muted. "
               "The file was not replaced: check the permissions of the file and its folder, then quit and reopen MicChain. File: "
               + file().getFullPathName();
    return "The settings file was damaged, so the settings, including mute, were reset: the microphone is not muted.\n\n"
           "The original file is kept as " + copy.getFullPathName() + ".";
}

bool SettingsStore::set(const juce::String& key, const juce::String& value)
{
    auto root = readRoot(file());
    if (root == nullptr)
    {
        if (!keepCopy(file())) return false; // never replace what could not be kept
        root = std::make_unique<juce::XmlElement>("settings");
    }
    if (unsavedMute) root->setAttribute(mutedKey, *unsavedMute ? "true" : "false");
    root->setAttribute(key, value);
    const auto text = root->toString();
    // not XmlElement::writeTo: writeWhole also notices a full disk
    if (!writeWhole(file(), text.toRawUTF8(), text.getNumBytesAsUTF8())) return false;
    unsavedMute.reset();
    return true;
}
}
