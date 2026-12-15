#include "LoginItem.h"
#import <ServiceManagement/ServiceManagement.h>

namespace micchain::mac
{
bool loginItemEnabled() { return loginStatusIsOn((long) SMAppService.mainAppService.status); }

juce::String setLoginItemEnabled(bool on)
{
    NSError* err = nil;
    const BOOL ok = on ? [SMAppService.mainAppService registerAndReturnError:&err]
                       : [SMAppService.mainAppService unregisterAndReturnError:&err];
    return ok ? juce::String() : juce::String::fromUTF8(err.localizedDescription.UTF8String);
}
}
