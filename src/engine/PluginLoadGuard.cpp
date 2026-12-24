#include "PluginLoadGuard.h"
#include "persistence/PresetStore.h"
namespace micchain
{
namespace
{
// A type id carries the plugin's name, which may hold line breaks; the files are read by line.
juce::String toLine(const juce::String& id) { return id.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A"); }
juce::String fromLine(const juce::String& line) { return line.replace("%0D", "\r").replace("%0A", "\n").replace("%25", "%"); }
}

PluginLoadGuard::PluginLoadGuard(const juce::File& dir)
    : loadingFile(dir.getChildFile("plugin-loading.txt")), skippedFile(dir.getChildFile("plugins-skipped.txt")),
      last(fromLine(loadingFile.loadFileAsString().trim()))
{
    for (const auto& line : juce::StringArray::fromLines(skippedFile.loadFileAsString()))
    {
        const bool isNew = line.startsWithChar('!');
        const auto id = fromLine(line.substring(isNew ? 1 : 0));
        if (id.isEmpty()) continue;
        skipped.add(id);
        if (isNew) pending.add(id);
    }
    if (last.isNotEmpty())
    {
        skipped.addIfNotAlreadyThere(last);
        pending.addIfNotAlreadyThere(last);
        unsaved = !saveSkipped();
    }
    settle();
}

void PluginLoadGuard::reported()
{
    pending.clear();
    saveSkipped(); // if it fails, the next launch just announces them again
}

void PluginLoadGuard::allow(const juce::String& typeId)
{
    skipped.removeString(typeId);
    pending.removeString(typeId);
    unsaved = !saveSkipped();
    if (running.isEmpty()) settle(); // a leftover marker must not skip it again
}

void PluginLoadGuard::begin(const juce::String& typeId)
{
    running.add(typeId);
    mark(typeId);
}

void PluginLoadGuard::end()
{
    running.remove(running.size() - 1);
    if (unsaved) unsaved = !saveSkipped();
    if (running.isEmpty()) settle();
    else mark(running[running.size() - 1]);
}

// No load is running: the marker is needed only while the list on disk lacks the plugin the previous run died in.
void PluginLoadGuard::settle() const
{
    if (unsaved && skipped.contains(last)) mark(last);
    else loadingFile.deleteFile();
}

// A failed write is ignored: without protection plugins load as they would anyway.
void PluginLoadGuard::mark(const juce::String& typeId) const
{
    const auto line = toLine(typeId);
    writeWhole(loadingFile, line.toRawUTF8(), line.getNumBytesAsUTF8());
}

bool PluginLoadGuard::saveSkipped() const
{
    if (skipped.isEmpty()) return skippedFile.deleteFile();
    juce::StringArray lines;
    for (const auto& id : skipped) lines.add((pending.contains(id) ? "!" : "") + toLine(id));
    const auto text = lines.joinIntoString("\n");
    return writeWhole(skippedFile, text.toRawUTF8(), text.getNumBytesAsUTF8());
}
}
