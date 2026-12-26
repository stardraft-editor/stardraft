// The Dock, Finder and the Settings window on macOS (mac_dock.h). Built without ARC (CMake's default for .mm files).

#import <Cocoa/Cocoa.h>

#include <cmath>
#include <sstream>

#include "mac_app_delegate.h"
#include "mac_dock.h"

namespace {
std::function<std::vector<MacDockItem>()> gDockItems;
std::function<void(const std::string&)> gDockOpen;
bool gBuildRunning = false;

NSString* nsText(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }
std::string utf8(NSString* s) { return s ? std::string([s UTF8String]) : std::string(); }
}  // namespace

// The Dock tile while Build runs: the program's icon with a bar under it, in which a part moves (the build gives no
// percentage).
@interface StarDraftDockProgress : NSView
@property(nonatomic) double phase;  // 0 to 1: where the moving part is
@end

@implementation StarDraftDockProgress
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    const NSRect b = [self bounds];
    [[NSApp applicationIconImage] drawInRect:b];
    const CGFloat h = std::round(b.size.height * 0.11), inset = std::round(b.size.width * 0.12);
    const NSRect track = NSMakeRect(b.origin.x + inset, b.origin.y + std::round(b.size.height * 0.08), b.size.width - 2 * inset, h);
    [[NSColor colorWithCalibratedWhite:0.1 alpha:0.75] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:track xRadius:h / 2 yRadius:h / 2] fill];
    const NSRect in = NSInsetRect(track, 2, 2);
    const CGFloat w = std::round(in.size.width * 0.35);
    const CGFloat x = in.origin.x + (in.size.width - w) * (0.5 - 0.5 * std::cos(self.phase * 2 * M_PI));  // there and back
    [[NSColor controlAccentColor] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x, in.origin.y, w, in.size.height) xRadius:in.size.height / 2 yRadius:in.size.height / 2] fill];
}
@end

@interface StarDraftDockTarget : NSObject
@property(nonatomic, retain) NSTimer* timer;
- (void)openRecent:(id)sender;
- (void)tick:(NSTimer*)timer;
- (void)becameActive:(NSNotification*)n;
@end

@implementation StarDraftDockTarget
- (void)openRecent:(id)sender {
    NSString* path = [sender representedObject];
    if (!path || !gDockOpen) return;
    [NSApp activateIgnoringOtherApps:YES];  // (the user chose it in the Dock: the program comes to the front)
    gDockOpen(utf8(path));
}
- (void)tick:(NSTimer*)timer {
    (void)timer;
    NSDockTile* tile = [NSApp dockTile];
    if (StarDraftDockProgress* v = (StarDraftDockProgress*)[tile contentView]; [v isKindOfClass:[StarDraftDockProgress class]]) {
        v.phase = std::fmod(v.phase + 0.04, 1.0);
        [tile display];
    }
}
- (void)becameActive:(NSNotification*)n {
    (void)n;
    if (!gBuildRunning) [[NSApp dockTile] setBadgeLabel:nil];  // (the user has seen the build's errors)
}
@end

namespace {
StarDraftDockTarget* gTarget = nil;  // (kept for the program's life: a menu item does not keep its target)

StarDraftDockTarget* target() {
    if (!gTarget) gTarget = [[StarDraftDockTarget alloc] init];
    return gTarget;
}

// A file's path in one form (absolute, no symbolic links), to compare the program's recent files with the system's.
NSString* pathKey(NSURL* url) { return [[[url URLByStandardizingPath] URLByResolvingSymlinksInPath] path] ?: @""; }

// The Dock icon's menu: the recent maps, a line, the recent projects (the Dock adds its own items under them). A file
// that is in `systemRecents` (the system's recent documents, which the Dock lists below) is not in it again.
NSMenu* makeDockMenu(const std::vector<MacDockItem>& items, NSArray<NSURL*>* systemRecents) {
    NSMenu* menu = [[[NSMenu alloc] initWithTitle:@""] autorelease];
    [menu setAutoenablesItems:NO];  // (an item's enabled state is the program's: no item while a dialog waits)
    NSMutableSet<NSString*>* listed = [NSMutableSet set];
    for (NSURL* u in systemRecents)
        if ([u isFileURL]) [listed addObject:pathKey(u)];
    bool maps = false;
    for (const MacDockItem& it : items) {
        if ([listed containsObject:pathKey([NSURL fileURLWithPath:nsText(it.path)])]) continue;
        if (it.project && maps && [menu numberOfItems] > 0 && ![[menu itemAtIndex:[menu numberOfItems] - 1] isSeparatorItem])
            [menu addItem:[NSMenuItem separatorItem]];
        maps |= !it.project;
        NSMenuItem* m = [[[NSMenuItem alloc] initWithTitle:nsText(it.title) action:@selector(openRecent:) keyEquivalent:@""] autorelease];
        [m setTarget:target()];
        [m setRepresentedObject:nsText(it.path)];
        [m setToolTip:nsText(it.path)];
        [m setEnabled:it.enabled ? YES : NO];
        [menu addItem:m];
    }
    return menu;
}

// The application delegate's applicationDockMenu: (mac_app_delegate.mm adds it to SDL's delegate).
NSMenu* dockMenu() {
    const std::vector<MacDockItem> items = gDockItems ? gDockItems() : std::vector<MacDockItem>();
    return makeDockMenu(items, [[NSDocumentController sharedDocumentController] recentDocumentURLs]);
}

void showProgress(bool on) {
    NSDockTile* tile = [NSApp dockTile];
    StarDraftDockTarget* t = target();
    if (on) {
        StarDraftDockProgress* v = [[[StarDraftDockProgress alloc] initWithFrame:NSMakeRect(0, 0, [tile size].width, [tile size].height)] autorelease];
        [tile setContentView:v];
        [tile setBadgeLabel:nil];
        if (!t.timer) t.timer = [NSTimer scheduledTimerWithTimeInterval:0.1 target:t selector:@selector(tick:) userInfo:nil repeats:YES];
    } else {
        [t.timer invalidate];
        t.timer = nil;
        [tile setContentView:nil];  // the program's icon again
    }
    [tile display];
}

void endBuild(int errors, bool attention) {
    gBuildRunning = false;
    showProgress(false);
    NSDockTile* tile = [NSApp dockTile];
    [tile setBadgeLabel:errors > 0 ? [NSString stringWithFormat:@"%d", errors] : nil];
    if (attention && ![NSApp isActive]) [NSApp requestUserAttention:NSInformationalRequest];  // one jump
}
}  // namespace

void macDockSetup(std::function<std::vector<MacDockItem>()> items, std::function<void(const std::string& path)> open) {
    @autoreleasepool {
        gDockItems = std::move(items), gDockOpen = std::move(open);
        macDelegateDockMenu(dockMenu);
        static bool observing = false;
        if (!observing) {
            observing = true;
            [[NSNotificationCenter defaultCenter] addObserver:target() selector:@selector(becameActive:) name:NSApplicationDidBecomeActiveNotification object:nil];
        }
    }
}

void macDockBuild(bool running, int errors) {
    @autoreleasepool {
        if (running) {
            gBuildRunning = true;
            showProgress(true);
        } else endBuild(errors, true);
    }
}

void macSettingsWindow(void* nsWindow) {
    @autoreleasepool {
        NSWindow* w = (NSWindow*)nsWindow;
        if (!w) return;
        if (NSWindow* p = [w parentWindow]) [p removeChildWindow:w];  // a window of its own: it does not move with the main window
        [[w standardWindowButton:NSWindowMiniaturizeButton] setEnabled:NO];
    }
}

std::string macDockCheck() {
    std::ostringstream out;
    @autoreleasepool {
        id d = [NSApp delegate];
        out << "dock: delegate " << (d ? utf8(NSStringFromClass([d class])) : std::string("none")) << "; application:openFile: "
            << ([d respondsToSelector:@selector(application:openFile:)] ? "yes" : "no") << "; application:openFiles: "
            << ([d respondsToSelector:@selector(application:openFiles:)] ? "yes" : "no") << "\n";
        const bool menuOk = [d respondsToSelector:@selector(applicationDockMenu:)];
        out << "dock: applicationDockMenu: " << (menuOk ? "yes" : "no");
        if (menuOk) {
            NSMenu* m = [d applicationDockMenu:NSApp];
            out << "; " << [m numberOfItems] << " items:";
            for (NSMenuItem* it in [m itemArray]) out << " " << ([it isSeparatorItem] ? std::string("|") : "\"" + utf8([it title]) + "\"");
        }
        out << "\n";
        // The first map as one of the system's recent documents (the Dock lists it): it is not in the menu again. And
        // the menu while a dialog waits: its items cannot be clicked.
        std::vector<MacDockItem> recent = gDockItems ? gDockItems() : std::vector<MacDockItem>();
        if (!recent.empty()) {
            NSMenu* m = makeDockMenu(recent, @[[NSURL fileURLWithPath:nsText(recent[0].path)]]);
            bool again = false;
            for (NSMenuItem* it in [m itemArray]) again |= utf8((NSString*)[it representedObject]) == recent[0].path;
            out << "dock: \"" << recent[0].title << "\" in the system's recent documents: " << (again ? "in the menu again (WRONG)" : "not in the menu again")
                << "; " << [m numberOfItems] << " items\n";
            for (MacDockItem& it : recent) it.enabled = false;
            m = makeDockMenu(recent, @[]);
            int on = 0, all = 0;
            for (NSMenuItem* it in [m itemArray])
                if (![it isSeparatorItem]) ++all, on += [it isEnabled] ? 1 : 0;
            out << "dock: while a dialog waits: " << on << " of " << all << " items can be clicked" << (on ? " (WRONG)" : "") << "\n";
        }
        // The tile while Build runs, then after a build with 3 errors (no jump), then as it was.
        gBuildRunning = true;
        showProgress(true);
        NSDockTile* tile = [NSApp dockTile];
        out << "dock: build running: tile " << ([[tile contentView] isKindOfClass:[StarDraftDockProgress class]] ? "shows the bar" : "has no bar (WRONG)")
            << ", timer " << (target().timer ? "on" : "off (WRONG)") << "\n";
        endBuild(3, false);
        out << "dock: build ended with 3 errors: badge \"" << utf8([tile badgeLabel]) << "\", tile "
            << ([tile contentView] ? "still has the bar (WRONG)" : "is the icon") << ", timer " << (target().timer ? "on (WRONG)" : "off") << "\n";
        [tile setBadgeLabel:nil];
        [tile display];
    }
    return out.str();
}
