#include "PluginLoadGuard.h"
#include "persistence/PresetStore.h"
namespace micchain
{
PluginLoadGuard::PluginLoadGuard(const juce::File& dir)
    : loadingFile(dir.getChildFile("plugin-loading.txt")), skippedFile(dir.getChildFile("plugins-skipped.txt")),
      unreportedFile(dir.getChildFile("plugins-unreported.txt")),
      skipped(juce::StringArray::fromLines(skippedFile.loadFileAsString())),
      pending(juce::StringArray::fromLines(unreportedFile.loadFileAsString())), last(loadingFile.loadFileAsString().trim())
{
    skipped.removeEmptyStrings();
    pending.removeEmptyStrings();
    bool noted = true;
    if (last.isNotEmpty())
    {
        skipped.addIfNotAlreadyThere(last);
        pending.addIfNotAlreadyThere(last);
        unsaved = !saveSkipped();
        noted = save(unreportedFile, pending);
    }
    if (!unsaved && noted) loadingFile.deleteFile(); // only once both lists hold it
}

void PluginLoadGuard::reported()
{
    pending.clear();
    unreportedFile.deleteFile();
}

void PluginLoadGuard::allow(const juce::String& typeId)
{
    skipped.removeString(typeId);
    unsaved = !saveSkipped();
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
    if (!running.isEmpty()) mark(running[running.size() - 1]);
    else if (unsaved && skipped.contains(last)) mark(last);
    else loadingFile.deleteFile();
}

// A failed write is ignored: without protection plugins load as they would anyway.
void PluginLoadGuard::mark(const juce::String& typeId) const { writeWhole(loadingFile, typeId.toRawUTF8(), typeId.getNumBytesAsUTF8()); }

bool PluginLoadGuard::saveSkipped() const { return save(skippedFile, skipped); }

bool PluginLoadGuard::save(const juce::File& file, const juce::StringArray& ids)
{
    if (ids.isEmpty()) return file.deleteFile();
    const auto text = ids.joinIntoString("\n");
    return writeWhole(file, text.toRawUTF8(), text.getNumBytesAsUTF8());
}
}
