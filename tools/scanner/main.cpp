// micchain_scanner --format <AudioUnit|VST3> --id <fileOrIdentifier> --out <file.xml>
// Exit 10 + XML written atomically on success. Not 0: JUCE reports 0 for a process killed by a signal, i.e. a crash.
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdlib>

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; // AU instantiation may need a message loop
    juce::String format, id, out;
    for (int i = 1; i + 1 < argc; i += 2)
    {
        auto k = juce::String::fromUTF8(argv[i]), v = juce::String::fromUTF8(argv[i + 1]);
        if (k == "--format") format = v; else if (k == "--id") id = v; else if (k == "--out") out = v;
    }
    if (format.isEmpty() || id.isEmpty() || out.isEmpty()) return 2;

    juce::OwnedArray<juce::PluginDescription> found;
    if (format == "AudioUnit") juce::AudioUnitPluginFormat().findAllTypesForFile(found, id);
    else if (format == "VST3") juce::VST3PluginFormat().findAllTypesForFile(found, id);
    else return 2;
    if (found.isEmpty()) return 3;

    juce::XmlElement root("PLUGINS");
    for (auto* d : found) root.addChildElement(d->createXml().release());
    {
        juce::TemporaryFile tmp{juce::File(out)};
        if (!root.writeTo(tmp.getFile()) || !tmp.overwriteTargetFileWithTemporary()) return 4;
    }
    // Skip shutdown: a plugin that crashes or hangs in a static destructor must not lose a complete result.
    std::_Exit(10);
}
