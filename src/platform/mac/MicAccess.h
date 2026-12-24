#pragma once

// The macOS microphone permission. Plain C++: only MicAccess.mm talks to the system.
namespace micchain::mac
{
enum class MicAccess { notDetermined, restricted, denied, authorized };
// AVAuthorizationStatus raw values 0..3; an unknown one counts as allowed, so MicChain never blocks itself by mistake.
inline MicAccess micAccessFromStatus(long raw) { return raw >= 0 && raw < 3 ? (MicAccess) raw : MicAccess::authorized; }
MicAccess micAccess();    // never prompts; 13-17 ms per call
void requestMicAccess();  // shows the system prompt; poll micAccess() for the answer
}
