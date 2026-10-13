#import <Cocoa/Cocoa.h>

#include "canvas_window.hpp"

#include <cerrno>
#include <cmath>
#include <exception>
#include <stdexcept>
#include <utility>
#include <sys/select.h>
#include <unistd.h>

namespace {
NSString* nativeString(const std::wstring& text) {
    static_assert(sizeof(wchar_t) == 4, "macOS uses UTF-32 wchar_t");
    return [[NSString alloc] initWithBytes:text.data()
                                  length:text.size() * sizeof(wchar_t)
                                encoding:NSUTF32LittleEndianStringEncoding];
}

struct WindowState {
    graphics::Canvas& canvas;
    platform::WindowCallbacks callbacks;
    std::string line;
    bool tooLong = false;
    bool stopped = false;
    std::exception_ptr error;
};
}

@interface GraphicsView : NSView
@property(nonatomic, assign) WindowState* state;
@end

@interface GraphicsController : NSObject <NSWindowDelegate, NSApplicationDelegate,
                                          NSTableViewDataSource, NSTableViewDelegate>
@property(nonatomic, assign) WindowState* state;
@property(nonatomic, strong) NSWindow* window;
@property(nonatomic, strong) GraphicsView* canvasView;
@property(nonatomic, strong) NSTableView* toolList;
@property(nonatomic, strong) NSTextField* instructions;
- (void)refresh;
- (void)tick:(NSTimer*)timer;
- (void)fail;
- (void)cancel;
- (void)finish;
- (void)undo;
@end

@interface GraphicsWindow : NSWindow
@property(nonatomic, weak) GraphicsController* controller;
@end

@implementation GraphicsWindow
- (void)sendEvent:(NSEvent*)event {
    // Drawing shortcuts must work even while the tool list has focus.
    if (event.type == NSEventTypeKeyDown &&
        !(event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl |
                                NSEventModifierFlagOption))) {
        switch (event.keyCode) {
        case 53: [self.controller cancel]; return; // Escape
        case 36: case 76: [self.controller finish]; return; // Return / keypad Enter
        case 51: [self.controller undo]; return; // Mac Delete (Backspace)
        case 48:
            [self makeFirstResponder:self.firstResponder == self.controller.toolList
                ? (NSResponder*)self.controller.canvasView : self.controller.toolList];
            return;
        }
    }
    [super sendEvent:event];
}
@end

@implementation GraphicsView
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { (void)event; return YES; }
- (void)mouseDown:(NSEvent*)event {
    if (!self.state || self.state->stopped) return;
    auto* state = self.state;
    auto* controller = ((GraphicsWindow*)self.window).controller;
    try {
        const NSPoint location = [self convertPoint:event.locationInWindow fromView:nil];
        const auto point = platform::canvasPointFromClient(
            {static_cast<int>(std::floor(location.x)), static_cast<int>(std::floor(location.y))},
            state->canvas.width(), state->canvas.height());
        if (point && state->callbacks.onCanvasClick) {
            [self.window makeFirstResponder:self];
            state->callbacks.onCanvasClick(*point);
        }
        [controller refresh];
    } catch (...) { [controller fail]; }
}
- (void)rightMouseDown:(NSEvent*)event {
    (void)event;
    [((GraphicsWindow*)self.window).controller cancel];
}
- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    if (!self.state || self.state->stopped) return;
    auto* state = self.state;
    try {
        [[NSColor colorWithCalibratedRed:242.0/255 green:244.0/255 blue:247.0/255 alpha:1] setFill];
        NSRectFill(self.bounds);
        const auto& canvas = state->callbacks.displayCanvas
            ? state->callbacks.displayCanvas() : state->canvas;
        if (canvas.width() != state->canvas.width() || canvas.height() != state->canvas.height())
            throw std::runtime_error("显示缓冲尺寸与画布不一致。");
        // Canvas is top-to-bottom 0x00RRGGBB; little-endian memory is B,G,R,padding.
        CGColorSpaceRef colors = CGColorSpaceCreateDeviceRGB();
        CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, canvas.pixels().data(),
            canvas.pixels().size() * sizeof(std::uint32_t), nullptr);
        CGImageRef bitmap = CGImageCreate(canvas.width(), canvas.height(), 8, 32,
            canvas.width() * sizeof(std::uint32_t), colors,
            kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst,
            provider, nullptr, false, kCGRenderingIntentDefault);
        CGDataProviderRelease(provider);
        CGColorSpaceRelease(colors);
        if (!bitmap) throw std::runtime_error("无法创建画布图像。");
        NSImage* image = [[NSImage alloc] initWithCGImage:bitmap
            size:NSMakeSize(canvas.width(), canvas.height())];
        CGImageRelease(bitmap);
        [NSGraphicsContext currentContext].imageInterpolation = NSImageInterpolationNone;
        [image drawInRect:NSMakeRect(platform::kSidebarWidth, 0, canvas.width(), canvas.height())
                fromRect:NSZeroRect operation:NSCompositingOperationCopy fraction:1
          respectFlipped:YES hints:nil];
    } catch (...) { [((GraphicsWindow*)self.window).controller fail]; }
}
@end

@implementation GraphicsController
- (NSInteger)numberOfRowsInTableView:(NSTableView*)tableView {
    (void)tableView;
    return static_cast<NSInteger>(self.state->callbacks.tools.size());
}
- (NSView*)tableView:(NSTableView*)tableView viewForTableColumn:(NSTableColumn*)column
                row:(NSInteger)row {
    (void)tableView; (void)column;
    NSTextField* label = [NSTextField labelWithString:nativeString(self.state->callbacks.tools[row].label)];
    label.font = [NSFont systemFontOfSize:16];
    return label;
}
- (void)tableViewSelectionDidChange:(NSNotification*)notification {
    (void)notification;
    if (self.state->stopped) return;
    try {
        const NSInteger row = self.toolList.selectedRow;
        auto& cb = self.state->callbacks;
        if (row >= 0 && static_cast<std::size_t>(row) < cb.tools.size() && cb.onToolSelected &&
            (!cb.selectedTool || cb.selectedTool() != cb.tools[row].id))
            cb.onToolSelected(cb.tools[row].id);
        [self refresh];
    } catch (...) { [self fail]; }
}
- (void)refresh {
    auto& cb = self.state->callbacks;
    if (cb.title) self.window.title = nativeString(cb.title());
    if (cb.selectedTool) {
        const int selected = cb.selectedTool();
        for (std::size_t i = 0; i < cb.tools.size(); ++i) {
            if (cb.tools[i].id != selected) continue;
            if (self.toolList.selectedRow != static_cast<NSInteger>(i))
                [self.toolList selectRowIndexes:[NSIndexSet indexSetWithIndex:i] byExtendingSelection:NO];
            self.instructions.stringValue = nativeString(cb.tools[i].label + L"\n\n" + cb.tools[i].instruction);
            break;
        }
    }
    [self.canvasView setNeedsDisplay:YES];
}
- (void)fail {
    self.state->error = std::current_exception();
    [self.window close];
}
- (void)cancel {
    try {
        if (self.state->callbacks.onCancel) self.state->callbacks.onCancel();
        [self refresh];
    } catch (...) { [self fail]; }
}
- (void)finish {
    try {
        if (self.state->callbacks.onFinish) self.state->callbacks.onFinish();
        [self refresh];
    } catch (...) { [self fail]; }
}
- (void)undo {
    try {
        if (self.state->callbacks.onUndoPoint) self.state->callbacks.onUndoPoint();
        [self refresh];
    } catch (...) { [self fail]; }
}
- (void)tick:(NSTimer*)timer {
    (void)timer;
    if (self.state->stopped) return;
    try {
        auto& state = *self.state;
        bool changed = false;
        // Poll on the main thread: no blocking reader survives window shutdown.
        // Bound work per tick so a busy pipe cannot starve mouse/key events.
        for (int batch = 0; batch < 16; ++batch) {
            fd_set ready;
            FD_ZERO(&ready); FD_SET(STDIN_FILENO, &ready);
            timeval timeout{0, 0};
            const int available = select(STDIN_FILENO + 1, &ready, nullptr, nullptr, &timeout);
            if (available == 0 || (available < 0 && errno == EINTR)) break;
            if (available < 0) throw std::runtime_error("无法读取标准输入。");
            char buffer[1024];
            const ssize_t count = read(STDIN_FILENO, buffer, sizeof(buffer));
            if (count < 0 && (errno == EINTR || errno == EAGAIN)) break;
            if (count < 0) throw std::runtime_error("无法读取标准输入。");
            if (count == 0) {
                if ((!state.line.empty() || state.tooLong) && state.callbacks.onInput)
                    state.callbacks.onInput(state.tooLong ? std::string{} : state.line);
                [self.window close];
                return;
            }
            for (ssize_t i = 0; i < count; ++i) {
                if (buffer[i] == '\n') {
                    if (state.callbacks.onInput &&
                        !state.callbacks.onInput(state.tooLong ? std::string{} : state.line)) {
                        [self.window close];
                        return;
                    }
                    state.line.clear(); state.tooLong = false; changed = true;
                } else if (buffer[i] != '\r' && !state.tooLong) {
                    if (state.line.size() >= 4096) {
                        state.line.clear(); state.tooLong = true;
                    } else state.line.push_back(buffer[i]);
                }
            }
        }
        if (changed) [self refresh];
    } catch (...) { [self fail]; }
}
- (void)windowWillClose:(NSNotification*)notification {
    (void)notification;
    self.state->stopped = true;
    [NSApp stop:nil];
    // Wake run even when close was triggered from a timer rather than an event.
    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
        location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil
        subtype:0 data1:0 data2:0] atStart:NO];
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender {
    (void)sender;
    [self.window close];
    return NSTerminateCancel; // Return through main() to retain the normal exit summary.
}
@end

namespace platform {
void runCanvasWindow(graphics::Canvas& canvas, WindowCallbacks callbacks) {
    @autoreleasepool {
        if (![NSThread isMainThread]) throw std::runtime_error("macOS 窗口必须在主线程运行。");
        NSApplication* app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        WindowState state{canvas, std::move(callbacks), {}, false, false, {}};
        GraphicsController* controller = [GraphicsController new];
        controller.state = &state;
        GraphicsWindow* window = [[GraphicsWindow alloc]
            initWithContentRect:NSMakeRect(0, 0, canvas.width() + kSidebarWidth, canvas.height())
            styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
            backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        // Match the fixed light canvas/sidebar colors in both system themes.
        window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
        window.controller = controller;
        window.delegate = controller;
        controller.window = window;
        GraphicsView* view = [[GraphicsView alloc] initWithFrame:NSMakeRect(0, 0,
            canvas.width() + kSidebarWidth, canvas.height())];
        view.state = &state;
        controller.canvasView = view;
        window.contentView = view;

        NSTextField* heading = [NSTextField labelWithString:@"绘图工具"];
        heading.font = [NSFont boldSystemFontOfSize:18];
        heading.frame = NSMakeRect(16, 16, kSidebarWidth - 28, 28);
        [view addSubview:heading];
        NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:
            NSMakeRect(12, 52, kSidebarWidth - 24, canvas.height() - 52 - 194)];
        scroll.hasVerticalScroller = YES;
        NSTableView* list = [[NSTableView alloc] initWithFrame:scroll.bounds];
        NSTableColumn* column = [[NSTableColumn alloc] initWithIdentifier:@"tool"];
        column.width = kSidebarWidth - 40;
        [list addTableColumn:column];
        list.headerView = nil;
        list.rowHeight = 42;
        list.allowsEmptySelection = NO;
        list.allowsMultipleSelection = NO;
        list.dataSource = controller;
        list.delegate = controller;
        list.accessibilityLabel = @"绘图工具";
        controller.toolList = list;
        scroll.documentView = list;
        [view addSubview:scroll];
        NSTextField* instructions = [NSTextField wrappingLabelWithString:@""];
        instructions.frame = NSMakeRect(16, canvas.height() - 174, kSidebarWidth - 32, 112);
        controller.instructions = instructions;
        [view addSubview:instructions];
        NSTextField* hint = [NSTextField wrappingLabelWithString:@"Esc / 画布右键取消\n控制台 m 循环切换"];
        hint.textColor = NSColor.secondaryLabelColor;
        hint.frame = NSMakeRect(16, canvas.height() - 52, kSidebarWidth - 28, 44);
        [view addSubview:hint];

        NSMenu* menu = [NSMenu new];
        NSMenuItem* appItem = [NSMenuItem new];
        [menu addItem:appItem];
        appItem.submenu = [NSMenu new];
        [appItem.submenu addItemWithTitle:@"退出图形学实验" action:@selector(terminate:) keyEquivalent:@"q"];
        app.mainMenu = menu;
        app.delegate = controller;
        NSTimer* timer = nil;
        try {
            [list reloadData];
            [controller refresh];
            [window center];
            [window makeKeyAndOrderFront:nil];
            [window makeFirstResponder:view];
            [app activateIgnoringOtherApps:YES];
            timer = [NSTimer timerWithTimeInterval:0.02 target:controller
                selector:@selector(tick:) userInfo:nil repeats:YES];
            [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
            [app run];
        } catch (...) { state.error = std::current_exception(); }
        [timer invalidate];
        list.delegate = nil; list.dataSource = nil;
        window.delegate = nil; app.delegate = nil;
        view.state = nullptr;
        [window close];
        if (state.error) std::rethrow_exception(state.error);
    }
}
} // namespace platform
