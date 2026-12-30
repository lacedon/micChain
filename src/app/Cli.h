#pragma once
#include <cstdio>
#include "app/MainWindow.h"
#include "persistence/PresetFile.h"

// `micchain <command>` in a terminal: the app's own executable sends the command to the running app, prints the answer and
// returns an exit code. The commands, their output and the exit codes are documented in README.md.
namespace micchain
{
// Exit codes: 0 done, 1 refused or failed, 2 wrong usage, 3 no answer from a matching app.
struct CliReply { int code = 0; juce::String text; }; // code 0: for standard output, else for standard error
struct CliHooks // what MainWindow::Content does not know
{
    std::function<bool()> loginEnabled;
    std::function<juce::String(bool)> setLoginEnabled; // empty, or the problem
    std::function<bool()> loginNeedsApproval;          // it is a login item, but macOS does not start it yet
    std::function<juce::String()> muteProblem;         // why the mute state is not saved; empty if it is
};

// Whether this call is a command; else the app starts. `program` is argv[0], `args` what follows it. Every call by the link
// that README.md installs or by a name without a path (from a shell) is one; macOS itself starts the app by its full path.
bool isCommand(const juce::String& program, const juce::StringArray& args);
// The command's side: returns the exit code. Uses nothing that needs JUCE or AppKit to be started.
int commandMain(const juce::StringArray& args, FILE* in, FILE* out, FILE* err, const juce::String& portName, double timeoutSeconds = 60);

// The app's side, message thread only. answerCommand() checks the request, which can come from any program of the user, and
// calls `run` only for one that is whole, in time, from this version, not inside another command, and not while `busy` (except mute).
inline constexpr size_t maxArgumentBytes = 2 * 1024 * 1024; // macOS allows 1 MB
inline constexpr size_t maxRequestBytes = maxArgumentBytes + maxPresetFileBytes;
using CliRun = std::function<CliReply(const juce::StringArray& args, const juce::MemoryBlock& input)>;
juce::MemoryBlock answerCommand(juce::MemoryBlock request, bool busy, const CliRun& run);
// Never opens a window or an alert. `input`: what the command read from its standard input, for `preset import`.
CliReply runCommand(const juce::StringArray& args, const juce::MemoryBlock& input, MainWindow::Content&, const CliHooks&);

// `deadline` in Time::getMillisecondCounterHiRes(), which is one clock for all processes.
juce::MemoryBlock commandRequest(const juce::StringArray& args, double deadline, const juce::String& version = appVersionLabel(),
                                 const juce::MemoryBlock& input = {});
}
