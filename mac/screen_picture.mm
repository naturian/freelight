// SPDX-License-Identifier: MIT
#import "screen_picture.h"

#import <CoreVideo/CoreVideo.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

namespace screenpicture {
namespace {
// Not linked but loaded when it is needed: macOS 12.0 does not have it yet, and most people never use
// the magnifier.
Class Kit(NSString* name) {
  static const bool loaded = [[NSBundle bundleWithPath:@"/System/Library/Frameworks/ScreenCaptureKit.framework"] load];
  return loaded ? NSClassFromString(name) : nil;
}

dispatch_queue_t Work() { return dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0); }

id g_content = nil;  // SCShareableContent: the screens, programs and windows there are
bool g_asked = false;  // for it, since it was last forgotten

// On the main thread, nil if it did not work.
API_AVAILABLE(macos(14.0))
void LookUp(void (^then)(SCShareableContent*)) {
  dispatch_async(Work(), ^{
    const double start = NowMs();
    Class kit = Kit(@"SCShareableContent");
    void (^came)(SCShareableContent*, NSError*) = ^(SCShareableContent* c, NSError* e) {
      dispatch_async(dispatch_get_main_queue(), ^{
        if (c) Log("magnifier: looked up the screens in %.0f ms", NowMs() - start);
        else Log("magnifier: no list of the screens (%s %ld)", e.domain.UTF8String ?: "", long(e.code));
        g_content = c;
        then(c);
      });
    };
    if (kit) [kit getShareableContentExcludingDesktopWindows:NO onScreenWindowsOnly:NO completionHandler:came];
    else came(nil, nil);
  });
}

// What to capture; nil if this list does not know about the screen, us or one of our windows yet.
API_AVAILABLE(macos(14.0))
SCContentFilter* Filter(SCShareableContent* c, CGDirectDisplayID display, const std::vector<uint32_t>& own, bool strict) {
  SCDisplay* screen = nil;
  for (SCDisplay* d in c.displays)
    if (d.displayID == display) screen = d;
  SCRunningApplication* us = nil;
  for (SCRunningApplication* a in c.applications)
    if (a.processID == getpid()) us = a;
  NSMutableArray<SCWindow*>* keep = [NSMutableArray array];
  for (SCWindow* w in c.windows)
    if (std::find(own.begin(), own.end(), w.windowID) != own.end()) [keep addObject:w];
  if (!screen || (strict && (!us || keep.count < own.size()))) return nil;
  return [(SCContentFilter*)[Kit(@"SCContentFilter") alloc] initWithDisplay:screen
                                                      excludingApplications:us ? @[ us ] : @[]
                                                           exceptingWindows:keep];
}

// The new list may still not know us. Then nothing of ours has ever been shown, or macOS hides it:
// better a picture with too much in it than none.
API_AVAILABLE(macos(14.0))
void Shoot(CGDirectDisplayID display, CGSize px, std::vector<uint32_t> own, bool fresh, void (^done)(CGImageRef)) {
  SCContentFilter* filter = g_content ? Filter(g_content, display, own, !fresh) : nil;
  void (^again)(void) = ^{
    LookUp(^(SCShareableContent* c) {
      if (c) Shoot(display, px, own, true, done);
      else done(nullptr);
    });
  };
  if (!filter) return fresh ? done(nullptr) : again();
  SCStreamConfiguration* how = [[Kit(@"SCStreamConfiguration") alloc] init];
  how.width = size_t(px.width);
  how.height = size_t(px.height);
  how.showsCursor = NO;
  how.captureResolution = SCCaptureResolutionBest;
  [Kit(@"SCScreenshotManager") captureImageWithFilter:filter
                                        configuration:how
                                    completionHandler:^(CGImageRef image, NSError* e) {
                                      if (image) return done(image);
                                      Log("magnifier: no picture (%s %ld)", e.domain.UTF8String ?: "", long(e.code));
                                      if (fresh) return done(nullptr);
                                      dispatch_async(dispatch_get_main_queue(), again);  // the list may be too old
                                    }];
}

// Before macOS 14. Everything below the window of the effects, which is above everything else.
CGImageRef OldPicture(CGDirectDisplayID display, uint32_t effects) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  return CGWindowListCreateImage(CGDisplayBounds(display),
                                 effects ? kCGWindowListOptionOnScreenBelowWindow : kCGWindowListOptionOnScreenOnly,
                                 effects, kCGWindowImageBestResolution);
#pragma clang diagnostic pop
}
}  // namespace

void (*standIn)(const Order&, void (^)(id)) = nullptr;

// Asking takes some milliseconds. Once allowed it stays so: macOS ends us when the user takes it back.
bool MayRecord() {
  static bool yes = false;
  return standIn || yes || (yes = CGPreflightScreenCaptureAccess());
}

bool Prepared() { return g_asked || g_content || !MayRecord(); }

void Forget() {
  g_content = nil;
  g_asked = false;
}

void Prepare() {
  if (Prepared() || standIn) return;
  g_asked = true;  // should it fail, the next lens tries again
  if (@available(macOS 14.0, *)) LookUp(^(SCShareableContent*) {});
}

void Take(const Order& order, void (^done)(id)) {
  if (standIn) return standIn(order, done);
  const double start = NowMs();
  const auto display = CGDirectDisplayID([order.screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue]);
  const NSSize size = order.screen.frame.size;
  const double scale = order.screen.backingScaleFactor;
  const std::vector<InkPiece> ink = order.ink;
  void (^came)(CGImageRef) = ^(CGImageRef image) {  // on any thread
    const double shot = NowMs();
    CGImageRetain(image);
    dispatch_async(Work(), ^{
      id surface = image ? Compose(image, ink) : nil;
      CGImageRelease(image);
      const double end = NowMs();
      dispatch_async(dispatch_get_main_queue(), ^{
        if (surface) Log("magnifier: picture after %.0f ms (%.0f ms to prepare it)", NowMs() - start, end - shot);
        done(surface);
      });
    });
  };
  if (!MayRecord()) return came(nullptr);
  if (@available(macOS 14.0, *)) {
    Shoot(display, CGSizeMake(std::lround(size.width * scale), std::lround(size.height * scale)), order.own, false, came);
  } else {
    const uint32_t effects = order.effects;
    dispatch_async(Work(), ^{
      CGImageRef image = OldPicture(display, effects);
      came(image);
      CGImageRelease(image);
    });
  }
}

// An IOSurface is handed to the GPU as it is. With a CGImage the main thread would have to copy the
// whole screen in the frame that shows the lens.
id Compose(CGImageRef image, const std::vector<InkPiece>& ink) {
  const size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
  CVPixelBufferRef buffer = nullptr;
  NSDictionary* how = @{(__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{}, (__bridge NSString*)kCVPixelBufferMetalCompatibilityKey : @YES};
  if (CVPixelBufferCreate(nullptr, w, h, kCVPixelFormatType_32BGRA, (__bridge CFDictionaryRef)how, &buffer) != kCVReturnSuccess)
    return nil;
  // In the colours of the screen, so that nothing has to be converted and the lens looks like the slide.
  CGColorSpaceRef space = CGImageGetColorSpace(image);
  if (space && CGColorSpaceGetModel(space) == kCGColorSpaceModelRGB && CGColorSpaceSupportsOutput(space)) CGColorSpaceRetain(space);
  else space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CVPixelBufferLockBaseAddress(buffer, 0);
  CGContextRef c = CGBitmapContextCreate(CVPixelBufferGetBaseAddress(buffer), w, h, 8, CVPixelBufferGetBytesPerRow(buffer), space,
                                         uint32_t(kCGImageAlphaPremultipliedFirst) | uint32_t(kCGBitmapByteOrder32Little));
  if (c) {
    CGContextSetInterpolationQuality(c, kCGInterpolationNone);
    CGContextSetBlendMode(c, kCGBlendModeCopy);
    CGContextDrawImage(c, CGRectMake(0, 0, CGFloat(w), CGFloat(h)), image);
    CGContextSetBlendMode(c, kCGBlendModeNormal);
    for (const InkPiece& p : ink)
      CGContextDrawImage(c, CGRectMake(p.x, double(h) - p.y - p.h, p.w, p.h), (__bridge CGImageRef)p.image);
    CGContextRelease(c);
  }
  CVPixelBufferUnlockBaseAddress(buffer, 0);
  CVBufferSetAttachment(buffer, kCVImageBufferCGColorSpaceKey, space, kCVAttachmentMode_ShouldPropagate);
  CGColorSpaceRelease(space);
  id surface = c ? (__bridge id)CVPixelBufferGetIOSurface(buffer) : nil;
  CVPixelBufferRelease(buffer);
  return surface;
}
}  // namespace screenpicture
