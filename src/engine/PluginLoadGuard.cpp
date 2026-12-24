#include "PluginLoadGuard.h"
#include "persistence/PresetStore.h"
namespace micchain
{
PluginLoadGuard::PluginLoadGuard(const juce::File& dir)
    : loadingFile(dir.getChildFile("plugin-loading.txt")), skippedFile(dir.getChildFile("plugins-skipped.txt")),
      skipped(juce::StringArray::fromLines(skippedFile.loadFileAsString())), last(loadingFile.loadFileAsString().trim())
{
    skipped.removeEmptyStrings();
    if (last.isNotEmpty())
    {
        skipped.addIfNotAlreadyThere(last);
        unsaved = !saveSkipped();
    }
    if (!unsaved) loadingFile.deleteFile(); // only once the skip list holds it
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

bool PluginLoadGuard::saveSkipped() const
{
    if (skipped.isEmpty()) return skippedFile.deleteFile();
    const auto text = skipped.joinIntoString("\n");
    return writeWhole(skippedFile, text.toRawUTF8(), text.getNumBytesAsUTF8());
}
}
