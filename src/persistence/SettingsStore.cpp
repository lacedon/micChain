#include "persistence/SettingsStore.h"

namespace micchain
{
namespace
{
using Mode = theme::ThemeMode;
const char* const themeKey = "themeMode";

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

bool SettingsStore::setThemeMode(Mode m)
{
    auto root = readRoot(file());
    if (root == nullptr) root = std::make_unique<juce::XmlElement>("settings");
    root->setAttribute(themeKey, toText(m));
    if (!base.createDirectory()) return false;
    return root->writeTo(file());
}
}
