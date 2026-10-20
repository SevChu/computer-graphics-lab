#import <XCTest/XCTest.h>

@interface GraphicsLabTests : XCTestCase
@end

@implementation GraphicsLabTests
- (void)runExecutable:(NSString*)name {
    NSURL* products = [[NSBundle bundleForClass:self.class].bundleURL URLByDeletingLastPathComponent];
    NSURL* executable = [products URLByAppendingPathComponent:name];
    NSString* log = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    XCTAssertTrue([[NSFileManager defaultManager] createFileAtPath:log contents:nil attributes:nil]);
    NSFileHandle* output = [NSFileHandle fileHandleForWritingAtPath:log];
    NSTask* task = [NSTask new];
    task.executableURL = executable;
    task.standardInput = [NSFileHandle fileHandleWithNullDevice];
    task.standardOutput = output;
    task.standardError = output;
    XCTestExpectation* finished = [self expectationWithDescription:name];
    task.terminationHandler = ^(NSTask* process) { (void)process; [finished fulfill]; };
    NSError* error = nil;
    BOOL launched = [task launchAndReturnError:&error];
    if (launched) {
        [self waitForExpectations:@[finished] timeout:60];
        if (task.running) [task terminate];
        [task waitUntilExit];
    } else {
        [finished fulfill];
        [self waitForExpectations:@[finished] timeout:1];
    }
    [output closeFile];
    NSString* text = [NSString stringWithContentsOfFile:log encoding:NSUTF8StringEncoding error:nil];
    [[NSFileManager defaultManager] removeItemAtPath:log error:nil];
    XCTAssertTrue(launched, @"Unable to launch %@: %@", executable.path, error);
    if (launched) {
        XCTAssertEqual(task.terminationReason, NSTaskTerminationReasonExit, @"%@ crashed: %@", name, text);
        XCTAssertEqual(task.terminationStatus, 0, @"%@ failed:\n%@", name, text);
    }
}

- (void)test_application_flow_test { [self runExecutable:@"application_flow_test"]; }
- (void)test_arc3_tool_test { [self runExecutable:@"arc3_tool_test"]; }
- (void)test_arc_by_endpoints_test { [self runExecutable:@"arc_by_endpoints_test"]; }
- (void)test_arc_tool_test { [self runExecutable:@"arc_tool_test"]; }
- (void)test_document_test { [self runExecutable:@"document_test"]; }
- (void)test_curve_test { [self runExecutable:@"curve_test"]; }
- (void)test_scene_test { [self runExecutable:@"scene_test"]; }
- (void)test_canvas_test { [self runExecutable:@"canvas_test"]; }
- (void)test_clip_line_test { [self runExecutable:@"clip_line_test"]; }
- (void)test_line_tool_test { [self runExecutable:@"line_tool_test"]; }
- (void)test_polygon_test { [self runExecutable:@"polygon_test"]; }
- (void)test_rasterize_arc_test { [self runExecutable:@"rasterize_arc_test"]; }
- (void)test_rasterize_line_test { [self runExecutable:@"rasterize_line_test"]; }
- (void)test_rasterize_stroke_test { [self runExecutable:@"rasterize_stroke_test"]; }
- (void)test_scan_convert_polygon_test { [self runExecutable:@"scan_convert_polygon_test"]; }
- (void)test_scanline_fill_test { [self runExecutable:@"scanline_fill_test"]; }
@end
