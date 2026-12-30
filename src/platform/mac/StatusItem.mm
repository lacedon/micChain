#include "StatusItem.h"
#import <AppKit/AppKit.h>

namespace TrayId = micchain::TrayId;
using micchain::TrayItem;

@interface MCStatusTarget : NSObject <NSMenuDelegate>
@property (nonatomic, copy) void (^onChoose)(int, NSString*);
@property (nonatomic, copy) NSMenu* (^rebuild)(void);
@end

@implementation MCStatusTarget
- (void)chosen:(NSMenuItem*)sender
{
    NSString* preset = [sender.representedObject isKindOfClass:NSString.class] ? sender.representedObject : @"";
    self.onChoose((int) sender.tag, preset);
}
- (void)menuNeedsUpdate:(NSMenu*)menu
{
    NSMenu* fresh = self.rebuild();
    [menu removeAllItems];
    for (NSMenuItem* i in [fresh.itemArray copy]) { [fresh removeItem:i]; [menu addItem:i]; }
}
@end

static NSString* ns(const juce::String& s) { return [NSString stringWithUTF8String:s.toRawUTF8()]; }

static NSMenu* buildMenu(const std::vector<TrayItem>& model, MCStatusTarget* target)
{
    NSMenu* menu = [[NSMenu alloc] init];
    menu.autoenablesItems = NO; // we set enabled explicitly (status line must stay greyed out)
    for (auto& i : model)
    {
        if (i.id == 0) { [menu addItem:NSMenuItem.separatorItem]; continue; }
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:ns(i.label) action:nil keyEquivalent:@""];
        item.enabled = i.enabled;
        item.state = i.ticked ? NSControlStateValueOn : NSControlStateValueOff;
        item.tag = i.id;
        if (i.id == TrayId::presetBase - 1)
            item.submenu = buildMenu(i.children, target);
        else if (i.id > 0)
        {
            item.target = target;
            item.action = @selector(chosen:);
            if (i.id >= TrayId::presetBase) item.representedObject = ns(i.label);
        }
        [menu addItem:item];
    }
    return menu;
}

// The icon, tooltip and accessibility title for the muted state. Returns the SF Symbol used.
static NSString* showMuted(NSButton* button, bool muted)
{
    NSString* title = muted ? @"MicChain, muted" : @"MicChain";
    NSString* symbol = muted ? @"mic.slash.fill" : @"mic.fill";
    NSImage* image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:title];
    if (image == nil)
        image = [NSImage imageWithSize:NSMakeSize(18, 18) flipped:NO drawingHandler:^BOOL(NSRect) {
            [NSColor.blackColor setFill];
            [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(6, 7, 6, 10) xRadius:3 yRadius:3] fill];
            [[NSBezierPath bezierPathWithRect:NSMakeRect(8, 2, 2, 4)] fill];
            [[NSBezierPath bezierPathWithRect:NSMakeRect(5, 1, 8, 1.5)] fill];
            if (muted)
            {
                [NSColor.blackColor setStroke];
                NSBezierPath* slash = [NSBezierPath bezierPath];
                slash.lineWidth = 2;
                [slash moveToPoint:NSMakePoint(2, 16)];
                [slash lineToPoint:NSMakePoint(16, 2)];
                [slash stroke];
            }
            return YES;
        }];
    [image setTemplate:YES];
    button.image = image;
    button.toolTip = title;
    button.accessibilityTitle = title;
    return symbol;
}

namespace micchain::mac
{
struct StatusItem::Impl
{
    NSStatusItem* item = nil;
    MCStatusTarget* target = nil;
};

StatusItem::StatusItem(std::function<TrayState()> getState, std::function<void(int, juce::String)> onChoice)
    : impl(std::make_unique<Impl>())
{
    impl->target = [[MCStatusTarget alloc] init];
    MCStatusTarget* t = impl->target;
    t.onChoose = ^(int id, NSString* preset) { if (onChoice) onChoice(id, juce::String::fromUTF8(preset.UTF8String)); };
    t.rebuild = ^NSMenu*() { return buildMenu(buildTrayMenuModel(getState ? getState() : TrayState{}), t); };

    impl->item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    showMuted(impl->item.button, false);
    impl->item.autosaveName = @MICCHAIN_BUNDLE_ID;

    NSMenu* menu = [[NSMenu alloc] init];
    menu.delegate = t;
    menu.autoenablesItems = NO;
    impl->item.menu = menu;
}

StatusItem::~StatusItem()
{
    impl->target.onChoose = nil; // break block captures; menu may still hold the target
    impl->target.rebuild = nil;
    [NSStatusBar.systemStatusBar removeStatusItem:impl->item];
}

void StatusItem::setMuted(bool muted) { showMuted(impl->item.button, muted); }

juce::String describeStatusButton(bool muted)
{
    NSButton* button = [NSButton buttonWithTitle:@"" target:nil action:nil];
    NSString* symbol = showMuted(button, muted);
    return juce::String::fromUTF8(symbol.UTF8String) + " | " + juce::String::fromUTF8(button.accessibilityTitle.UTF8String)
           + (button.image.isTemplate ? " | template" : "");
}

juce::StringArray describeTrayMenu(const std::vector<TrayItem>& model)
{
    juce::StringArray out;
    struct Walk
    {
        static void run(NSMenu* m, const juce::String& indent, juce::StringArray& out)
        {
            for (NSMenuItem* i in m.itemArray)
            {
                if (i.separatorItem) { out.add(indent + "-"); continue; }
                auto line = indent + juce::String::fromUTF8(i.title.UTF8String);
                if (i.state == NSControlStateValueOn) line << " [on]";
                if (!i.enabled) line << " [disabled]";
                out.add(line);
                if (i.submenu != nil) run(i.submenu, indent + "  ", out);
            }
        }
    };
    MCStatusTarget* t = [[MCStatusTarget alloc] init];
    Walk::run(buildMenu(model, t), {}, out);
    return out;
}
}
