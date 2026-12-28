/* AsciiDesk for macOS: the windows below the desktop icons, the menu bar icon with its menu, pausing and
 * the main loop. The wallpapers and everything else that does not depend on macOS are in src/common.
 *
 * Usage: AsciiDesk                   shows the last wallpaper chosen
 *        AsciiDesk clock             shows that wallpaper
 *        AsciiDesk --window clock    opens it in a normal window, for testing
 *        --demo                      sample data for the layouts with system data
 */
#import "mac.h"
#import <IOKit/ps/IOPowerSources.h>
#import <IOKit/ps/IOPSKeys.h>
#import <QuartzCore/QuartzCore.h>
#import <ServiceManagement/ServiceManagement.h>
#include <locale.h>
#include <sys/file.h>

#define FRAMES 2                        /* one on screen while the other is drawn */
#define KEEP_DRAWING 2                  /* seconds after being covered, so that switching desktops does not stop it */

/* One per monitor */
@interface Screen : NSObject {
@public
    View view;
    NSWindow *window;
    CALayer *picture;                   /* only the part of the screen that the wallpaper uses */
    int shown;                          /* which of the frames */
    double seen;                        /* last time it was visible */
}
@end
@implementation Screen
- (void)dealloc { viewFree(&view); }
@end

@interface App : NSObject <NSApplicationDelegate, NSMenuDelegate, NSWindowDelegate>
@end

static NSMutableArray<Screen *> *screens;
static NSStatusItem *icon;
static dispatch_source_t timer;
static id<NSObject> awake;              /* while drawing, macOS must not slow down our timer */
static int windowed, paused, locked;

static NSString *text(const wchar_t *w) {
    char t[256];
    return toUtf8(t, sizeof t, w) ? @(t) : @"";
}

static void warn(NSString *message) {
    NSAlert *a = [NSAlert new];
    a.messageText = @"AsciiDesk";
    a.informativeText = message;
    [NSApp activateIgnoringOtherApps:YES];
    [a runModal];
}

/* The chosen wallpaper is remembered in the preferences of the app */
static void saveWallpaper(void) { [NSUserDefaults.standardUserDefaults setObject:@(wallpaper->id) forKey:@"Wallpaper"]; }
static const Wallpaper *savedWallpaper(void) {
    NSString *id = [NSUserDefaults.standardUserDefaults stringForKey:@"Wallpaper"];
    return id ? findWallpaper(id.UTF8String) : NULL;
}

/* ------------------------------- Windows ------------------------------- */

static int prepareScreen(Screen *s) {
    const CGFloat scale = s->window.screen ? s->window.backingScaleFactor : NSScreen.mainScreen.backingScaleFactor;
    const NSSize size = s->window.contentView.bounds.size;
    if (!viewPrepare(&s->view, (int)round(size.width * scale), (int)round(size.height * scale), FRAMES)) return 0;
    const Grid *r = &s->view.r;
    const CGFloat w = r->cols * r->cw, h = r->rows * r->ch;
    CGColorRef background = makeColor(*wallpaper->color);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    s->window.contentView.layer.backgroundColor = background;
    s->picture.contentsScale = scale;
    s->picture.frame = CGRectMake(r->c0 * r->cw / scale, size.height - (r->f0 * r->ch + h) / scale, w / scale, h / scale);  /* layers count from the bottom */
    s->picture.contents = (__bridge id)canvasSurface(&s->view.frames[0].canvas);
    [CATransaction commit];
    CGColorRelease(background);
    s->shown = 0;
    return 1;
}

static void drawScreen(Screen *s, float dt) {
    if (!s->view.state) return;
    viewAdvance(&s->view, dt);
    const Grid *r = &s->view.r;
    if (!memcmp(r->cells, s->view.frames[s->shown].cells, sizeof *r->cells * r->cols * r->rows)) return;  /* already on screen */
    const int next = (s->shown + 1) % FRAMES;
    IOSurfaceRef surface = canvasSurface(&s->view.frames[next].canvas);
    if (IOSurfaceIsInUse(surface)) return;      /* the screen is running late: skip this one */
    IOSurfaceLock(surface, 0, NULL);
    viewPaint(&s->view, next, NULL, NULL);
    IOSurfaceUnlock(surface, 0, NULL);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    s->picture.contents = (__bridge id)surface;
    [CATransaction commit];
    s->shown = next;
}

static Screen *addScreen(NSWindow *w) {
    Screen *s = [Screen new];
    s->window = w;
    s->picture = [CALayer layer];
    s->picture.opaque = YES;
    s->picture.magnificationFilter = kCAFilterNearest;
    w.releasedWhenClosed = NO;
    w.contentView.layer = [CALayer layer];
    w.contentView.wantsLayer = YES;
    w.contentView.layer.masksToBounds = YES;
    [w.contentView.layer addSublayer:s->picture];
    [screens addObject:s];
    return s;
}

/* Above the wallpaper of the system and below the icons, on every Space */
static NSWindow *desktopWindow(NSRect frame) {
    NSWindow *w = [[NSWindow alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    w.level = CGWindowLevelForKey(kCGDesktopWindowLevelKey);
    w.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorStationary |
                           NSWindowCollectionBehaviorIgnoresCycle | NSWindowCollectionBehaviorFullScreenNone;
    w.ignoresMouseEvents = YES;
    w.hasShadow = NO;
    return w;
}

static void freeViews(void) {
    for (Screen *s in screens) viewFree(&s->view);
    forgetGlyphs();
}

/* Keeps the windows that are already in place, so that changing a setting does not flash */
static void showWallpaper(void) {
    freeViews();
    if (!windowed) {
        NSArray<NSScreen *> *monitors = NSScreen.screens;
        const NSUInteger n = MIN(monitors.count, (NSUInteger)(allMonitors ? MAX_VIEWS : 1));
        int same = screens.count == n;
        for (NSUInteger i = 0; same && i < n; i++) same = NSEqualRects(screens[i]->window.frame, monitors[i].frame);
        if (!same) {
            for (Screen *s in screens) [s->window close];
            [screens removeAllObjects];
            for (NSUInteger i = 0; i < n; i++) [addScreen(desktopWindow(monitors[i].frame))->window orderFrontRegardless];
        }
    }
    for (Screen *s in screens) if (!prepareScreen(s)) {
        warn(@"There is not enough memory to draw the wallpaper.");
        [NSApp terminate:nil];
        return;
    }
}

static void reload(void) {
    readSettings();
    showWallpaper();
}

/* -------------------------------- Pausing -------------------------------- */

static int onBattery(void) {
    id info = CFBridgingRelease(IOPSCopyPowerSourcesInfo());
    return info && [(__bridge NSString *)IOPSGetProvidingPowerSourceType((__bridge CFTypeRef)info) isEqual:@kIOPSBatteryPowerValue];
}

static int isCovered(Screen *s) {
    const double now = seconds();
    if (s->window.occlusionState & NSWindowOcclusionStateVisible) s->seen = now;
    return now - s->seen > KEEP_DRAWING;
}

/* Returns whether any monitor needs drawing */
static int isVisible(void) {
    if (paused || locked) return 0;
    if (!windowed && pauseOnBattery && onBattery()) return 0;
    for (Screen *s in screens) if (!isCovered(s)) return 1;
    return 0;
}

/* -------------------------------- Main loop -------------------------------- */

static double nextCheck;

/* Without waiting for the next check */
static void checkNow(void) {
    nextCheck = 0;
    if (timer) dispatch_source_set_timer(timer, DISPATCH_TIME_NOW, DISPATCH_TIME_FOREVER, 0);
}

static void tick(void) {
    static double spentTotal;
    static int visible = 1, measured;
    double now = seconds(), wait;
    if (now >= nextCheck) {
        if (settingsChanged()) reload();  /* saving the .ini is enough */
        visible = isVisible();
        nextCheck = now + 0.5;
    }
    if (paused || locked) visible = 0;
    if (visible && !awake) awake = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep reason:@"Animating the wallpaper"];
    if (!visible && awake) { [NSProcessInfo.processInfo endActivity:awake]; awake = nil; }
    if (!visible) {
        paceReset(now);
        wait = 0.5;                     /* asleep: only checks whether it becomes visible again */
    } else {
        float dt;
        if (paceDue(now, &dt)) {
            for (Screen *s in screens) if (!isCovered(s)) drawScreen(s, dt);
            spentTotal += seconds() - now;
            if (windowed && ++measured >= (int)*wallpaper->fps * 2) {
                screens[0]->window.title = [NSString stringWithFormat:@"%@: %.2f ms per frame", text(wallpaper->name), spentTotal * 1000 / measured];
                spentTotal = measured = 0;
            }
        }
        wait = paceWait(seconds());
    }
    dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(wait > 0 ? wait * NSEC_PER_SEC : 0)), DISPATCH_TIME_FOREVER, 4 * NSEC_PER_MSEC);
}

/* ------------------------------ Menu bar icon and menu ------------------------------ */

static NSImage *donut(void) {
    NSImage *i = [NSImage imageWithSize:NSMakeSize(18, 18) flipped:NO drawingHandler:^BOOL(NSRect r) {
        NSBezierPath *p = [NSBezierPath bezierPathWithOvalInRect:NSInsetRect(r, 2, 2)];
        [p appendBezierPathWithOvalInRect:NSInsetRect(r, 6.5, 6.5)];
        p.windingRule = NSWindingRuleEvenOdd;
        [p fill];
        return YES;
    }];
    i.template = YES;                   /* macOS gives it the color of the menu bar */
    return i;
}

@implementation App

static NSMenuItem *add(NSMenu *m, NSString *title, SEL action, NSInteger tag, int checked) {
    NSMenuItem *i = [m addItemWithTitle:title action:action keyEquivalent:@""];
    i.target = NSApp.delegate;
    i.tag = tag;
    i.state = checked ? NSControlStateValueOn : NSControlStateValueOff;
    return i;
}

- (void)menuNeedsUpdate:(NSMenu *)m {
    [m removeAllItems];
    for (int i = 0; i < N_WALLPAPERS; i++) add(m, text(WALLPAPERS[i]->name), @selector(chooseWallpaper:), i, WALLPAPERS[i] == wallpaper);
    [m addItem:NSMenuItem.separatorItem];
    add(m, paused ? @"Resume" : @"Pause", @selector(pause:), 0, 0);
    NSMenu *languages = [NSMenu new];
    for (int i = 0; languageName(i); i++) add(languages, text(languageName(i)), @selector(chooseLanguage:), i, i == languageChosen());
    add(m, @"Wallpaper language", NULL, 0, 0).submenu = languages;
    add(m, @"Settings...", @selector(openSettings:), 0, 0);
    add(m, @"Sensor diagnostics...", @selector(diagnostics:), 0, 0);
    add(m, @"Open at login", @selector(toggleLogin:), 0, SMAppService.mainAppService.status == SMAppServiceStatusEnabled);
    [m addItem:NSMenuItem.separatorItem];
    [m addItemWithTitle:@"Quit" action:@selector(terminate:) keyEquivalent:@""];
}

- (void)chooseWallpaper:(NSMenuItem *)i {
    freeViews();                        /* before switching: free what the current wallpaper owns */
    wallpaper = WALLPAPERS[i.tag];
    saveWallpaper();
    showWallpaper();
}

- (void)chooseLanguage:(NSMenuItem *)i {
    char id[16];
    if (toUtf8(id, sizeof id, languageId((int)i.tag)) && writeGeneral("language", id)) { settingsChanged(); reload(); }
    else warn(@"The language could not be saved in asciidesk.ini.");
}

- (void)pause:(id)x {
    (void)x;
    paused = !paused;
    icon.button.appearsDisabled = paused;
    icon.button.toolTip = paused ? @"AsciiDesk (paused)" : @"AsciiDesk";
    checkNow();
}

- (void)openSettings:(id)x {
    (void)x;
    settingsCreate();
    NSURL *editor = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:@"com.apple.TextEdit"];
    if (editor) [NSWorkspace.sharedWorkspace openURLs:@[iniURL()] withApplicationAtURL:editor configuration:NSWorkspaceOpenConfiguration.configuration completionHandler:nil];
    else [NSWorkspace.sharedWorkspace openURL:iniURL()];
}

- (void)diagnostics:(id)x { (void)x; runDiagnostics(); }

- (void)toggleLogin:(id)x {
    (void)x;
    SMAppService *me = SMAppService.mainAppService;
    NSError *e = nil;
    if (me.status == SMAppServiceStatusEnabled) [me unregisterAndReturnError:&e];
    else if (![me registerAndReturnError:&e] && me.status == SMAppServiceStatusRequiresApproval) { [SMAppService openSystemSettingsLoginItems]; return; }
    if (e) warn([@"macOS did not accept the change. Move AsciiDesk to the Applications folder and try again.\n\n" stringByAppendingString:e.localizedDescription]);
}

/* -------------------------------- Events -------------------------------- */

- (void)lock:(NSNotification *)n { (void)n; locked = 1; checkNow(); }
- (void)unlock:(NSNotification *)n { (void)n; locked = 0; checkNow(); }
- (void)visibilityChanged:(NSNotification *)n { (void)n; checkNow(); }
- (void)monitorsChanged { showWallpaper(); }

- (void)applicationDidChangeScreenParameters:(NSNotification *)n {
    (void)n;                            /* several in a row while a monitor is being connected */
    if (windowed) return;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(monitorsChanged) object:nil];
    [self performSelector:@selector(monitorsChanged) withObject:nil afterDelay:0.7];
}

- (void)windowDidResize:(NSNotification *)n { (void)n; if (screens.count) prepareScreen(screens[0]); }
- (void)windowDidChangeBackingProperties:(NSNotification *)n { [self windowDidResize:n]; }
- (void)windowWillClose:(NSNotification *)n { (void)n; [NSApp terminate:nil]; }

- (void)applicationDidFinishLaunching:(NSNotification *)n {
    (void)n;
    screens = [NSMutableArray new];
    if (windowed) {
        NSMenu *bar = [NSMenu new], *app = [NSMenu new];
        [app addItemWithTitle:@"Quit AsciiDesk" action:@selector(terminate:) keyEquivalent:@"q"];
        [bar addItem:[NSMenuItem new]];
        bar.itemArray[0].submenu = app;
        NSApp.mainMenu = bar;
        NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1100, 700)
                                                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                                    backing:NSBackingStoreBuffered defer:NO];
        w.title = @"AsciiDesk";
        addScreen(w);
        [w center];
        [w makeKeyAndOrderFront:nil];
        showWallpaper();
        w.delegate = self;
        [NSApp activateIgnoringOtherApps:YES];
    } else {
        icon = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
        icon.button.image = donut();
        icon.button.toolTip = @"AsciiDesk";
        icon.menu = [NSMenu new];
        icon.menu.delegate = self;
        NSDistributedNotificationCenter *all = NSDistributedNotificationCenter.defaultCenter;
        [all addObserver:self selector:@selector(lock:) name:@"com.apple.screenIsLocked" object:nil];
        [all addObserver:self selector:@selector(unlock:) name:@"com.apple.screenIsUnlocked" object:nil];
        showWallpaper();
    }
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(visibilityChanged:) name:NSWindowDidChangeOcclusionStateNotification object:nil];
    paceReset(seconds());
    timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(timer, ^{ tick(); });
    dispatch_source_set_timer(timer, DISPATCH_TIME_NOW, DISPATCH_TIME_FOREVER, 0);
    dispatch_resume(timer);
}
@end

/* Otherwise there would be two wallpapers, one on top of the other */
static int alreadyRunning(void) {
    NSString *r = [NSTemporaryDirectory() stringByAppendingPathComponent:windowed ? @"asciidesk-window.lock" : @"asciidesk-wallpaper.lock"];
    const int f = open(r.fileSystemRepresentation, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    return f >= 0 && flock(f, LOCK_EX | LOCK_NB);       /* it stays open, and locked, until the program ends */
}

int main(int argc, char **argv) {
    @autoreleasepool {
        setlocale(LC_CTYPE, "en_US.UTF-8");     /* otherwise swprintf fails with letters like Œ */
        const Wallpaper *chosen = NULL;
        for (int i = 1; i < argc; i++) {
            if (!strcmp(argv[i], "--window")) windowed = 1;
            else if (!strcmp(argv[i], "--demo")) demo = 1;
            else if (findWallpaper(argv[i])) chosen = findWallpaper(argv[i]);
        }
        [NSApplication sharedApplication];
        NSApp.activationPolicy = windowed ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyAccessory;
        if (alreadyRunning()) {
            warn(@"AsciiDesk is already running: look for its icon in the menu bar.");
            return 0;
        }
        settingsChanged();
        readSettings();
        wallpaper = chosen ? chosen : savedWallpaper();
        if (!wallpaper) wallpaper = WALLPAPERS[0];
        if (!windowed) saveWallpaper();
        App *app = [App new];
        NSApp.delegate = app;
        [NSApp run];
    }
    return 0;
}
