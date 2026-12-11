#import <AppKit/AppKit.h>
#include <SDL.h>

#include "buzzer_input.h"
#include "buzzer_sdl.h"
#include "pc_runtime.h"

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
void install_mac_menu() {
    static BuzzMacMenu* actions = [BuzzMacMenu new];
    NSMenu* menu = [NSMenu new];
    NSMenuItem* app = [menu addItemWithTitle:@"Buzz! Quiz World" action:nil keyEquivalent:@""];
    app.submenu = [[NSMenu alloc] initWithTitle:@"Buzz! Quiz World"];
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
    install_mac_menu();
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskKeyUp
                                         handler:^NSEvent*(NSEvent* event) {
        if (!event.window.isKeyWindow || (event.modifierFlags & NSEventModifierFlagCommand))
            return event;
        NSString* key = event.charactersIgnoringModifiers.lowercaseString;
        if (key.length != 1) return event;
        const auto code = buzz_sdl_key_code(sdl_key([key characterAtIndex:0]));
        if (code) buzz_input_key(code, event.type == NSEventTypeKeyDown);
        return event;
    }];
}

void buzz_macos_input_frame() {
    @autoreleasepool {
        SDL_GameControllerUpdate();
        buzz_input_sdl_frame(NSApp.isActive && NSApp.keyWindow != nil);
    }
}
