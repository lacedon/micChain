#include "BundleOps.h"
#import <Foundation/Foundation.h>

namespace micchain::mac
{
namespace
{
NSURL* urlFor(const juce::File& f) { return [NSURL fileURLWithPath:[NSString stringWithUTF8String:f.getFullPathName().toRawUTF8()]]; }
juce::String text(id value) { return [value isKindOfClass:NSString.class] ? juce::String::fromUTF8([value UTF8String]) : juce::String(); }
}

BundleInfo readBundleInfo(const juce::File& app)
{
    BundleInfo info;
    @autoreleasepool
    {
        // read the files directly: NSBundle caches by path, and the path is reused across updates
        NSDictionary* plist = [NSDictionary dictionaryWithContentsOfURL:urlFor(app.getChildFile("Contents/Info.plist")) error:nil];
        info.bundleId = text(plist[@"CFBundleIdentifier"]);
        info.version = text(plist[@"CFBundleShortVersionString"]);
        const auto exe = app.getChildFile("Contents/MacOS").getChildFile(text(plist[@"CFBundleExecutable"]));
        if (!exe.existsAsFile()) return info;
        NSArray* archs = CFBridgingRelease(CFBundleCopyExecutableArchitecturesForURL((__bridge CFURLRef) urlFor(exe)));
        for (NSNumber* a in archs)
        {
            if (a.intValue == kCFBundleExecutableArchitectureARM64) info.architectures.add("arm64");
            if (a.intValue == kCFBundleExecutableArchitectureX86_64) info.architectures.add("x86_64");
        }
    }
    return info;
}

bool isOnReadOnlyVolume(const juce::File& f)
{
    @autoreleasepool
    {
        NSNumber* readOnly = nil;
        [urlFor(f) getResourceValue:&readOnly forKey:NSURLVolumeIsReadOnlyKey error:nil];
        return readOnly.boolValue;
    }
}

bool launchDetached(const juce::StringArray& argv)
{
    @autoreleasepool
    {
        NSTask* task = [[NSTask alloc] init];
        task.executableURL = [NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[0].toRawUTF8()]];
        NSMutableArray<NSString*>* args = [NSMutableArray array];
        for (int i = 1; i < argv.size(); ++i) [args addObject:[NSString stringWithUTF8String:argv[i].toRawUTF8()]];
        task.arguments = args;
        task.standardInput = NSFileHandle.fileHandleWithNullDevice;
        task.standardOutput = NSFileHandle.fileHandleWithNullDevice;
        task.standardError = NSFileHandle.fileHandleWithNullDevice;
        return [task launchAndReturnError:nil];
    }
}
}
