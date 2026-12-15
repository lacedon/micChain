#pragma once
#include <juce_core/juce_core.h>

namespace micchain::mac
{
// SMAppServiceStatus raw values: 0 notRegistered, 1 enabled, 2 requiresApproval, 3 notFound.
inline bool loginStatusIsOn(long raw) { return raw == 1 || raw == 2; }
bool loginItemEnabled();
juce::String setLoginItemEnabled(bool on); // empty on success, else the error text
}
