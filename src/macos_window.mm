#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include "canvas_window.hpp"

#include <cerrno>
#include <chrono>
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
    std::chrono::steady_clock::time_point lastTick=std::chrono::steady_clock::now();
};
}

@interface GraphicsView : NSView
@property(nonatomic, assign) WindowState* state;
@end

@interface GraphicsController : NSObject <NSWindowDelegate, NSApplicationDelegate,
                                          NSTableViewDataSource, NSTableViewDelegate, NSMenuItemValidation>
@property(nonatomic, assign) WindowState* state;
@property(nonatomic, strong) NSWindow* window;
@property(nonatomic, strong) GraphicsView* canvasView;
@property(nonatomic, strong) NSTableView* toolList;
@property(nonatomic, strong) NSTextField* instructions;
@property(nonatomic, strong) NSTextField* curveInfo;
@property(nonatomic, strong) NSTextField* curveError;
@property(nonatomic, strong) NSTextField* curveDegree;
@property(nonatomic, strong) NSTextField* curveX;
@property(nonatomic, strong) NSTextField* curveY;
@property(nonatomic, strong) NSMutableArray<NSButton*>* curveButtons;
@property(nonatomic, strong) NSArray<NSView*>* curveViews;
@property(nonatomic, strong) NSMutableArray<NSView*>* animationViews;
@property(nonatomic, strong) NSMutableArray<NSButton*>* animationButtons;
@property(nonatomic, strong) NSTextField* animationInfo;
- (void)animationAction:(id)sender;
- (void)curveAction:(id)sender;
@property(nonatomic, strong) NSAlert* styleAlert;
@property(nonatomic, strong) NSArray<NSTextField*>* styleFields;
@property(nonatomic, assign) NSInteger styleInputKind; // 0: stroke, 1: fill, 2: width, 3: translation, 4: scale, 5: scale about pivot
- (void)refresh;
- (void)installMenus;
- (void)presentStyleAlert:(NSAlert*)alert fields:(NSArray<NSTextField*>*)fields kind:(NSInteger)kind;
- (void)applyStyleInput:(id)sender;
- (void)confirmDiscardWithCompletion:(void (^)(BOOL))completion;
- (void)writeDocumentChoosingPath:(BOOL)saveAs completion:(void (^)(BOOL))completion;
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
    if (!self.attachedSheet && ![self.firstResponder isKindOfClass:NSTextView.class] && event.type == NSEventTypeKeyDown &&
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
            const bool handled = event.clickCount > 1 && state->callbacks.onCanvasDoubleClick
                && state->callbacks.onCanvasDoubleClick(*point);
            if (!handled) {
                if (state->callbacks.onCanvasModifiedClick)
                    state->callbacks.onCanvasModifiedClick(*point, (event.modifierFlags & NSEventModifierFlagShift) != 0);
                else state->callbacks.onCanvasClick(*point);
            }
        }
        [controller refresh];
    } catch (...) { [controller fail]; }
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea* area in [self.trackingAreas copy]) [self removeTrackingArea:area];
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:self.bounds
        options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
        owner:self userInfo:nil]];
}
- (void)mouseMoved:(NSEvent*)event {
    if (!self.state || self.state->stopped) return;
    auto* controller = ((GraphicsWindow*)self.window).controller;
    try {
        const NSPoint location = [self convertPoint:event.locationInWindow fromView:nil];
        const auto point = platform::canvasPointFromClient(
            {int(std::floor(location.x)), int(std::floor(location.y))}, self.state->canvas.width(), self.state->canvas.height());
        if (self.state->callbacks.onCanvasMove) self.state->callbacks.onCanvasMove(point);
        if(self.state->callbacks.curveState) {
            const auto c=self.state->callbacks.curveState();
            if(c.dragging) [NSCursor.closedHandCursor set];else if(c.hoverHandle) [NSCursor.openHandCursor set];else [NSCursor.arrowCursor set];
        }
        [controller refresh];
    } catch (...) { [controller fail]; }
}
- (void)mouseDragged:(NSEvent*)event { [self mouseMoved:event]; }
- (void)mouseExited:(NSEvent*)event {
    (void)event;
    if (!self.state || self.state->stopped) return;
    auto* controller = ((GraphicsWindow*)self.window).controller;
    try {
        if (self.state->callbacks.onCanvasMove) self.state->callbacks.onCanvasMove(std::nullopt);
        [controller refresh];
    } catch (...) { [controller fail]; }
}
- (void)mouseUp:(NSEvent*)event {
    if (!self.state || self.state->stopped) return;
    auto* controller = ((GraphicsWindow*)self.window).controller;
    try {
        const NSPoint location = [self convertPoint:event.locationInWindow fromView:nil];
        const auto point = platform::canvasPointFromClient(
            {int(std::floor(location.x)), int(std::floor(location.y))}, self.state->canvas.width(), self.state->canvas.height());
        if (point && self.state->callbacks.onCanvasRelease) self.state->callbacks.onCanvasRelease(*point);
        else if(self.state->callbacks.onPointerReleaseOutside) self.state->callbacks.onPointerReleaseOutside();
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
- (void)showError:(const std::exception&)error {
    NSAlert* alert=[NSAlert new]; alert.messageText=@"操作未完成";
    NSString* message=[NSString stringWithUTF8String:error.what()];
    alert.informativeText=message?message:@"无法完成操作。";
    [alert addButtonWithTitle:@"好"];
    [alert beginSheetModalForWindow:self.window completionHandler:nil];
}
- (void)writeDocumentChoosingPath:(BOOL)saveAs completion:(void (^)(BOOL))completion {
    auto& cb=self.state->callbacks;
    if(!cb.documentState || !cb.onSaveDocument) { completion(NO); return; }
    const auto state=cb.documentState();
    NSString* path=state.path.empty()?nil:[NSString stringWithUTF8String:state.path.c_str()];
    if(!saveAs && path) {
        try { cb.onSaveDocument(path.UTF8String); [self refresh]; completion(YES); }
        catch(const std::exception& error) { [self showError:error]; completion(NO); }
        return;
    }
    NSSavePanel* panel=[NSSavePanel savePanel];
    panel.title=@"保存图形文档";
    panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"cgl" conformingToType:UTTypeData]];
    panel.canCreateDirectories=YES; panel.extensionHidden=NO;
    panel.nameFieldStringValue=path?path.lastPathComponent:@"未命名.cgl";
    if(path) panel.directoryURL=[NSURL fileURLWithPath:path.stringByDeletingLastPathComponent];
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if(response!=NSModalResponseOK) { completion(NO); return; }
        try {
            self.state->callbacks.onSaveDocument(panel.URL.path.UTF8String);
            [self refresh]; completion(YES);
        } catch(const std::exception& error) { [self showError:error]; completion(NO); }
    }];
}
- (void)confirmDiscardWithCompletion:(void (^)(BOOL))completion {
    if(!self.state->callbacks.documentState || !self.state->callbacks.documentState().dirty) { completion(YES); return; }
    NSAlert* alert=[NSAlert new]; alert.messageText=@"要保存对当前文档的更改吗？";
    alert.informativeText=@"未保存的更改会在关闭或切换文档后丢失。";
    [alert addButtonWithTitle:@"保存"]; [alert addButtonWithTitle:@"取消"]; [alert addButtonWithTitle:@"不保存"];
    [alert beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if(response==NSAlertFirstButtonReturn) [self writeDocumentChoosingPath:NO completion:completion];
        else completion(response==NSAlertThirdButtonReturn);
    }];
}
- (BOOL)windowShouldClose:(NSWindow*)sender {
    (void)sender;
    if(self.state->error) return YES;
    if(self.window.attachedSheet) return NO;
    if(!self.state->callbacks.documentState || !self.state->callbacks.documentState().dirty) return YES;
    [self confirmDiscardWithCompletion:^(BOOL allowed) { if(allowed) [self.window close]; }];
    return NO;
}
- (void)newDocument:(id)sender {
    (void)sender;
    [self confirmDiscardWithCompletion:^(BOOL allowed) {
        if(!allowed) return;
        try { if(self.state->callbacks.onNewDocument) self.state->callbacks.onNewDocument(); [self refresh]; }
        catch(const std::exception& error) { [self showError:error]; }
    }];
}
- (void)openDocument:(id)sender {
    (void)sender;
    NSOpenPanel* panel=[NSOpenPanel openPanel]; panel.title=@"打开图形文档";
    panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"cgl" conformingToType:UTTypeData]];
    panel.allowsMultipleSelection=NO; panel.canChooseDirectories=NO;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if(response!=NSModalResponseOK) return;
        NSString* path=panel.URL.path;
        [self confirmDiscardWithCompletion:^(BOOL allowed) {
            if(!allowed) return;
            try {
                if(self.state->callbacks.onOpenDocument) self.state->callbacks.onOpenDocument(path.UTF8String);
                [self refresh];
            } catch(const std::exception& error) { [self showError:error]; }
        }];
    }];
}
- (void)saveDocument:(id)sender { (void)sender; [self writeDocumentChoosingPath:NO completion:^(BOOL saved){(void)saved;}]; }
- (void)saveDocumentAs:(id)sender { (void)sender; [self writeDocumentChoosingPath:YES completion:^(BOOL saved){(void)saved;}]; }
- (void)closeDocument:(id)sender { (void)sender; [self.window performClose:nil]; }
- (void)undoDocument:(id)sender {
    (void)sender;
    if([self.window.firstResponder isKindOfClass:NSTextView.class]) {[self.window.firstResponder.undoManager undo];return;}
    try { if(self.state->callbacks.onUndoEdit) self.state->callbacks.onUndoEdit(); [self refresh]; }
    catch(const std::exception& error) { [self showError:error]; }
}
- (void)redoDocument:(id)sender {
    (void)sender;
    if([self.window.firstResponder isKindOfClass:NSTextView.class]) {[self.window.firstResponder.undoManager redo];return;}
    try { if(self.state->callbacks.onRedoEdit) self.state->callbacks.onRedoEdit(); [self refresh]; }
    catch(const std::exception& error) { [self showError:error]; }
}
- (void)strokePreset:(NSMenuItem*)sender {
    try {
        const auto rgb=sender.tag;
        self.state->callbacks.onStrokeColor({static_cast<std::uint8_t>((rgb>>16)&255),static_cast<std::uint8_t>((rgb>>8)&255),static_cast<std::uint8_t>(rgb&255)});
        [self refresh];
    } catch(const std::exception& error) { [self showError:error]; }
}
- (void)fillPreset:(NSMenuItem*)sender {
    try {
        const auto rgb=sender.tag;
        self.state->callbacks.onFillColor({static_cast<std::uint8_t>((rgb>>16)&255),static_cast<std::uint8_t>((rgb>>8)&255),static_cast<std::uint8_t>(rgb&255)});
        [self refresh];
    } catch(const std::exception& error) { [self showError:error]; }
}
- (void)customColor:(NSMenuItem*)sender {
    const BOOL fill=sender.tag==1;
    const auto state=self.state->callbacks.documentState();
    const auto current=fill?state.fillColor:state.stroke.color;
    NSAlert* alert=[NSAlert new]; alert.messageText=fill?@"填充颜色":@"描边颜色";
    alert.informativeText=@"输入红、绿、蓝三个分量，每项为 0～255 的整数。";
    NSView* inputs=[[NSView alloc] initWithFrame:NSMakeRect(0,0,260,96)];
    NSMutableArray<NSTextField*>* fields=[NSMutableArray new];
    NSArray<NSString*>* labels=@[@"红 R", @"绿 G", @"蓝 B"];
    const int values[]={current.red,current.green,current.blue};
    for(int i=0;i<3;++i) {
        NSTextField* label=[NSTextField labelWithString:labels[i]];
        label.frame=NSMakeRect(0,68-i*32,60,24); [inputs addSubview:label];
        [fields addObject:[[NSTextField alloc] initWithFrame:NSMakeRect(70,68-i*32,180,24)]];
        fields[i].stringValue=[NSString stringWithFormat:@"%d",values[i]];
        fields[i].accessibilityLabel=labels[i]; [inputs addSubview:fields[i]];
        if(i>0) fields[i-1].nextKeyView=fields[i];
    }
    alert.accessoryView=inputs; [alert addButtonWithTitle:@"应用"]; [alert addButtonWithTitle:@"取消"];
    [alert.window makeFirstResponder:fields[0]];
    [self presentStyleAlert:alert fields:fields kind:fill?1:0];
}
- (void)widthPreset:(NSMenuItem*)sender {
    try { self.state->callbacks.onStrokeWidth(static_cast<int>(sender.tag)); [self refresh]; }
    catch(const std::exception& error) { [self showError:error]; }
}
- (void)customWidth:(id)sender {
    (void)sender;
    NSAlert* alert=[NSAlert new]; alert.messageText=@"设置线宽"; alert.informativeText=@"输入 1～101 的整数（像素）。";
    NSTextField* field=[[NSTextField alloc] initWithFrame:NSMakeRect(0,0,220,26)];
    field.stringValue=[NSString stringWithFormat:@"%d",self.state->callbacks.documentState().stroke.width];
    alert.accessoryView=field; [alert addButtonWithTitle:@"应用"]; [alert addButtonWithTitle:@"取消"];
    [alert.window makeFirstResponder:field];
    [self presentStyleAlert:alert fields:@[field] kind:2];
}
- (void)presentStyleAlert:(NSAlert*)alert fields:(NSArray<NSTextField*>*)fields kind:(NSInteger)kind {
    self.styleAlert=alert; self.styleFields=fields; self.styleInputKind=kind;
    [alert beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        (void)response; self.styleAlert=nil; self.styleFields=nil;
    }];
    // Validate before ending the sheet, so invalid input remains editable.
    alert.buttons[0].target=self; alert.buttons[0].action=@selector(applyStyleInput:);
}
- (void)applyStyleInput:(id)sender {
    (void)sender;
    NSAlert* alert=self.styleAlert; if(!alert) return;
    if(self.styleInputKind==3 || self.styleInputKind==4 || self.styleInputKind==5) {
        const BOOL scale=self.styleInputKind>=4;
        try {
            double values[2]{};
            for(NSUInteger i=0;i<2;++i) {
                NSScanner* scanner=[NSScanner scannerWithString:self.styleFields[i].stringValue];
                scanner.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
                if(![scanner scanDouble:&values[i]] || !scanner.isAtEnd || !std::isfinite(values[i]))
                    throw std::invalid_argument(scale ? "请输入有效的比例数值，可使用负数和小数。"
                                                      : "请输入有效的位移数值，可使用负数和小数。");
                if(scale && values[i]==0) throw std::invalid_argument("比例不能为 0。");
            }
            if(scale) self.state->callbacks.onScale(values[0],values[1],self.styleInputKind==5
                ? graphics::ReferencePointMode::Custom : graphics::ReferencePointMode::Centroid);
            else self.state->callbacks.onTranslate(values[0],values[1]);
            [self refresh]; [self.window endSheet:alert.window returnCode:NSAlertFirstButtonReturn];
        } catch(const std::exception& error) {
            alert.informativeText=[NSString stringWithUTF8String:error.what()]; [alert layout];
        }
        return;
    }
    if(self.styleInputKind==6 || self.styleInputKind==7) {
        try {
            double degrees=0;
            NSScanner* scanner=[NSScanner scannerWithString:self.styleFields[0].stringValue];
            scanner.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
            if(![scanner scanDouble:&degrees] || !scanner.isAtEnd || !std::isfinite(degrees))
                throw std::invalid_argument("请输入有效的角度数值，可使用负数和小数。");
            self.state->callbacks.onRotate(degrees,self.styleInputKind==7
                ? graphics::ReferencePointMode::Custom : graphics::ReferencePointMode::Centroid);
            [self refresh]; [self.window endSheet:alert.window returnCode:NSAlertFirstButtonReturn];
        } catch(const std::exception& error) {
            alert.informativeText=[NSString stringWithUTF8String:error.what()]; [alert layout];
        }
        return;
    }
    const BOOL width=self.styleInputKind==2;
    NSInteger values[3]={}; bool valid=true;
    for(NSUInteger i=0;i<self.styleFields.count;++i) {
        NSScanner* scanner=[NSScanner scannerWithString:self.styleFields[i].stringValue];
        if(![scanner scanInteger:&values[i]] || !scanner.isAtEnd ||
           values[i]<(width?1:0) || values[i]>(width?101:255)) valid=false;
    }
    if(!valid) {
        alert.informativeText=width?@"输入无效，请输入 1～101 的整数。":@"输入无效：红、绿、蓝均须为 0～255 的整数。";
        [alert layout]; return;
    }
    try {
        if(width) self.state->callbacks.onStrokeWidth(static_cast<int>(values[0]));
        else {
            const graphics::Color color{static_cast<std::uint8_t>(values[0]),static_cast<std::uint8_t>(values[1]),static_cast<std::uint8_t>(values[2])};
            if(self.styleInputKind==1) self.state->callbacks.onFillColor(color);
            else self.state->callbacks.onStrokeColor(color);
        }
        [self refresh]; [self.window endSheet:alert.window returnCode:NSAlertFirstButtonReturn];
    } catch(const std::exception& error) {
        NSString* message=[NSString stringWithUTF8String:error.what()];
        alert.informativeText=message?message:@"无法修改样式。"; [alert layout];
    }
}
- (void)lineStyle:(NSMenuItem*)sender {
    try { self.state->callbacks.onLineStyle(sender.tag==0?graphics::LineStyle::Solid:graphics::LineStyle::Dashed); [self refresh]; }
    catch(const std::exception& error) { [self showError:error]; }
}
- (void)translateInput:(id)sender {
    (void)sender;
    NSAlert* alert=[NSAlert new]; alert.messageText=@"输入位移";
    alert.informativeText=@"单位：像素。向右、向下为正；可输入负数和小数。";
    NSView* form=[[NSView alloc] initWithFrame:NSMakeRect(0,0,280,64)];
    NSMutableArray<NSTextField*>* fields=[NSMutableArray new];
    for(int i=0;i<2;++i) {
        NSTextField* label=[NSTextField labelWithString:i==0?@"水平位移 dx":@"垂直位移 dy"];
        label.frame=NSMakeRect(0,34-i*32,100,24); [form addSubview:label];
        NSTextField* field=[[NSTextField alloc] initWithFrame:NSMakeRect(105,32-i*32,175,26)];
        field.stringValue=@"0"; field.accessibilityLabel=label.stringValue;
        [form addSubview:field]; [fields addObject:field];
    }
    fields[0].nextKeyView=fields[1];
    alert.accessoryView=form; [alert addButtonWithTitle:@"确定"]; [alert addButtonWithTitle:@"取消"];
    [alert.window makeFirstResponder:fields[0]];
    [self presentStyleAlert:alert fields:fields kind:3];
}
- (void)translateTo:(id)sender {
    (void)sender;
    NSAlert* alert=[NSAlert new]; alert.messageText=@"参考点移至";
    alert.informativeText=@"默认使用图形重心；多选时取各对象重心的平均位置。\n也可在画布任意位置指定参考点，再单击目标点。移动鼠标可预览，Esc 或右键取消。";
    [alert addButtonWithTitle:@"使用默认重心"]; [alert addButtonWithTitle:@"自定义参考点"]; [alert addButtonWithTitle:@"取消"];
    [alert beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if(response!=NSAlertFirstButtonReturn && response!=NSAlertSecondButtonReturn) return;
        try {
            self.state->callbacks.onTranslateTo(response==NSAlertFirstButtonReturn
                ? graphics::ReferencePointMode::Centroid : graphics::ReferencePointMode::Custom);
            [self.window makeFirstResponder:self.canvasView]; [self refresh];
        } catch(const std::exception& error) { [self showError:error]; }
    }];
}
- (void)animationAction:(id)sender {
    try {
        if([sender tag]<0) self.state->callbacks.onInput("park");
        else self.state->callbacks.onAnimationAction(platform::animationControls().at([sender tag]).command);
        [self.window makeFirstResponder:self.canvasView];[self refresh];
    } catch(const std::exception& error) { [self showError:error]; }
}
- (void)curveAction:(id)sender {
    try {
        auto& cb=self.state->callbacks;const auto st=cb.curveState();
        const NSInteger tag=[sender tag];std::string command;
        if(tag==1) command="bezier";
        else if(tag==2) command="bspline";
        else if(tag==9) command="done";
        else if(tag==10) command="undo";
        else if(tag==11) command="cancel";
        else if(tag==14) command="select";
        else if(tag==12) {[self.window makeFirstResponder:self.curveDegree];return;}
        else if(tag==13) {[self.window makeFirstResponder:self.curveX];return;}
        else if(tag==3||tag==7||tag==8) {
            std::string value=tag==3?self.curveDegree.stringValue.UTF8String:std::to_string(st.degree+(tag==7?-1:1));
            command=(st.creating?"degree ":"setdegree "+std::to_string(st.id)+" ")+value;
        } else if(tag==4) command="setcp "+std::to_string(st.id)+" "+std::to_string(st.point)+" "+self.curveX.stringValue.UTF8String+" "+self.curveY.stringValue.UTF8String;
        else if(tag==5) command="delcp "+std::to_string(st.id)+" "+std::to_string(st.point);
        else if(tag==6) command=st.showControls?"controls off":"controls on";
        if(!command.empty()&&cb.onInput) cb.onInput(command);
        [self.window makeFirstResponder:self.canvasView];[self refresh];
    } catch(const std::exception& e) {[self showError:e];}
}
- (void)windowDidResignKey:(NSNotification*)notification {
    (void)notification;
    if(self.state && self.state->callbacks.onPointerCancel) self.state->callbacks.onPointerCancel();
    [self refresh];
}
- (void)joinContours:(id)sender {
    (void)sender;
    try {self.state->callbacks.onJoin();[self.window makeFirstResponder:self.canvasView];[self refresh];}
    catch(const std::exception& e) {[self showError:e];}
}
- (void)scaleInput:(id)sender {
    (void)sender;
    NSAlert* alert=[NSAlert new]; alert.messageText=@"输入比例";
    alert.informativeText=@"倍数：1 保持不变，大于 1 放大，小于 1 缩小；可输入正数或负数，支持小数。\n默认参考点为图形重心。";
    NSView* form=[[NSView alloc] initWithFrame:NSMakeRect(0,0,280,64)];
    NSMutableArray<NSTextField*>* fields=[NSMutableArray new];
    for(int i=0;i<2;++i) {
        NSTextField* label=[NSTextField labelWithString:i==0?@"水平比例 sx":@"垂直比例 sy"];
        label.frame=NSMakeRect(0,34-i*32,100,24); [form addSubview:label];
        NSTextField* field=[[NSTextField alloc] initWithFrame:NSMakeRect(105,32-i*32,175,26)];
        field.stringValue=@"1"; field.accessibilityLabel=label.stringValue;
        [form addSubview:field]; [fields addObject:field];
    }
    fields[0].nextKeyView=fields[1];
    alert.accessoryView=form; [alert addButtonWithTitle:@"确定"]; [alert addButtonWithTitle:@"取消"];
    [alert.window makeFirstResponder:fields[0]];
    [self presentStyleAlert:alert fields:fields kind:4];
}
- (void)scalePivot:(id)sender {
    (void)sender;
    NSAlert* alert=[NSAlert new]; alert.messageText=@"参考点放缩";
    alert.informativeText=@"输入比例后确定，再到画布单击参考点。\n移动鼠标可预览；Esc 或右键取消。";
    NSView* form=[[NSView alloc] initWithFrame:NSMakeRect(0,0,280,64)];
    NSMutableArray<NSTextField*>* fields=[NSMutableArray new];
    for(int i=0;i<2;++i) {
        NSTextField* label=[NSTextField labelWithString:i==0?@"水平比例 sx":@"垂直比例 sy"];
        label.frame=NSMakeRect(0,34-i*32,100,24); [form addSubview:label];
        NSTextField* field=[[NSTextField alloc] initWithFrame:NSMakeRect(105,32-i*32,175,26)];
        field.stringValue=@"1"; field.accessibilityLabel=label.stringValue;
        [form addSubview:field]; [fields addObject:field];
    }
    fields[0].nextKeyView=fields[1];
    alert.accessoryView=form; [alert addButtonWithTitle:@"确定"]; [alert addButtonWithTitle:@"取消"];
    [alert.window makeFirstResponder:fields[0]];
    [self presentStyleAlert:alert fields:fields kind:5];
}
- (void)rotateInput:(id)sender {
    (void)sender;
    NSAlert* alert=[NSAlert new]; alert.messageText=@"输入角度";
    alert.informativeText=@"单位：度，逆时针为正；可输入负数和小数。\n默认参考点为图形重心。";
    NSView* form=[[NSView alloc] initWithFrame:NSMakeRect(0,0,280,32)];
    NSTextField* label=[NSTextField labelWithString:@"旋转角度（度）"];
    label.frame=NSMakeRect(0,4,100,24); [form addSubview:label];
    NSTextField* field=[[NSTextField alloc] initWithFrame:NSMakeRect(105,2,175,26)];
    field.stringValue=@"90"; field.accessibilityLabel=label.stringValue;
    [form addSubview:field];
    alert.accessoryView=form; [alert addButtonWithTitle:@"确定"]; [alert addButtonWithTitle:@"取消"];
    [alert.window makeFirstResponder:field];
    [self presentStyleAlert:alert fields:@[field] kind:6];
}
- (void)rotatePivot:(id)sender {
    (void)sender;
    NSAlert* alert=[NSAlert new]; alert.messageText=@"参考点旋转";
    alert.informativeText=@"单位：度，逆时针为正；可输入负数和小数。\n确定后在画布单击参考点，移动鼠标预览，Esc 或右键取消。";
    NSView* form=[[NSView alloc] initWithFrame:NSMakeRect(0,0,280,32)];
    NSTextField* label=[NSTextField labelWithString:@"旋转角度（度）"];
    label.frame=NSMakeRect(0,4,100,24); [form addSubview:label];
    NSTextField* field=[[NSTextField alloc] initWithFrame:NSMakeRect(105,2,175,26)];
    field.stringValue=@"90"; field.accessibilityLabel=label.stringValue;
    [form addSubview:field];
    alert.accessoryView=form; [alert addButtonWithTitle:@"确定"]; [alert addButtonWithTitle:@"取消"];
    [alert.window makeFirstResponder:field];
    [self presentStyleAlert:alert fields:@[field] kind:7];
}
- (BOOL)validateMenuItem:(NSMenuItem*)item {
    if(!self.state || self.state->stopped || !self.state->callbacks.documentState) return NO;
    if(self.window.attachedSheet) return NO;
    const auto state=self.state->callbacks.documentState();
    const bool animating=self.state->callbacks.animationState&&self.state->callbacks.animationState().active;
    if(animating && (item.action==@selector(curveAction:) || item.action==@selector(saveDocument:) || item.action==@selector(saveDocumentAs:))) return NO;
    if(item.action==@selector(curveAction:)) {
        const auto c=self.state->callbacks.curveState();
        if(item.tag==9) return c.canFinish;
        if(item.tag==10) return c.creating&&c.count>0;
        if(item.tag==11) return c.creating||c.dragging;
        if(item.tag==12) return c.visible&&c.spline;
        if(item.tag==13) return c.id&&c.point>=0;
        if(item.tag==5) return c.canDelete;
        if(item.tag==14) return c.id!=0;
        if(item.tag==6) item.state=c.showControls?NSControlStateValueOn:NSControlStateValueOff;
        return YES;
    }
    if(item.action==@selector(joinContours:)) return state.canJoin && bool(self.state->callbacks.onJoin);
    if(item.action==@selector(translateInput:)) return state.canTransform && bool(self.state->callbacks.onTranslate);
    if(item.action==@selector(translateTo:)) return state.canTransform && bool(self.state->callbacks.onTranslateTo);
    if(item.action==@selector(scaleInput:) || item.action==@selector(scalePivot:))
        return state.canTransform && bool(self.state->callbacks.onScale);
    if(item.action==@selector(rotateInput:) || item.action==@selector(rotatePivot:))
        return state.canTransform && bool(self.state->callbacks.onRotate);
    if(state.transformActive && (item.action==@selector(widthPreset:) || item.action==@selector(customWidth:)
        || item.action==@selector(strokePreset:) || item.action==@selector(fillPreset:)
        || item.action==@selector(customColor:) || item.action==@selector(lineStyle:))) return NO;
    if(item.action==@selector(undoDocument:)) {
        if([self.window.firstResponder isKindOfClass:NSTextView.class]) {item.title=@"撤销文本编辑";return self.window.firstResponder.undoManager.canUndo;}
        item.title=state.canUndo?[@"撤销 " stringByAppendingString:[NSString stringWithUTF8String:state.undoLabel.c_str()]]:@"撤销";
        return state.canUndo;
    }
    if(item.action==@selector(redoDocument:)) {
        if([self.window.firstResponder isKindOfClass:NSTextView.class]) {item.title=@"重做文本编辑";return self.window.firstResponder.undoManager.canRedo;}
        item.title=state.canRedo?[@"重做 " stringByAppendingString:[NSString stringWithUTF8String:state.redoLabel.c_str()]]:@"重做";
        return state.canRedo;
    }
    if(item.action==@selector(widthPreset:)) item.state=!state.mixedWidth && item.tag==state.stroke.width?NSControlStateValueOn:NSControlStateValueOff;
    if(item.action==@selector(lineStyle:)) item.state=!state.mixedLineStyle && item.tag==(state.stroke.lineStyle==graphics::LineStyle::Solid?0:1)?NSControlStateValueOn:NSControlStateValueOff;
    if(item.action==@selector(strokePreset:) || item.action==@selector(fillPreset:)) {
        const auto c=item.action==@selector(fillPreset:)?state.fillColor:state.stroke.color;
        const bool mixed=item.action==@selector(fillPreset:)?state.mixedFill:state.mixedColor;
        item.state=!mixed && item.tag==((int(c.red)<<16)|(int(c.green)<<8)|int(c.blue))?NSControlStateValueOn:NSControlStateValueOff;
    }
    return YES;
}
- (void)installMenus {
    NSMenu* bar=[NSMenu new];
    const auto submenu=[&](NSMenu* parent,NSString* title) {
        NSMenuItem* item=[[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
        item.submenu=[[NSMenu alloc] initWithTitle:title]; [parent addItem:item]; return item.submenu;
    };
    const auto add=[&](NSMenu* parent,NSString* title,SEL action,NSString* key,BOOL shift=NO) {
        NSMenuItem* item=[[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:key];
        item.target=self; item.keyEquivalentModifierMask=NSEventModifierFlagCommand|(shift?NSEventModifierFlagShift:0);
        [parent addItem:item]; return item;
    };
    NSMenu* app=submenu(bar,@"图形学实验");
    NSMenuItem* quit=add(app,@"退出图形学实验",@selector(terminate:),@"q"); quit.target=NSApp;
    NSMenu* file=submenu(bar,@"文件");
    add(file,@"新建",@selector(newDocument:),@"n"); add(file,@"打开…",@selector(openDocument:),@"o");
    [file addItem:NSMenuItem.separatorItem];
    add(file,@"保存",@selector(saveDocument:),@"s"); add(file,@"另存为…",@selector(saveDocumentAs:),@"s",YES);
    [file addItem:NSMenuItem.separatorItem]; add(file,@"关闭",@selector(closeDocument:),@"w");
    NSMenu* edit=submenu(bar,@"编辑");
    add(edit,@"撤销",@selector(undoDocument:),@"z"); add(edit,@"重做",@selector(redoDocument:),@"z",YES);
    [edit addItem:NSMenuItem.separatorItem];
    add(edit,@"剪切",@selector(cut:),@"x").target=nil;
    add(edit,@"拷贝",@selector(copy:),@"c").target=nil;
    add(edit,@"粘贴",@selector(paste:),@"v").target=nil;
    add(edit,@"全选",@selector(selectAll:),@"a").target=nil;
    NSMenu* style=submenu(bar,@"样式");
    NSArray<NSString*>* names=@[@"黑色",@"红色",@"绿色",@"蓝色",@"橙色",@"紫色",@"白色"];
    const int colors[]={0x000000,0xDC2828,0x209050,0x2864DC,0xEF8A20,0x9040B0,0xFFFFFF};
    for(int fill=0;fill<2;++fill) {
        NSMenu* palette=submenu(style,fill?@"填充颜色":@"描边颜色");
        for(NSUInteger i=0;i<names.count;++i) {
            auto item=add(palette,names[i],fill?@selector(fillPreset:):@selector(strokePreset:),@""); item.tag=colors[i];
        }
        [palette addItem:NSMenuItem.separatorItem]; add(palette,@"自定义颜色…",@selector(customColor:),@"").tag=fill;
    }
    NSMenu* widths=submenu(style,@"线宽");
    for(int width:{1,2,3,5,8,10,20}) add(widths,[NSString stringWithFormat:@"%d 像素",width],@selector(widthPreset:),@"").tag=width;
    [widths addItem:NSMenuItem.separatorItem]; add(widths,@"自定义线宽…",@selector(customWidth:),@"");
    NSMenu* lines=submenu(style,@"线样式");
    add(lines,@"实线",@selector(lineStyle:),@"").tag=0; add(lines,@"虚线",@selector(lineStyle:),@"").tag=1;
    NSMenu* transforms=submenu(bar,@"变换");
    NSMenu* translation=submenu(transforms,@"平移");
    add(translation,@"输入位移…",@selector(translateInput:),@"");
    add(translation,@"参考点移至…",@selector(translateTo:),@"");
    NSMenu* scale=submenu(transforms,@"放缩");
    add(scale,@"输入比例…",@selector(scaleInput:),@"");
    add(scale,@"参考点放缩…",@selector(scalePivot:),@"");
    NSMenu* rotation=submenu(transforms,@"旋转");
    add(rotation,@"输入角度…",@selector(rotateInput:),@"");
    add(rotation,@"参考点旋转…",@selector(rotatePivot:),@"");
    [transforms addItem:NSMenuItem.separatorItem];
    add(transforms,@"轮廓点拼接…",@selector(joinContours:),@"");
    NSMenu* curves=submenu(bar,@"曲线");
    add(curves,@"新建 Bézier 曲线",@selector(curveAction:),@"").tag=1;
    add(curves,@"新建 B 样条曲线",@selector(curveAction:),@"").tag=2;
    [curves addItem:NSMenuItem.separatorItem];
    add(curves,@"完成当前曲线",@selector(curveAction:),@"").tag=9;
    add(curves,@"撤回最后一个控制点",@selector(curveAction:),@"").tag=10;
    add(curves,@"取消当前绘制",@selector(curveAction:),@"").tag=11;
    [curves addItem:NSMenuItem.separatorItem];
    add(curves,@"编辑选中曲线的控制点",@selector(curveAction:),@"").tag=14;
    add(curves,@"设置 B 样条次数…",@selector(curveAction:),@"").tag=12;
    add(curves,@"设置控制点坐标…",@selector(curveAction:),@"").tag=13;
    add(curves,@"删除选中控制点",@selector(curveAction:),@"").tag=5;
    add(curves,@"显示控制折线",@selector(curveAction:),@"").tag=6;
    NSApp.mainMenu=bar;
}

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
    if (cb.documentState) {
        const auto document = cb.documentState();
        NSString* path = document.path.empty()?nil:[NSString stringWithUTF8String:document.path.c_str()];
        self.window.title = [NSString stringWithFormat:@"%@%@ — %@",path?path.lastPathComponent:@"未命名",
            document.dirty?@" · 未保存":@"",self.window.title];
        self.window.documentEdited = document.dirty;
        self.window.representedFilename = path?path:@"";
    }
    if (cb.selectedTool) {
        const int selected = cb.selectedTool();
        for (std::size_t i = 0; i < cb.tools.size(); ++i) {
            if (cb.tools[i].id != selected) continue;
            if (self.toolList.selectedRow != static_cast<NSInteger>(i)) {
                [self.toolList selectRowIndexes:[NSIndexSet indexSetWithIndex:i] byExtendingSelection:NO];
                [self.toolList scrollRowToVisible:i];
            }
            self.instructions.stringValue = nativeString(cb.tools[i].label + L"\n\n" + cb.tools[i].instruction);
            break;
        }
    }
    if(cb.instruction) {
        const auto current=cb.instruction();
        if(!current.empty()) self.instructions.stringValue=nativeString(current);
    }
    if(cb.animationState) {
        const auto a=cb.animationState();
        for(NSView* v in self.curveViews)v.hidden=a.active;
        for(NSView* v in self.animationViews)v.hidden=!a.active;
        self.animationInfo.stringValue=nativeString(a.status);
        for(NSButton* b in self.animationButtons) {
            if(b.tag==0)b.title=a.playing?@"暂停":@"播放";
            if(b.tag==5)b.title=a.guides?@"隐藏辅助线":@"显示辅助线";
            if(b.tag==8)b.title=a.night?@"切换日间":@"切换夜间";
            if(b.tag==9)b.title=a.road?@"结束道路编辑":@"编辑道路";
        }
    }
    if(cb.curveState) {
        const auto st=cb.curveState();
        self.curveInfo.stringValue=st.visible?[NSString stringWithFormat:@"%@ · %d 次 · %d 个点%@",st.spline?@"B 样条":@"Bézier",st.degree,st.count,st.point>=0?[NSString stringWithFormat:@"\n当前 P%d",st.point]:@""]:@"曲线参数\n选择曲线工具或已有曲线";
        self.curveError.stringValue=[NSString stringWithUTF8String:st.message.c_str()];
        BOOL editing=[self.window.firstResponder isKindOfClass:NSTextView.class];
        if(!editing) {
            self.curveDegree.stringValue=[NSString stringWithFormat:@"%d",st.degree];
            self.curveX.stringValue=st.point>=0?[NSString stringWithFormat:@"%.12g",st.position.x]:@"";
            self.curveY.stringValue=st.point>=0?[NSString stringWithFormat:@"%.12g",st.position.y]:@"";
        }
        self.curveDegree.enabled=st.visible&&st.spline;
        self.curveX.enabled=self.curveY.enabled=st.id&&st.point>=0;
        for(NSButton* b in self.curveButtons) {
            switch(b.tag) {
                case 3:case 7:case 8:b.enabled=st.visible&&st.spline;break;
                case 4:b.enabled=st.id&&st.point>=0;break;
                case 5:b.enabled=st.canDelete;break;
                case 9:b.enabled=st.canFinish;break;
                case 10:b.enabled=st.creating&&st.count>0;break;
                case 11:b.enabled=st.creating||st.dragging;break;
                case 6:b.state=st.showControls?NSControlStateValueOn:NSControlStateValueOff;break;
            }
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
    const auto now=std::chrono::steady_clock::now();
    const double dt=std::chrono::duration<double>(now-self.state->lastTick).count();self.state->lastTick=now;
    if (self.state->stopped || self.window.attachedSheet || NSApp.modalWindow) return;
    try {
        auto& state = *self.state;
        bool changed = state.callbacks.onTick && state.callbacks.onTick(dt);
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
    [self.window performClose:nil];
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
        window.acceptsMouseMovedEvents = YES;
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
            NSMakeRect(12, 52, kSidebarWidth - 24, 196)];
        scroll.hasVerticalScroller = YES;
        NSTableView* list = [[NSTableView alloc] initWithFrame:scroll.bounds];
        NSTableColumn* column = [[NSTableColumn alloc] initWithIdentifier:@"tool"];
        column.width = kSidebarWidth - 40;
        [list addTableColumn:column];
        list.headerView = nil;
        list.rowHeight = 28;
        list.allowsEmptySelection = NO;
        list.allowsMultipleSelection = NO;
        list.dataSource = controller;
        list.delegate = controller;
        list.accessibilityLabel = @"绘图工具";
        controller.toolList = list;
        scroll.documentView = list;
        [view addSubview:scroll];
        const auto label=[&](NSString* text,int x,int y,int w,int h) {
            NSTextField* field=[NSTextField wrappingLabelWithString:text];field.frame=NSMakeRect(x,y,w,h);
            field.font=[NSFont systemFontOfSize:12];[view addSubview:field];return field;
        };
        const auto field=[&](NSString* placeholder,int x,int y,int w) {
            NSTextField* f=[[NSTextField alloc] initWithFrame:NSMakeRect(x,y,w,24)];f.placeholderString=placeholder;
            f.font=[NSFont systemFontOfSize:12];[view addSubview:f];return f;
        };
        controller.curveButtons=[NSMutableArray new];
        const auto button=[&](NSString* text,int tag,int x,int y,int w) {
            NSButton* b=[NSButton buttonWithTitle:text target:controller action:@selector(curveAction:)];
            b.tag=tag;b.frame=NSMakeRect(x,y,w,28);b.font=[NSFont systemFontOfSize:12];
            [view addSubview:b];[controller.curveButtons addObject:b];return b;
        };
        controller.curveInfo=label(@"",16,258,208,38);
        label(@"次数",16,302,34,24);
        controller.curveDegree=field(@"次数",54,299,50);
        button(@"−",7,108,297,30);button(@"+",8,138,297,30);button(@"应用",3,172,297,54);
        label(@"X",16,339,16,22);controller.curveX=field(@"画布 X",34,335,80);
        label(@"Y",122,339,16,22);controller.curveY=field(@"画布 Y",140,335,84);
        controller.curveX.nextKeyView=controller.curveY;
        controller.curveDegree.target=controller;controller.curveDegree.action=@selector(curveAction:);controller.curveDegree.tag=3;
        for(NSTextField* f in @[controller.curveX,controller.curveY]) {f.target=controller;f.action=@selector(curveAction:);f.tag=4;}
        button(@"应用坐标",4,12,370,104);button(@"删除控制点",5,120,370,108);
        auto controls=button(@"显示控制折线",6,16,407,200);[controls setButtonType:NSButtonTypeSwitch];
        button(@"完成",9,12,443,68);button(@"撤回点",10,82,443,76);button(@"取消",11,160,443,68);
        controller.curveError=label(@"",16,476,208,32);controller.curveError.textColor=NSColor.systemRedColor;
        controller.instructions=label(@"",16,515,208,80);

        NSMutableArray<NSView*>* curveViews=[NSMutableArray new];
        for(NSView* child in view.subviews)if(child.frame.origin.y>=258 && child.frame.origin.y<510)[curveViews addObject:child];
        controller.curveViews=curveViews;
        controller.animationViews=[NSMutableArray new];controller.animationButtons=[NSMutableArray new];
        controller.animationInfo=label(@"",16,258,208,38);
        [controller.animationViews addObject:controller.animationInfo];
        const auto& animationControls=platform::animationControls();
        for(std::size_t i=0;i<animationControls.size();++i) {
            NSButton* b=[NSButton buttonWithTitle:nativeString(animationControls[i].label) target:controller action:@selector(animationAction:)];
            b.tag=i;b.frame=NSMakeRect(12+(i%2)*110,300+(i/2)*33,106,28);b.font=[NSFont systemFontOfSize:12];
            [view addSubview:b];[controller.animationViews addObject:b];[controller.animationButtons addObject:b];
        }
        heading.frame=NSMakeRect(16,16,125,28);
        NSButton* animationEntry=[NSButton buttonWithTitle:@"动画演示" target:controller action:@selector(animationAction:)];
        animationEntry.tag=-1;animationEntry.frame=NSMakeRect(142,16,86,28);[view addSubview:animationEntry];

        [controller installMenus];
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
        window.delegate = nil; app.delegate = nil; app.mainMenu = nil;
        view.state = nullptr;
        [window close];
        if (state.error) std::rethrow_exception(state.error);
    }
}
} // namespace platform
