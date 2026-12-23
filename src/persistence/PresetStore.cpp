#include "PresetStore.h"
namespace micchain
{
namespace
{
bool write(const juce::File& f, const juce::ValueTree& t)
{
    auto xml = t.createXml();
    if (xml == nullptr || !f.getParentDirectory().createDirectory()) return false;
    juce::TemporaryFile tmp(f, f.getSiblingFile(f.getFileName() + ".tmp")); // not *.xml, so never listed; removed by destructor if not moved
    return tmp.getFile().replaceWithText(xml->toString()) && tmp.overwriteTargetFileWithTemporary();
}
juce::ValueTree read(const juce::File& f)
{
    if (auto xml = juce::parseXML(f)) return juce::ValueTree::fromXml(*xml);
    return {};
}
}

PresetStore::PresetStore(juce::File b) : base(std::move(b)) {}
juce::File PresetStore::defaultBaseDir() { return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Application Support/MicChain"); }
bool PresetStore::migrateLegacyDir(const juce::File& legacy, const juce::File& target)
{
    if (!legacy.isDirectory() || legacy == target) return false;
    if (target.exists() && (!target.isDirectory() || target.getNumberOfChildFiles(juce::File::findFilesAndDirectories) > 0)) return false;
    if (!target.getParentDirectory().createDirectory()) return false;
    if (target.isDirectory()) target.deleteFile(); // empty dir only, so the move can take its place
    if (legacy.moveFileTo(target)) return true;
    // Fallback (e.g. cross-volume): delete legacy only after a verified copy.
    if (legacy.copyDirectoryTo(target)
        && legacy.getNumberOfChildFiles(juce::File::findFiles) == target.getNumberOfChildFiles(juce::File::findFiles)
        && legacy.getNumberOfChildFiles(juce::File::findDirectories) == target.getNumberOfChildFiles(juce::File::findDirectories))
        return legacy.deleteRecursively();
    target.deleteRecursively();
    return false;
}
juce::File PresetStore::currentFile() const { return base.getChildFile("current.xml"); }
juce::File PresetStore::presetsDir() const { return base.getChildFile("presets"); }

juce::String PresetStore::sanitizeName(const juce::String& name)
{
    auto n = name.trim();
    juce::String safe;
    for (auto c : n) safe << (c < 32 || c == 127 || juce::String("/\\:*?\"<>|").containsChar(c) ? (juce::juce_wchar) '_' : c);
    return safe.isEmpty() || safe.startsWithChar('.') || safe.getNumBytesAsUTF8() > 200 ? juce::String() : safe;
}
static juce::File presetFile(const PresetStore& s, const juce::String& name)
{
    const auto safe = PresetStore::sanitizeName(name);
    return safe.isEmpty() ? juce::File() : s.presetsDir().getChildFile(safe + ".xml");
}
bool PresetStore::quarantineCurrent()
{
    const auto bad = base.getChildFile("current.bad-" + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".xml");
    return currentFile().moveFileTo(bad.getNonexistentSibling()); // moveFileTo replaces its target: never an older backup
}

bool PresetStore::saveCurrent(const juce::ValueTree& t) { return write(currentFile(), t); }
juce::ValueTree PresetStore::loadCurrent() { return read(currentFile()); }
bool PresetStore::savePreset(const juce::String& n, const juce::ValueTree& t)
{
    const auto f = presetFile(*this, n);
    return f != juce::File() && write(f, t);
}
juce::ValueTree PresetStore::loadPreset(const juce::String& n)
{
    const auto f = presetFile(*this, n);
    return f != juce::File() ? read(f) : juce::ValueTree();
}
bool PresetStore::deletePreset(const juce::String& n)
{
    const auto f = presetFile(*this, n);
    return f != juce::File() && f.existsAsFile() && f.deleteFile();
}
juce::StringArray PresetStore::presetNames() const
{
    juce::StringArray names;
    for (auto& f : presetsDir().findChildFiles(juce::File::findFiles, false, "*.xml")) names.add(f.getFileNameWithoutExtension());
    names.sort(true);
    return names;
}
}
