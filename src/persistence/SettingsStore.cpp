#include "persistence/SettingsStore.h"

namespace micchain
{
namespace
{
using Mode = theme::ThemeMode;
const char* const themeKey = "themeMode";
const char* const autoCheckKey = "autoCheckUpdates";

const char* toText(Mode m) { return m == Mode::light ? "light" : m == Mode::dark ? "dark" : "auto"; }

std::unique_ptr<juce::XmlElement> readRoot(const juce::File& f)
{
    auto xml = juce::XmlDocument::parse(f);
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

bool SettingsStore::set(const juce::String& key, const juce::String& value)
{
    auto root = readRoot(file());
    if (root == nullptr) root = std::make_unique<juce::XmlElement>("settings");
    root->setAttribute(key, value);
    if (!base.createDirectory()) return false;
    return root->writeTo(file());
}
}
