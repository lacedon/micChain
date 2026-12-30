#include "app/Cli.h"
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
    for (auto& c : commands) text << "  micchain " << juce::String(c.usage).paddedRight(' ', 20) << c.what << "\n";
    return { code, text + "\nMicChain must be running, except for help." };
}

juce::String shownName(const juce::String& preset) { return visibleText(preset, 200); }

CliReply selectPreset(MainWindow::Content& content, const juce::String& wanted)
{
    // Looked up, because loadPreset() makes its argument the current name. No name is over 1 KB, and the store takes seconds for a huge one.
    const auto names = content.store.presetNames();
    auto name = wanted.getNumBytesAsUTF8() > 1024 ? juce::String() : content.store.listedName(wanted);
    if (name.isEmpty() && wanted.isNotEmpty()) // typed as `preset` lists it: without the characters that cannot be seen
    {
        juce::StringArray alike;
        for (auto& n : names) if (shownName(n) == wanted) alike.add(n);
        if (alike.size() > 1) return { 1, "More than one preset is shown as " + wanted.quoted() + ". Select it in the window." };
        name = alike[0];
    }
    if (name.isEmpty())
    {
        return { 1, "There is no preset " + visibleText(wanted, 200).quoted() + ". "
                        + (names.isEmpty() ? juce::String("There are no presets yet.") : "The presets are: " + shownList(names, true) + ".") };
    }
    const auto problem = content.loadPreset(name);
    return { problem.isEmpty() ? 0 : 1, problem.replace(name, shownName(name)) };
}

// Request: version, deadline, number of arguments, arguments. The version stays first, so that any app can name a mismatch.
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
bool readText(juce::MemoryInputStream& in, juce::String& text)
{
    if (in.getNumBytesRemaining() < 4) return false;
    const auto size = in.readInt();
    if (size < 0 || size > in.getNumBytesRemaining()) return false;
    const auto* data = static_cast<const char*>(in.getData()) + in.getPosition();
    in.skipNextBytes(size);
    return toText(data, size, text);
}

int print(const CliReply& reply, FILE* out, FILE* err)
{
    const auto text = reply.text + (reply.text.isEmpty() || reply.text.endsWithChar('\n') ? "" : "\n");
    const auto size = text.getNumBytesAsUTF8();
    auto* to = reply.code == 0 ? out : err;
    const bool whole = std::fwrite(text.toRawUTF8(), 1, size, to) == size && std::fflush(to) == 0;
    if (whole || reply.code != 0) return reply.code;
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

CliReply ask(const juce::StringArray& args, const juce::String& portName, double timeoutSeconds)
{
    juce::MemoryBlock data;
    const auto request = commandRequest(args, juce::Time::getMillisecondCounterHiRes() + timeoutSeconds * 1000.0);
    const auto sent = platform::sendCommand(portName, request, data, timeoutSeconds);
    if (sent == platform::Sent::notRunning) return { 3, "MicChain is not running, or it is still starting." };
    if (sent == platform::Sent::noAnswer) return { 3, "MicChain did not answer. If it had already started the command, it may still finish it." };
    juce::MemoryInputStream in(data, false);
    CliReply reply { in.getTotalLength() < 4 ? -1 : in.readInt(), {} };
    if (reply.code < 0 || reply.code > 3 || !toText(static_cast<const char*>(data.getData()) + 4, in.getNumBytesRemaining(), reply.text))
        return { 3, "MicChain sent an answer that this command cannot read. Quit and reopen MicChain." };
    reply.text = printable(reply.text);
    return reply;
}
}

bool isCommand(const juce::String& program, const juce::StringArray& args)
{
    if (program.endsWith("/micchain") || (program.isNotEmpty() && !program.containsChar('/'))) return true;
    const juce::StringArray options { "-h", "--help", "--version" }; // no others: macOS and Xcode start apps with -options
    return !args.isEmpty() && (options.contains(args[0]) || !args[0].startsWithChar('-'));
}

int commandMain(const juce::StringArray& args, FILE* out, FILE* err, const juce::String& portName, double timeoutSeconds)
{
    if (args[0] == "help" || args[0] == "--help" || args[0] == "-h") return print(help(args.size() == 1 ? 0 : 2), out, err);
    if (args[0] == "--version" && args.size() == 1) return print({ 0, "MicChain " + appVersionLabel() }, out, err);
    return print(isKnown(args[0]) ? ask(args, portName, timeoutSeconds) : help(2), out, err);
}

juce::MemoryBlock commandRequest(const juce::StringArray& args, double deadline, const juce::String& version)
{
    juce::MemoryOutputStream out;
    writeText(out, version);
    out.writeDouble(deadline);
    out.writeInt(args.size());
    for (auto& arg : args) writeText(out, arg);
    return out.getMemoryBlock();
}

juce::MemoryBlock answerCommand(const juce::MemoryBlock& request, bool busy, const std::function<CliReply(const juce::StringArray&)>& run)
{
    static bool running = false; // a plugin can run a message loop inside a command, and the next one arrives in there
    const auto check = [&]() -> CliReply
    {
        const CliReply unreadable { 3, "MicChain could not read the request." };
        juce::MemoryInputStream in(request, false);
        juce::String version;
        if (!readText(in, version)) return unreadable;
        if (version != appVersionLabel())
            return { 3, "MicChain " + appVersionLabel() + " is running, but this command is from " + visibleText(version, 100) + ". Quit and reopen MicChain." };
        if (in.getNumBytesRemaining() < 12) return unreadable;
        const auto deadline = in.readDouble();
        const auto count = in.readInt();
        juce::StringArray args;
        for (int i = 0; i < count; ++i)
        {
            juce::String arg;
            if (!readText(in, arg)) return unreadable;
            args.add(arg);
        }
        if (count < 0 || !in.isExhausted()) return unreadable;
        if (!(juce::Time::getMillisecondCounterHiRes() < deadline)) return { 3, "MicChain got the command too late and did not start it." };
        const bool mute = !args.isEmpty() && args[0] == "mute"; // changes no node, and must not wait, like the shortcut
        if ((busy && !mute) || running) return { 1, "MicChain is busy with another command, a change of the chain or the start of the audio. Nothing was changed. Try again." };
        const juce::ScopedValueSetter<bool> now(running, true, false);
        return run(args);
    };
    const auto reply = check();
    juce::MemoryOutputStream out;
    out.writeInt(reply.code);
    out.write(reply.text.toRawUTF8(), reply.text.getNumBytesAsUTF8());
    return out.getMemoryBlock();
}

CliReply runCommand(const juce::StringArray& args, MainWindow::Content& content, const CliHooks& hooks)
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
