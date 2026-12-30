#pragma once
#include <juce_core/juce_core.h>

namespace micchain::mac
{
// SMAppServiceStatus raw values: 0 notRegistered, 1 enabled, 2 requiresApproval, 3 notFound.
inline bool loginStatusIsOn(long raw) { return raw == 1 || raw == 2; }
// Code 1 is "Operation not permitted": an older login item entry can block registration.
inline juce::String loginErrorText(bool on, const juce::String& domain, long code, const juce::String& systemText)
{
    if (on && domain == "SMAppServiceErrorDomain" && code == 1)
        return juce::String::fromUTF8("macOS refused. Open System Settings \u2192 General \u2192 Login Items, "
                                      "remove MicChain from the list if it is there, then try again.");
    return systemText;
}
bool loginItemEnabled();
bool loginItemNeedsApproval(); // enabled, but macOS does not start it before the user allows it in System Settings
juce::String setLoginItemEnabled(bool on); // empty on success, else the error text
}
