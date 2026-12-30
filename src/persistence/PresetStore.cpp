#include "PresetStore.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <filesystem>
namespace micchain
{
namespace
{
std::filesystem::path toPath(const juce::File& f) // char8_t: a plain char path is read in the ANSI code page on Windows
{
    return reinterpret_cast<const char8_t*>(f.getFullPathName().toRawUTF8());
}
bool write(const juce::File& f, const juce::ValueTree& t)
{
    auto xml = t.createXml();
    if (xml == nullptr) return false;
    const auto text = xml->toString();
    return writeWhole(f, text.toRawUTF8(), text.getNumBytesAsUTF8());
}
// False also when we cannot tell, e.g. the folder is not searchable.
bool isMissing(const juce::File& f)
{
    std::error_code ec;
    return std::filesystem::status(toPath(f), ec).type() == std::filesystem::file_type::not_found;
}
bool readWhole(const juce::File& f, juce::MemoryBlock& bytes) { return f.loadFileAsData(bytes) && (juce::int64) bytes.getSize() == f.getSize(); }
// Damage for which PluginNode::setStateTree() would leave the plugin with its default settings.
// A state is empty or "<bytes>.<data>", with a data character for every 6 bits, rounded up.
bool isDamaged(const juce::ValueTree& plugin)
{
    const auto description = plugin["description"].toString();
    const auto xml = juce::parseXML(description);
    if (isCut(description) || xml == nullptr || !juce::PluginDescription().loadFromXml(*xml)) return true;
    const auto state = plugin["state"].toString();
    if (state.isEmpty()) return false;
    const auto size = state.getLargeIntValue();
    const juce::int64 chars = state.fromFirstOccurrenceOf(".", false, false).length();
    // size == chars * 3 / 4 goes first: it keeps a huge or negative size out of the multiplication and of JUCE's decoder.
    return !state.containsChar('.') || size != chars * 3 / 4 || chars != (size * 8 + 5) / 6;
}
juce::ValueTree read(const juce::File& f)
{
    if (isCut(f.loadFileAsString())) return {};
    const auto xml = juce::parseXML(f);
    if (xml == nullptr) return {};
    const auto tree = juce::ValueTree::fromXml(*xml);
    return hasDamagedPlugin(tree) ? juce::ValueTree() : tree;
}
}

bool hasDamagedPlugin(const juce::ValueTree& root)
{
    for (auto node : root.getChildWithName("Chain"))
        if (const auto plugin = node.getChildWithName("Plugin"); plugin.isValid() && isDamaged(plugin)) return true;
    return false;
}

bool isCut(const juce::String& xml) { return xml.lastIndexOfChar('>') < xml.lastIndexOfChar('<'); }

// JUCE's replaceWithText ignores write errors (full disk), hence the size check.
bool writeWhole(const juce::File& f, const void* data, size_t size)
{
    if (!f.getParentDirectory().createDirectory()) return false;
    // Not juce::TemporaryFile: its destructor sleeps between retries when the temp file cannot be deleted.
    const auto tmp = f.getSiblingFile(f.getFileName() + ".tmp"); // not *.xml, so never listed
    std::error_code ec;
    std::filesystem::remove(toPath(tmp), ec); // a crash may have left one, and the stream appends
    if (ec) return false;
    bool flushed = false;
    {
        juce::FileOutputStream out(tmp);
        if (!out.openedOk()) return false;
        out.write(data, size);
        out.flush(); // to disk before the rename
        flushed = out.getStatus().wasOk();
    }
    if (flushed && tmp.getSize() == (juce::int64) size)
    {
        std::filesystem::rename(toPath(tmp), toPath(f), ec); // one attempt: the caller runs on the message thread
        if (!ec) return true;
    }
    std::filesystem::remove(toPath(tmp), ec);
    return false;
}

Written writeInto(const juce::File& f, const void* data, size_t size)
{
    // Asked before the file is emptied. What the old content takes is not counted: a snapshot or a copy of it can keep it.
    if ((juce::int64) size > f.getBytesFreeOnVolume()) return Written::nothing;
    {
        juce::FileOutputStream out(f);
        if (!out.openedOk() || !out.setPosition(0) || out.truncate().failed()) return Written::nothing;
        out.write(data, size);
        out.flush();
        if (out.getStatus().failed()) return Written::part;
    }
    return f.getSize() == (juce::int64) size ? Written::all : Written::part;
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
    // '~': juce::File takes such a child name for a home folder, not for a file in the folder
    const bool usable = safe.isNotEmpty() && !safe.startsWithChar('.') && !safe.startsWithChar('~') && safe.getNumBytesAsUTF8() <= 200;
    return usable ? safe : juce::String();
}
static juce::File presetFile(const PresetStore& s, const juce::String& name)
{
    const auto safe = PresetStore::sanitizeName(name);
    return safe.isEmpty() ? juce::File() : s.presetsDir().getChildFile(safe + ".xml");
}
bool keepCopy(const juce::File& f, juce::File* copy)
{
    if (isMissing(f)) return true; // nothing to keep
    juce::MemoryBlock bytes;
    if (!readWhole(f, bytes)) return false;
    const auto stem = f.getFileNameWithoutExtension() + ".bad-";
    for (auto& old : f.getParentDirectory().findChildFiles(juce::File::findFiles, false, stem + "*.xml"))
        if (old.hasIdenticalContentTo(f)) // one copy per content, however often it is launched
        {
            if (copy != nullptr) *copy = old;
            return true;
        }
    const auto bad = f.getSiblingFile(stem + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".xml").getNonexistentSibling();
    if (!writeWhole(bad, bytes.getData(), bytes.getSize())) return false;
    if (copy != nullptr) *copy = bad;
    return true;
}

bool PresetStore::backupCurrent(juce::File* copy)
{
    backupPending = !keepCopy(currentFile(), copy);
    return !backupPending;
}

bool PresetStore::saveCurrent(const juce::ValueTree& t)
{
    if (unreadAtLaunch || (backupPending && !backupCurrent())) return false;
    return write(currentFile(), t);
}
juce::ValueTree PresetStore::loadCurrent()
{
    juce::MemoryBlock bytes;
    unreadAtLaunch = !isMissing(currentFile()) && !readWhole(currentFile(), bytes);
    return read(currentFile());
}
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
juce::String PresetStore::listedName(const juce::String& n) const
{
    const auto names = presetNames();
    if (names.contains(n)) return n;
    // the volume decides which names are one file (case, accents), so compare files, not names
    if (const auto id = presetFile(*this, n).getFileIdentifier(); id != 0)
        for (auto& name : names)
            if (presetFile(*this, name).getFileIdentifier() == id) return name;
    return {};
}
}
