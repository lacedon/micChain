#include "LoginItem.h"
#import <ServiceManagement/ServiceManagement.h>

namespace micchain::mac
{
bool loginItemEnabled() { return loginStatusIsOn((long) SMAppService.mainAppService.status); }
bool loginItemNeedsApproval() { return SMAppService.mainAppService.status == SMAppServiceStatusRequiresApproval; }

juce::String setLoginItemEnabled(bool on)
{
    NSError* err = nil;
    const BOOL ok = on ? [SMAppService.mainAppService registerAndReturnError:&err]
                       : [SMAppService.mainAppService unregisterAndReturnError:&err];
    if (ok) return {};
    return loginErrorText(on, juce::String::fromUTF8(err.domain.UTF8String), (long) err.code,
                          juce::String::fromUTF8(err.localizedDescription.UTF8String));
}
}
