#include "MicAccess.h"
#import <AVFoundation/AVFoundation.h>

namespace micchain::mac
{
MicAccess micAccess() { return micAccessFromStatus((long) [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio]); }

void requestMicAccess()
{
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL) {}];
}
}
