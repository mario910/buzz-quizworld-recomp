#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <SDL.h>
#include <imgui.h>
#include <imgui_impl_metal.h>
#include <algorithm>
#include <atomic>
#include <chrono>

#include "buzzer_input.h"
#include "buzzer_sdl.h"
#include "pc_runtime.h"
#include "pc_overlay.h"
#include "ps3emu/host_overlay.h"

namespace {
std::atomic<bool> quit_requested{false};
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
- (void)showSettings:(id)sender;
- (void)toggleFullscreen:(id)sender;
- (void)togglePhoneHost:(id)sender;
- (void)copyPhoneAddress:(NSMenuItem*)sender;
- (void)closeGame:(id)sender;
@end

@implementation BuzzMacMenu
- (void)showSettings:(id)sender {
    (void)sender;
    if (!buzz_mac_overlay_visible()) buzz_mac_overlay_key(27, false);
}
- (void)showError:(const std::string&)error {
    NSAlert* alert = [NSAlert new];
    alert.messageText = @"Buzz Settings";
    alert.informativeText = [NSString stringWithUTF8String:error.c_str()];
    [alert beginSheetModalForWindow:NSApp.mainWindow completionHandler:nil];
}

- (void)toggleFullscreen:(id)sender {
    (void)sender;
    if (buzz_mac_overlay_visible()) return;
    auto prefs = buzz_pc_requested_preferences();
    prefs.fullscreen = !prefs.fullscreen;
    const auto result = buzz_pc_apply_preferences(prefs, true);
    if (!result.accepted) [self showError:result.error];
}

- (void)togglePhoneHost:(id)sender {
    (void)sender;
    if (buzz_mac_overlay_visible()) return;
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
    [app.submenu addItemWithTitle:@"Game Settings..." action:@selector(showSettings:) keyEquivalent:@","].target = actions;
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
    install_mac_menu();
    [[NSNotificationCenter defaultCenter]
        addObserverForName:NSWindowDidResignKeyNotification object:gameWindow queue:nil
        usingBlock:^(NSNotification* note) {
            (void)note;
            buzz_mac_overlay_focus_lost();
        }];
    const NSEventMask mouseEvents = NSEventMaskMouseMoved | NSEventMaskLeftMouseDragged |
                                    NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp;
    gameWindow.acceptsMouseMovedEvents = YES;
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskKeyUp | mouseEvents
                                         handler:^NSEvent*(NSEvent* event) {
        NSWindow* activeWindow = event.window ?: NSApp.keyWindow;
        if (activeWindow != gameWindow || !activeWindow.isKeyWindow ||
            (event.modifierFlags & NSEventModifierFlagCommand))
            return event;
        const bool menuVisible = buzz_mac_overlay_visible();
        if (NSEventMaskFromType(event.type) & mouseEvents) {
            if (!menuVisible) return event;
            NSView* view = gameWindow.contentView;
            const NSPoint point = [view convertPoint:event.locationInWindow fromView:nil];
            const NSRect bounds = view.bounds;
            const CGSize drawable = [(CAMetalLayer*)view.layer drawableSize];
            if (drawable.width > 0 && drawable.height > 0) {
                // CAMetalLayer uses aspect-fit presentation, including on ultrawide displays.
                const CGFloat scale = std::min(NSWidth(bounds) / drawable.width, NSHeight(bounds) / drawable.height);
                const CGFloat width = drawable.width * scale, height = drawable.height * scale;
                if (width > 0 && height > 0) {
                    const bool down = event.type == NSEventTypeLeftMouseDown;
                    const bool click = down || event.type == NSEventTypeLeftMouseUp;
                    buzz_mac_overlay_pointer(float((point.x - NSMidX(bounds)) / width + 0.5),
                                             float((NSMidY(bounds) - point.y) / height + 0.5),
                                             click ? 0 : -1, down);
                }
            }
            return nil;
        }
        NSString* key = event.charactersIgnoringModifiers.lowercaseString;
        const bool escape = event.keyCode == 53 || [key isEqualToString:@"\x1b"];
        const bool keyDown = event.type == NSEventTypeKeyDown;
        const auto code = escape ? 27u : key.length == 1 ? buzz_sdl_key_code(sdl_key([key characterAtIndex:0])) : 0u;
#ifdef BUZZ_REVIVAL
        if (escape || menuVisible || code == 119) {
#else
        if (escape || menuVisible) {
#endif
            if (keyDown && code) buzz_mac_overlay_key(code, event.isARepeat);
#ifdef BUZZ_REVIVAL
            if (keyDown && menuVisible && !(event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl))) {
                NSString* text = event.characters;
                for (NSUInteger i=0; i<text.length; ++i) {
                    const unichar ch = [text characterAtIndex:i];
                    if (ch >= 32 && ch != 127 && !(ch >= 0xf700 && ch <= 0xf8ff))
                        buzz_mac_overlay_text(ch);
                }
            }
#endif
            return nil;
        }
        if (code) buzz_input_key(code, keyDown);
        return event;
    }];
}

void buzz_macos_input_frame() {
    @autoreleasepool {
        if (quit_requested.exchange(false)) [NSApp.mainWindow close];
        SDL_GameControllerUpdate();
        buzz_input_sdl_frame(NSApp.isActive && NSApp.keyWindow != nil);
    }
}


void buzz_mac_overlay_request_quit() {
    quit_requested.store(true);
}

bool buzz_mac_overlay_init(const ps3_host_overlay_frame& frame) {
    return ImGui_ImplMetal_Init((__bridge id<MTLDevice>)frame.device);
}
void buzz_mac_overlay_shutdown() {
    ImGui_ImplMetal_Shutdown();
}
void buzz_mac_overlay_render(const ps3_host_overlay_frame& frame,
                             void (*build_ui)(const ps3_host_overlay_frame&)) {
    @autoreleasepool {
        id<MTLCommandBuffer> commands = (__bridge id<MTLCommandBuffer>)frame.commands;
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = (__bridge id<MTLTexture>)frame.metal_target;
        pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;

        using Clock = std::chrono::steady_clock;
        static auto last = Clock::now();
        const auto now = Clock::now();
        auto& io = ImGui::GetIO();
        io.DeltaTime = std::clamp(std::chrono::duration<float>(now - last).count(), 0.001f, 0.1f);
        last = now;
        io.DisplaySize = ImVec2(float(frame.width), float(frame.height));
        io.DisplayFramebufferScale = ImVec2(1, 1);
        ImGui_ImplMetal_NewFrame(pass);
        ImGui::NewFrame();
        build_ui(frame);
        ImGui::Render();
        id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
        if (!encoder) return;
        ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), commands, encoder);
        [encoder endEncoding];
    }
}
