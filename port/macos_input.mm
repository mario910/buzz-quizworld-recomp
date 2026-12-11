#import <AppKit/AppKit.h>
#include <SDL.h>

#include "buzzer_input.h"
#include "buzzer_sdl.h"
#include "pc_runtime.h"
#include "../ps3recomp/libs/system/cellSysutil.h"

namespace {
int sdl_key(unichar key) {
    if (key >= NSF1FunctionKey && key <= NSF12FunctionKey)
        return SDLK_F1 + key - NSF1FunctionKey;
    if (key >= NSF13FunctionKey && key <= NSF24FunctionKey)
        return SDLK_F13 + key - NSF13FunctionKey;
    switch (key) {
    case NSLeftArrowFunctionKey: return SDLK_LEFT;
    case NSUpArrowFunctionKey: return SDLK_UP;
    case NSRightArrowFunctionKey: return SDLK_RIGHT;
    case NSDownArrowFunctionKey: return SDLK_DOWN;
    case NSHomeFunctionKey: return SDLK_HOME;
    case NSEndFunctionKey: return SDLK_END;
    case NSPageUpFunctionKey: return SDLK_PAGEUP;
    case NSPageDownFunctionKey: return SDLK_PAGEDOWN;
    case NSInsertFunctionKey: return SDLK_INSERT;
    case NSDeleteFunctionKey: return SDLK_DELETE;
    case NSDeleteCharacter: return SDLK_BACKSPACE;
    case NSEnterCharacter: return SDLK_RETURN;
    default: return key;
    }
}
}

@interface BuzzMacSettings : NSObject <NSWindowDelegate>
@property(nonatomic, readonly) BOOL visible;
- (instancetype)initWithGameWindow:(NSWindow*)window;
- (void)open:(id)sender;
- (void)cancel:(id)sender;
@end

@implementation BuzzMacSettings {
    NSWindow* gameWindow;
    NSPanel* panel;
    NSSlider* volume;
    NSPopUpButton* frameLimit;
    NSButton* fullscreen;
    NSButton* phoneHost;
    NSTextField* errorLabel;
}

- (instancetype)initWithGameWindow:(NSWindow*)window {
    if ((self = [super init])) gameWindow = window;
    return self;
}

- (BOOL)visible {
    return panel.isVisible;
}

- (void)buildPanel {
    panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 420, 238)
                                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                        backing:NSBackingStoreBuffered defer:NO];
    panel.title = @"Game Settings";
    panel.delegate = self;
    panel.releasedWhenClosed = NO;

    volume = [NSSlider sliderWithValue:100 minValue:0 maxValue:100 target:nil action:nil];
    [volume setAccessibilityLabel:@"Volume"];
    frameLimit = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [frameLimit addItemsWithTitles:@[@"30 FPS", @"60 FPS", @"Unlimited"]];
    [frameLimit setAccessibilityLabel:@"Frame rate limit"];
    fullscreen = [NSButton checkboxWithTitle:@"Full Screen" target:nil action:nil];
    phoneHost = [NSButton checkboxWithTitle:@"Host Phone Buzzers" target:nil action:nil];

    errorLabel = [NSTextField wrappingLabelWithString:@""];
    errorLabel.textColor = NSColor.systemRedColor;
    errorLabel.hidden = YES;

    NSButton* cancel = [NSButton buttonWithTitle:@"Cancel" target:self action:@selector(cancel:)];
    NSButton* save = [NSButton buttonWithTitle:@"Save Settings" target:self action:@selector(save:)];
    save.keyEquivalent = @"\r";
    NSStackView* buttons = [NSStackView stackViewWithViews:@[cancel, save]];
    NSStackView* frames = [NSStackView stackViewWithViews:@[
        [NSTextField labelWithString:@"Frame rate limit"], frameLimit]];
    NSStackView* volumes = [NSStackView stackViewWithViews:@[
        [NSTextField labelWithString:@"Volume"], volume]];
    [volume.widthAnchor constraintEqualToConstant:192].active = YES;
    NSStackView* stack = [NSStackView stackViewWithViews:@[
        volumes, frames, fullscreen, phoneHost, errorLabel, buttons]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 12;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    NSView* content = panel.contentView;
    [content addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:24],
        [stack.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-24],
        [stack.topAnchor constraintEqualToAnchor:content.topAnchor constant:20]]];
}

- (void)open:(id)sender {
    (void)sender;
    NSWindow* parent = gameWindow;
    if (!parent || panel.isVisible) return;
    if (!panel) [self buildPanel];

    const auto prefs = buzz_pc_requested_preferences();
    volume.integerValue = prefs.volume_percent;
    for (NSInteger i = 0; i < frameLimit.numberOfItems; ++i) {
        if (prefs.fps_limit == buzz_pc::frame_limit_presets[i]) [frameLimit selectItemAtIndex:i];
    }
    fullscreen.state = prefs.fullscreen ? NSControlStateValueOn : NSControlStateValueOff;
    phoneHost.state = prefs.phone_buzzers ? NSControlStateValueOn : NSControlStateValueOff;
    errorLabel.hidden = YES;

    const NSRect frame = parent.frame;
    const NSRect dialog = panel.frame;
    [panel setFrameOrigin:NSMakePoint(NSMidX(frame) - NSWidth(dialog) / 2,
                                     NSMidY(frame) - NSHeight(dialog) / 2)];
    buzz_input_capture(true);
    cellSysutilBroadcastEvent(CELL_SYSUTIL_SYSTEM_MENU_OPEN, 0);
    cellSysutilBroadcastEvent(CELL_SYSUTIL_DRAWING_BEGIN, 0);
    [parent addChildWindow:panel ordered:NSWindowAbove];
    [panel makeKeyAndOrderFront:nil];
    fprintf(stderr, "[pc-menu] macOS settings opened\n");
}

- (void)cancel:(id)sender {
    (void)sender;
    if (!panel.isVisible) return;
    [gameWindow removeChildWindow:panel];
    [panel orderOut:nil];
    [gameWindow makeKeyWindow];
    cellSysutilBroadcastEvent(CELL_SYSUTIL_DRAWING_END, 0);
    cellSysutilBroadcastEvent(CELL_SYSUTIL_SYSTEM_MENU_CLOSE, 0);
    buzz_input_capture(false);
    fprintf(stderr, "[pc-menu] macOS settings closed\n");
}

- (void)save:(id)sender {
    const auto index = frameLimit.indexOfSelectedItem;
    auto prefs = buzz_pc_requested_preferences();
    if (index >= 0) prefs.fps_limit = buzz_pc::frame_limit_presets[index];
    prefs.volume_percent = unsigned(volume.integerValue);
    prefs.fullscreen = fullscreen.state == NSControlStateValueOn;
    prefs.phone_buzzers = phoneHost.state == NSControlStateValueOn;
    const auto result = buzz_pc_apply_preferences(prefs, true);
    if (!result.accepted) {
        errorLabel.stringValue = [NSString stringWithUTF8String:result.error.c_str()];
        errorLabel.hidden = NO;
        return;
    }
    [self cancel:sender];
}

- (BOOL)windowShouldClose:(id)sender {
    [self cancel:sender];
    return NO;
}
@end

@interface BuzzMacMenu : NSObject <NSMenuDelegate>
- (void)toggleFullscreen:(id)sender;
- (void)togglePhoneHost:(id)sender;
- (void)copyPhoneAddress:(NSMenuItem*)sender;
- (void)closeGame:(id)sender;
@end

@implementation BuzzMacMenu
- (void)showError:(const std::string&)error {
    NSAlert* alert = [NSAlert new];
    alert.messageText = @"Buzz Settings";
    alert.informativeText = [NSString stringWithUTF8String:error.c_str()];
    [alert beginSheetModalForWindow:NSApp.mainWindow completionHandler:nil];
}

- (void)toggleFullscreen:(id)sender {
    (void)sender;
    auto prefs = buzz_pc_requested_preferences();
    prefs.fullscreen = !prefs.fullscreen;
    const auto result = buzz_pc_apply_preferences(prefs, true);
    if (!result.accepted) [self showError:result.error];
}

- (void)togglePhoneHost:(id)sender {
    (void)sender;
    auto prefs = buzz_pc_requested_preferences();
    prefs.phone_buzzers = !prefs.phone_buzzers;
    const auto result = buzz_pc_apply_preferences(prefs, true);
    if (!result.accepted) [self showError:result.error];
}

- (void)copyPhoneAddress:(NSMenuItem*)sender {
    [NSPasteboard.generalPasteboard clearContents];
    [NSPasteboard.generalPasteboard setString:sender.representedObject forType:NSPasteboardTypeString];
}

- (void)closeGame:(id)sender {
    (void)sender;
    [NSApp.mainWindow close];
}

- (void)menuNeedsUpdate:(NSMenu*)menu {
    const auto prefs = buzz_pc_requested_preferences();
    NSMenuItem* toggle = [menu itemAtIndex:0];
    if (toggle.action == @selector(toggleFullscreen:)) {
        toggle.state = prefs.fullscreen ? NSControlStateValueOn : NSControlStateValueOff;
        return;
    }
    const auto status = buzz_phone::host().status();
    toggle.state = status.running ? NSControlStateValueOn : NSControlStateValueOff;
    while (menu.numberOfItems > 1) [menu removeItemAtIndex:1];
    if (!status.running) return;
    [menu addItem:NSMenuItem.separatorItem];
    for (const auto& address : status.urls) {
        if (address.rfind("http://127.0.0.1:", 0) == 0) continue;
        NSString* url = [NSString stringWithUTF8String:address.c_str()];
        NSMenuItem* item = [menu addItemWithTitle:[@"Copy " stringByAppendingString:url]
                                           action:@selector(copyPhoneAddress:) keyEquivalent:@""];
        item.target = self;
        item.representedObject = url;
    }
    if (menu.numberOfItems == 2) {
        NSMenuItem* hint = [menu addItemWithTitle:@"Connect this Mac to the same Wi-Fi as the phones"
                                            action:nil keyEquivalent:@""];
        hint.enabled = NO;
    }
}
@end

namespace {
void install_mac_menu(BuzzMacSettings* settings) {
    static BuzzMacMenu* actions = [BuzzMacMenu new];
    NSMenu* menu = [NSMenu new];
    NSMenuItem* app = [menu addItemWithTitle:@"Buzz! Quiz World" action:nil keyEquivalent:@""];
    app.submenu = [[NSMenu alloc] initWithTitle:@"Buzz! Quiz World"];
    [app.submenu addItemWithTitle:@"Game Settings..." action:@selector(open:) keyEquivalent:@","].target = settings;
    [app.submenu addItem:NSMenuItem.separatorItem];
    [app.submenu addItemWithTitle:@"Quit Buzz! Quiz World" action:@selector(closeGame:) keyEquivalent:@"q"].target = actions;

    NSMenuItem* display = [menu addItemWithTitle:@"Display" action:nil keyEquivalent:@""];
    display.submenu = [[NSMenu alloc] initWithTitle:@"Display"];
    display.submenu.delegate = actions;
    NSMenuItem* fullscreen = [display.submenu addItemWithTitle:@"Full Screen" action:@selector(toggleFullscreen:) keyEquivalent:@"f"];
    fullscreen.target = actions;
    fullscreen.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;

    NSMenuItem* phones = [menu addItemWithTitle:@"Phone Buzzers" action:nil keyEquivalent:@""];
    phones.submenu = [[NSMenu alloc] initWithTitle:@"Phone Buzzers"];
    phones.submenu.delegate = actions;
    NSMenuItem* host = [phones.submenu addItemWithTitle:@"Host Phone Buzzers"
                                                action:@selector(togglePhoneHost:) keyEquivalent:@"b"];
    host.target = actions;
    host.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;
    NSApp.mainMenu = menu;
}
}

void buzz_macos_input_start() {
    if (!NSApp) return;
    NSWindow* gameWindow = NSApp.keyWindow ?: NSApp.mainWindow ?: NSApp.windows.firstObject;
    BuzzMacSettings* settings = [[BuzzMacSettings alloc] initWithGameWindow:gameWindow];
    install_mac_menu(settings);
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskKeyUp
                                         handler:^NSEvent*(NSEvent* event) {
        NSWindow* activeWindow = event.window ?: NSApp.keyWindow;
        if (!activeWindow.isKeyWindow || (event.modifierFlags & NSEventModifierFlagCommand))
            return event;
        NSString* key = event.charactersIgnoringModifiers.lowercaseString;
        const bool escape = event.keyCode == 53 || [key isEqualToString:@"\x1b"];
        const bool keyDown = event.type == NSEventTypeKeyDown;
        if (escape && (settings.visible || activeWindow == gameWindow)) {
            if (keyDown && !event.isARepeat) {
                if (settings.visible) [settings cancel:nil];
                else [settings open:nil];
            }
            return nil;
        }
        if (settings.visible || activeWindow != gameWindow || key.length != 1) return event;
        const auto code = buzz_sdl_key_code(sdl_key([key characterAtIndex:0]));
        if (code) buzz_input_key(code, keyDown);
        return event;
    }];
}

void buzz_macos_input_frame() {
    @autoreleasepool {
        SDL_GameControllerUpdate();
        buzz_input_sdl_frame(NSApp.isActive && NSApp.keyWindow != nil);
    }
}
