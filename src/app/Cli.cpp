#include "app/Cli.h"
#include <optional>
#include "nodes/ParamUnits.h"
#include "platform/CommandPort.h"

namespace micchain
{
namespace
{
// The first word of `usage` is the command. A new command needs its lines here and an `if` in runCommand().
struct Command { const char *usage, *what; };
constexpr Command commands[] {
    { "preset", "List the presets; * marks the current one" },
    { "preset select NAME", "Select a preset" },
    { "preset export NAME > FILE", "Write a preset to a file" },
    { "preset import [NAME] < FILE", "Save a preset from a file" },
    { "input [NAME|UID|default]", "List or choose the microphone" },
    { "output [NAME|UID]", "List or choose the output" },
    { "node", "List the nodes of the chain" },
    { "node N on|off", "Enable or disable node N" },
    { "node N [SETTING VALUE]", "List or change the settings of node N" },
    { "latency", "Show the latency" },
    { "login [on|off]", "Show or set Launch at Login" },
    { "mute [on|off]", "Show or set mute" },
    { "help", "Show this text" },
};

bool isKnown(const juce::String& word)
{
    return std::any_of(std::begin(commands), std::end(commands),
                       [&](const Command& c) { return word == juce::String(c.usage).upToFirstOccurrenceOf(" ", false, false); });
}

CliReply help(int code)
{
    auto text = "MicChain " + appVersionLabel() + "\n\n";
    for (auto& c : commands) text << "  micchain " << juce::String(c.usage).paddedRight(' ', 29) << c.what << "\n";
    return { code, text + "\nMicChain must be running, except for help." };
}

juce::String shownName(const juce::String& preset) { return visibleText(preset, 200); }
// What was typed, for a message. Cut first: visibleText() reads on over what it leaves out, which can be 2 MB.
juce::String shownArgument(const juce::String& arg) { return visibleText(arg.substring(0, 1000), 200).quoted(); }

// The store takes seconds for a huge name, and no usable one is over 200 bytes.
bool isHuge(const juce::String& name) { return name.getNumBytesAsUTF8() > 1024; }

// The preset as presetNames() has it, else why there is none.
struct Found { juce::String name, problem; };
Found findPreset(const PresetStore& store, const juce::String& wanted)
{
    const auto names = store.presetNames();
    auto name = isHuge(wanted) ? juce::String() : store.listedName(wanted);
    if (name.isEmpty() && wanted.isNotEmpty()) // typed as `preset` lists it: without the characters that cannot be seen
    {
        juce::StringArray alike;
        for (auto& n : names) if (shownName(n) == wanted) alike.add(n);
        if (alike.size() > 1) return { {}, "More than one preset is shown as " + wanted.quoted() + ". Select it in the window." };
        name = alike[0];
    }
    if (name.isEmpty())
    {
        return { {}, "There is no preset " + shownArgument(wanted) + ". "
                         + (names.isEmpty() ? juce::String("There are no presets yet.") : "The presets are: " + shownList(names, true) + ".") };
    }
    return { name, {} };
}

CliReply selectPreset(MainWindow::Content& content, const juce::String& wanted)
{
    const auto [name, missing] = findPreset(content.store, wanted); // loadPreset() makes its argument the current name
    if (name.isEmpty()) return { 1, missing };
    const auto problem = content.loadPreset(name);
    return { problem.isEmpty() ? 0 : 1, problem.replace(name, shownName(name)) };
}

CliReply exportPreset(MainWindow::Content& content, const juce::String& wanted)
{
    const auto [name, missing] = findPreset(content.store, wanted);
    if (name.isEmpty()) return { 1, missing };
    const auto tree = content.store.loadPreset(name);
    if (!tree.hasType("MicChain") || (int) tree["version"] != 1 || !tree.getChildWithName("Chain").isValid())
        return { 1, "Could not open the preset " + shownName(name).quoted() + ". Its file may be missing, damaged, not readable, or saved by a newer version of MicChain." };
    const auto json = presetToJson(name, tree);
    const auto problem = presetFromJson({ json.toRawUTF8(), json.getNumBytesAsUTF8() }).error; // nothing we could not import
    if (problem.isNotEmpty()) return { 1, "Could not export the preset. " + problem };
    return { 0, json };
}

const juce::String importFailed = "Could not import the preset. ";
// Only saves it: the chain and the current preset are not touched. Never replaces a preset.
CliReply importPreset(MainWindow::Content& content, const juce::StringArray& args, const juce::MemoryBlock& input)
{
    auto preset = presetFromJson(input);
    if (preset.error.isNotEmpty()) return { 1, importFailed + preset.error };
    const auto wanted = args.size() == 3 ? args[2] : preset.name;
    if (args.size() == 2 && wanted.isEmpty()) return { 1, importFailed + "It has no name. Give one: micchain preset import NAME" };
    const auto name = isHuge(wanted) ? juce::String() : PresetStore::sanitizeName(wanted);
    if (name.isEmpty()) return { 1, "This preset name cannot be used: it is empty, starts with '.' or '~', or is too long." };
    if (const auto old = content.store.listedName(name); old.isNotEmpty())
        return { 1, "There is already a preset " + shownName(old).quoted() + ", and it was not changed. Give another name: micchain preset import NAME" };
    const auto missing = matchPlugins(preset.tree, content.known).missing;
    if (!content.store.savePreset(name, preset.tree))
        return { 1, "Could not save the preset " + shownName(name).quoted() + ". Check the free disk space, and that the files are not locked or read-only in "
                        + content.store.presetsDir().getFullPathName() + "." };
    return { 0, shownName(name) + (missing.isEmpty() ? juce::String() : "\nNot installed or not scanned: " + shownList(missing, true) + ". Their settings are kept.") };
}

CliReply device(MainWindow::Content& content, bool input, const juce::StringArray& args)
{
    content.header.refresh();
    const auto m = content.header.currentModel();
    juce::ComboBox box; // filled as the window's: the same devices, names, order and choice
    juce::StringArray uids;
    if (input) fillMicPicker(box, uids, m.devices, m.sinkUid, m.micUid, m.defaultInputUid, m.micFollowsDefault);
    else fillDevicePicker(box, uids, sinkCandidates(m.devices, m.micUid), m.bluetoothUids, m.sinkUid);
    juce::StringArray lines, labels, shownUids, matches;
    int chosen = -1;
    for (int i = 0; i < uids.size(); ++i)
    {
        const auto label = visibleText(box.getItemText(i), 500), uid = uids[i].isEmpty() ? juce::String("default") : visibleText(uids[i], 500);
        labels.add(label);
        shownUids.add(uid);
        lines.add((i == box.getSelectedItemIndex() ? "*\t" : "-\t") + label + "\t" + uid);
    }
    if (args.size() == 1) return { 0, lines.joinIntoString("\n") };

    const auto kind = juce::String(input ? "input" : "output"), wanted = visibleText(args[1].substring(0, 1000), 500); // as the lists show it
    chosen = shownUids.indexOf(wanted);
    if (chosen < 0)
    {
        for (int i = 0; i < uids.size(); ++i)
        {
            const bool plain = std::any_of(m.devices.begin(), m.devices.end(), [&](auto& d) { return d.uid == uids[i] && visibleText(d.name, 500) == wanted; });
            if (labels[i] == wanted || plain) { chosen = i; matches.add(shownUids[i]); } // plain: without "(Bluetooth)"
        }
        if (matches.size() > 1) return { 1, "More than one " + kind + " is called " + wanted.quoted() + ". Choose it by its UID: " + shownList(matches, true) + "." };
        if (chosen < 0 && wanted.equalsIgnoreCase("default")) chosen = shownUids.indexOf("default");
        if (chosen < 0)
            return { 1, "There is no " + kind + " " + shownArgument(wanted) + ". "
                            + (labels.isEmpty() ? "There are no " + kind + "s." : "The " + kind + "s are: " + shownList(labels, true) + ".") };
    }
    if (input) content.header.onMicChanged(uids[chosen]);
    else content.header.onSinkChanged(uids[chosen]);
    content.header.refresh();
    const auto status = content.header.currentModel().status;
    const bool ok = status.startsWith("Running") || status.startsWith("Auto:") || status.startsWith("Stopped"); // Off or Auto keeps the mic released
    if (!ok) return { 1, visibleText(status, 1000) + "\nThe choice was kept." };
    return { 0, outputWarnings(content.header.currentModel()).joinIntoString("\n") }; // not cut out of the status: that has more than warnings
}

// The text that the window's slider shows for `value`.
juce::String shownValue(const juce::RangedAudioParameter& p, float value) { return p.getText(p.convertTo0to1(value), 0); }
juce::String allowedValues(const juce::RangedAudioParameter& p)
{
    if (auto* choice = dynamic_cast<const juce::AudioParameterChoice*>(&p)) return choice->choices.joinIntoString(", ");
    if (dynamic_cast<const juce::AudioParameterBool*>(&p) != nullptr) return "on, off";
    const auto& range = p.getNormalisableRange();
    return (shownValue(p, range.start) + " to " + shownValue(p, range.end) + " " + p.getLabel()).trimEnd()
           + (range.interval > 0.f ? ", in steps of " + juce::String(range.interval) : juce::String());
}
juce::String currentValue(const juce::RangedAudioParameter& p)
{
    if (dynamic_cast<const juce::AudioParameterBool*>(&p) != nullptr) return p.getValue() > 0.5f ? "on" : "off";
    return p.getCurrentValueAsText();
}
// In the parameter's own unit; nothing if `text` is not one of allowedValues().
std::optional<float> parsedValue(const juce::RangedAudioParameter& p, const juce::String& text)
{
    if (auto* choice = dynamic_cast<const juce::AudioParameterChoice*>(&p))
    {
        const int i = choice->choices.indexOf(text, true);
        return i < 0 ? std::nullopt : std::optional((float) i);
    }
    if (dynamic_cast<const juce::AudioParameterBool*>(&p) != nullptr)
        return text == "on" ? std::optional(1.f) : text == "off" ? std::optional(0.f) : std::nullopt;
    if (!isNumber(text)) return {}; // also NaN and infinity
    const auto value = text.getFloatValue(); // compared as the range has it: 0.1f is not 0.1
    const auto& range = p.getNormalisableRange();
    return value >= range.start && value <= range.end ? std::optional(value) : std::nullopt;
}

CliReply node(MainWindow::Content& content, const juce::StringArray& args)
{
    auto& chain = content.controller;
    const auto nameOf = [&](int i)
    {
        const auto* tile = content.canvas.tileForEntry(chain.entryId(i));
        return visibleText(tile != nullptr ? tile->getDisplayName() : chain.typeId(i), 200);
    };
    const auto isMissing = [&](int i) { return dynamic_cast<PlaceholderNode*>(chain.liveNode(chain.entryId(i))) != nullptr; };
    if (args.size() == 1)
    {
        juce::StringArray lines;
        for (int i = 0; i < chain.size(); ++i)
            lines.add(juce::String(i + 1) + "\t" + (isMissing(i) ? "missing" : chain.liveNode(chain.entryId(i))->isBypassed() ? "off" : "on") + "\t" + nameOf(i));
        return { 0, lines.joinIntoString("\n") };
    }
    const bool isPosition = args[1].isNotEmpty() && args[1].length() < 6 && args[1].containsOnly("0123456789");
    const int i = isPosition ? args[1].getIntValue() - 1 : -1;
    if (i < 0 || i >= chain.size())
        return { 1, "There is no node " + shownArgument(args[1]) + ". "
                        + (chain.size() == 0 ? juce::String("The chain is empty.") : "The nodes are 1 to " + juce::String(chain.size()) + ".") };
    if (isMissing(i)) return { 1, nameOf(i).quoted() + " could not be loaded. It cannot be enabled, disabled or changed." };
    if (args.size() == 3)
    {
        chain.setBypassed(chain.entryId(i), args[2] == "off");
        return {};
    }
    if (chain.typeId(i).startsWith("plugin:")) return { 1, nameOf(i).quoted() + " is a plugin. Its settings are in its own window." };
    juce::StringArray lines, ids;
    for (auto* any : chain.liveNode(chain.entryId(i))->getParameters())
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(any);
        if (p == nullptr) continue;
        ids.add(p->paramID);
        lines.add(p->paramID + "\t" + currentValue(*p) + "\t" + allowedValues(*p));
        if (args.size() == 2 || args[2] != p->paramID) continue;
        const auto value = parsedValue(*p, args[3]);
        if (!value) return { 1, shownArgument(args[3]) + " is not allowed for " + p->paramID + ". Allowed: " + allowedValues(*p) + "." };
        p->setValueNotifyingHost(p->convertTo0to1(*value)); // as the window's slider: the open settings, the sound and autosave follow
        return {};
    }
    if (args.size() == 2) return { 0, lines.joinIntoString("\n") };
    return { 1, nameOf(i).quoted() + " has no setting " + shownArgument(args[2]) + ". Its settings are: " + ids.joinIntoString(", ") + "." };
}

// Request: version, deadline, number of arguments, arguments, input (its length in bytes, then the bytes). The version stays first, so that any app can name a mismatch.
// Reply: code, then the text up to the end. A text in a request is its length in bytes, then UTF-8.
void writeText(juce::OutputStream& out, const juce::String& text)
{
    const auto size = text.getNumBytesAsUTF8();
    out.writeInt((int) size);
    out.write(text.toRawUTF8(), size);
}
bool toText(const void* data, juce::int64 size, juce::String& text)
{
    const auto* utf8 = static_cast<const char*>(data);
    if (!juce::CharPointer_UTF8::isValidString(utf8, (int) size)) return false;
    text = juce::String::fromUTF8(utf8, (int) size);
    return true;
}
bool readText(juce::MemoryInputStream& in, juce::String& text, juce::int64 maxBytes) // the size first: converting takes time
{
    if (in.getNumBytesRemaining() < 4) return false;
    const auto size = in.readInt();
    if (size < 0 || size > maxBytes || size > in.getNumBytesRemaining()) return false;
    const auto* data = static_cast<const char*>(in.getData()) + in.getPosition();
    in.skipNextBytes(size);
    return toText(data, size, text);
}

bool takesInput(const juce::StringArray& args) { return args[0] == "preset" && args[1] == "import"; }

int print(const CliReply& reply, FILE* out, FILE* err)
{
    const auto text = reply.text + (reply.text.isEmpty() || reply.text.endsWithChar('\n') ? "" : "\n");
    const auto size = text.getNumBytesAsUTF8();
    auto* to = reply.code == 0 ? out : err;
    const bool whole = std::fwrite(text.toRawUTF8(), 1, size, to) == size && std::fflush(to) == 0;
    if (whole || reply.code != 0 || to == err) return reply.code; // to == err: only a warning was lost
    std::fputs("Could not write the whole output.\n", err);
    return 1;
}

// The answer can come from any program that holds the port's name. Keeps its lines and columns.
juce::String printable(const juce::String& text)
{
    auto lines = juce::StringArray::fromLines(text);
    for (auto& line : lines)
    {
        auto columns = juce::StringArray::fromTokens(line, "\t", {});
        for (auto& column : columns) column = visibleText(column, std::numeric_limits<int>::max());
        line = columns.joinIntoString("\t");
    }
    return lines.joinIntoString("\n");
}

const CliReply notRunning { 3, "MicChain is not running, or it is still starting." };

CliReply ask(const juce::StringArray& args, const juce::MemoryBlock& input, const juce::String& portName, double timeoutSeconds)
{
    juce::MemoryBlock data;
    const auto request = commandRequest(args, juce::Time::getMillisecondCounterHiRes() + timeoutSeconds * 1000.0, appVersionLabel(), input);
    const auto sent = platform::sendCommand(portName, request, data, timeoutSeconds);
    if (sent == platform::Sent::notRunning) return notRunning;
    if (sent == platform::Sent::noAnswer) return { 3, "MicChain did not answer. If it had already started the command, it may still finish it." };
    juce::MemoryInputStream in(data, false);
    const CliReply unreadable { 3, "MicChain sent an answer that this command cannot read. Quit and reopen MicChain." };
    CliReply reply { in.getTotalLength() < 4 ? -1 : in.readInt(), {} };
    const auto* text = static_cast<const char*>(data.getData()) + 4;
    if (reply.code < 0 || reply.code > 3 || !toText(text, in.getNumBytesRemaining(), reply.text)) return unreadable;
    if (reply.code == 0 && args[0] == "preset" && args[1] == "export") // for a file: never altered. JSON escapes control characters
        return std::any_of(text, text + in.getNumBytesRemaining(), [](char c) { return c >= 0 && c < 32 && c != '\n' && c != '\r' && c != '\t'; }) ? unreadable : reply;
    reply.text = printable(reply.text);
    return reply;
}

CliReply askToImport(const juce::StringArray& args, FILE* in, const juce::String& portName, double timeoutSeconds)
{
    if (platform::isTerminal(in)) return { 2, "Give the preset file as the input: micchain preset import < FILE" };
    if (!platform::isServed(portName)) return notRunning; // before the reading, which may take long
    juce::MemoryBlock input;
    const auto seconds = 2 * timeoutSeconds;
    const auto read = platform::readInput(in, maxPresetFileBytes, seconds, input);
    if (read == platform::Input::failed) return { 1, "Could not read the input." };
    if (read == platform::Input::late) return { 1, "The input did not end within " + juce::String(seconds) + " seconds. Nothing was imported." };
    if (input.getSize() > maxPresetFileBytes) return { 1, importFailed + presetFromJson(input).error }; // it looks at the size first
    return ask(args, input, portName, timeoutSeconds);
}
}

bool isCommand(const juce::String& program, const juce::StringArray& args)
{
    if (program.endsWith("/micchain") || (program.isNotEmpty() && !program.containsChar('/'))) return true;
    const juce::StringArray options { "-h", "--help", "--version" }; // no others: macOS and Xcode start apps with -options
    return !args.isEmpty() && (options.contains(args[0]) || !args[0].startsWithChar('-'));
}

int commandMain(const juce::StringArray& args, FILE* in, FILE* out, FILE* err, const juce::String& portName, double timeoutSeconds)
{
    if (args[0] == "help" || args[0] == "--help" || args[0] == "-h") return print(help(args.size() == 1 ? 0 : 2), out, err);
    if (args[0] == "--version" && args.size() == 1) return print({ 0, "MicChain " + appVersionLabel() }, out, err);
    if (takesInput(args) && args.size() <= 3) return print(askToImport(args, in, portName, timeoutSeconds), out, err);
    const bool chooses = (args[0] == "input" || args[0] == "output") && args.size() > 1; // it has no result, only warnings
    return print(isKnown(args[0]) ? ask(args, {}, portName, timeoutSeconds) : help(2), chooses ? err : out, err);
}

juce::MemoryBlock commandRequest(const juce::StringArray& args, double deadline, const juce::String& version, const juce::MemoryBlock& input)
{
    juce::MemoryOutputStream out(input.getSize() + 1024);
    writeText(out, version);
    out.writeDouble(deadline);
    out.writeInt(args.size());
    for (auto& arg : args) writeText(out, arg);
    out.writeInt((int) input.getSize());
    out << input;
    return out.getMemoryBlock();
}

juce::MemoryBlock answerCommand(juce::MemoryBlock request, bool busy, const CliRun& run)
{
    static bool running = false; // a plugin can run a message loop inside a command, and the next one arrives in there
    const auto check = [&]() -> CliReply
    {
        const CliReply unreadable { 3, "MicChain could not read the request." };
        juce::MemoryInputStream in(request, false);
        juce::String version;
        if (!readText(in, version, 100)) return unreadable;
        if (version != appVersionLabel())
            return { 3, "MicChain " + appVersionLabel() + " is running, but this command is from " + visibleText(version, 100) + ". Quit and reopen MicChain." };
        if (in.getNumBytesRemaining() < 12) return unreadable;
        const auto deadline = in.readDouble();
        const auto count = in.readInt();
        juce::StringArray args;
        for (int i = 0; i < count; ++i)
        {
            juce::String arg;
            if (!readText(in, arg, (juce::int64) maxArgumentBytes - in.getPosition())) return unreadable;
            args.add(arg);
        }
        if (count < 0 || in.getNumBytesRemaining() < 4) return unreadable;
        if (const auto size = in.readInt(); size != in.getNumBytesRemaining() || (size > 0 && !takesInput(args))) return unreadable;
        if (!(juce::Time::getMillisecondCounterHiRes() < deadline)) return { 3, "MicChain got the command too late and did not start it." };
        const bool mute = !args.isEmpty() && args[0] == "mute"; // changes no node, and must not wait, like the shortcut
        if ((busy && !mute) || running) return { 1, "MicChain is busy with another command, a change of the chain or the start of the audio. Nothing was changed. Try again." };
        const juce::ScopedValueSetter<bool> now(running, true, false);
        request.removeSection(0, (size_t) in.getPosition()); // the input is left, without a second copy of up to 64 MB
        return run(args, request);
    };
    const auto reply = check();
    juce::MemoryOutputStream out(reply.text.getNumBytesAsUTF8() + 4);
    out.writeInt(reply.code);
    out.write(reply.text.toRawUTF8(), reply.text.getNumBytesAsUTF8());
    return out.getMemoryBlock();
}

CliReply runCommand(const juce::StringArray& args, const juce::MemoryBlock& input, MainWindow::Content& content, const CliHooks& hooks)
{
    const auto command = args[0];
    const bool sets = args.size() == 2 && (args[1] == "on" || args[1] == "off"), on = args[1] == "on";
    if (command == "preset" && args.size() == 1)
    {
        juce::StringArray lines;
        const auto current = content.store.listedName(content.current);
        for (auto& name : content.store.presetNames()) lines.add((name == current ? "*\t" : "-\t") + shownName(name));
        return { 0, lines.joinIntoString("\n") };
    }
    if (command == "preset" && args.size() == 3 && args[1] == "select") return selectPreset(content, args[2]);
    if (command == "preset" && args.size() == 3 && args[1] == "export") return exportPreset(content, args[2]);
    if (command == "preset" && args.size() <= 3 && args[1] == "import") return importPreset(content, args, input);
    if ((command == "input" || command == "output") && args.size() <= 2) return device(content, command == "input", args);
    if (command == "node" && (args.size() <= 2 || args.size() == 4 || (args.size() == 3 && (args[2] == "on" || args[2] == "off")))) return node(content, args);
    if (command == "latency" && args.size() == 1)
    {
        content.header.refresh();
        const auto& model = content.header.currentModel();
        if (model.status.startsWith("Running") || model.status.startsWith("Auto: running")) return { 0, formatLatency(model.latency).text };
        return { 1, "There is no latency to show, because the audio is not running: " + visibleText(model.status, 1000) };
    }
    if (command == "login" && (sets || args.size() == 1))
    {
        const auto problem = sets && hooks.loginEnabled() != on ? hooks.setLoginEnabled(on) : juce::String();
        if ((!sets || on) && hooks.loginNeedsApproval())
            return { 1, "MicChain is a login item, but macOS does not start it at login before you allow it in System Settings > General > Login Items." };
        if (problem.isNotEmpty()) return { 1, problem };
        return { 0, sets ? "" : hooks.loginEnabled() ? "on" : "off" };
    }
    if (command == "mute" && (sets || args.size() == 1))
    {
        content.header.refresh();
        const bool muted = content.header.currentModel().muted;
        if (!sets) return { 0, muted ? "on" : "off" };
        if (muted != on) content.header.onMutedChanged(on);
        const auto problem = hooks.muteProblem();
        if (problem.isEmpty()) return {};
        return { 1, (on ? "The microphone is muted now. " : "The microphone is not muted now. ") + problem };
    }
    return help(2);
}
}
