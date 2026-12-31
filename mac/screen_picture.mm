// SPDX-License-Identifier: MIT
#import "screen_picture.h"

#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <IOSurface/IOSurface.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

// What macOS sends while the lens is live. It comes on a queue of its own.
API_AVAILABLE(macos(14.0))
@interface FLFollower : NSObject <SCStreamOutput, SCStreamDelegate>
@property(nonatomic, strong) SCStream* stream;
@property(nonatomic, copy) void (^frame)(id surface);  // main thread
@property(nonatomic) BOOL ended;                       // main thread
@end

@implementation FLFollower {
  id _shown, _before;  // these buffers are on the screen: ScreenCaptureKit must not draw into them again
}
- (void)stream:(SCStream*)stream didOutputSampleBuffer:(CMSampleBufferRef)sample ofType:(SCStreamOutputType)type {
  CVPixelBufferRef px = CMSampleBufferGetImageBuffer(sample);  // none if nothing has changed
  IOSurfaceRef surface = px ? CVPixelBufferGetIOSurface(px) : nullptr;
  if (!surface) return;
  id keep = (__bridge id)px;
  id what = (__bridge id)surface;
  dispatch_async(dispatch_get_main_queue(), ^{
    if (self.ended) return;
    self->_before = self->_shown;
    self->_shown = keep;
    self.frame(what);
  });
}
- (void)stream:(SCStream*)stream didStopWithError:(NSError*)e {
  dispatch_async(dispatch_get_main_queue(), ^{
    if (!self.ended) Log("magnifier: no longer live (%s %ld)", e.domain.UTF8String ?: "", long(e.code));
    self.ended = YES;
  });
}
@end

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

namespace {
id g_follower = nil;  // FLFollower
int g_follows = 0;

API_AVAILABLE(macos(14.0))
void Begin(CGDirectDisplayID display, CGSize px, std::vector<uint32_t> own, bool fresh, int number, void (^frame)(id)) {
  if (number != g_follows) return;  // over before it began
  SCContentFilter* filter = g_content ? Filter(g_content, display, own, !fresh) : nil;
  if (!filter) {
    if (!fresh)
      LookUp(^(SCShareableContent* c) {
        if (c) Begin(display, px, own, true, number, frame);
      });
    return;
  }
  SCStreamConfiguration* how = [[Kit(@"SCStreamConfiguration") alloc] init];
  how.width = size_t(px.width);
  how.height = size_t(px.height);
  how.showsCursor = NO;
  how.captureResolution = SCCaptureResolutionBest;
  how.pixelFormat = kCVPixelFormatType_32BGRA;
  how.minimumFrameInterval = CMTime{1, 60, kCMTimeFlags_Valid, 0};
  how.queueDepth = 6;
  FLFollower* f = [[FLFollower alloc] init];
  f.frame = frame;
  f.stream = [(SCStream*)[Kit(@"SCStream") alloc] initWithFilter:filter configuration:how delegate:f];
  NSError* e = nil;
  if (![f.stream addStreamOutput:f type:SCStreamOutputTypeScreen sampleHandlerQueue:Work() error:&e]) {
    Log("magnifier: not live (%s %ld)", e.domain.UTF8String ?: "", long(e.code));
    return;
  }
  g_follower = f;
  const double start = NowMs();
  [f.stream startCaptureWithCompletionHandler:^(NSError* e) {
    dispatch_async(dispatch_get_main_queue(), ^{
      if (e) Log("magnifier: not live (%s %ld)", e.domain.UTF8String ?: "", long(e.code)), f.ended = YES;
      else Log("magnifier: live after %.0f ms", NowMs() - start);
    });
  }];
}
}  // namespace

bool Following() {
  if (@available(macOS 14.0, *)) return g_follower && !((FLFollower*)g_follower).ended;
  return false;
}

void Follow(const Order& order, void (^frame)(id)) {
  Unfollow();
  if (standIn || !MayRecord()) return;
  if (@available(macOS 14.0, *)) {
    const auto display = CGDirectDisplayID([order.screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue]);
    const NSSize size = order.screen.frame.size;
    const double scale = order.screen.backingScaleFactor;
    Begin(display, CGSizeMake(std::lround(size.width * scale), std::lround(size.height * scale)), order.own, false, g_follows, frame);
  }
}

void Unfollow() {
  ++g_follows;
  if (!g_follower) return;
  if (@available(macOS 14.0, *)) {
    FLFollower* f = g_follower;
    f.ended = YES;
    [f.stream stopCaptureWithCompletionHandler:^(NSError*) {
      (void)f;  // stays until it has stopped
    }];
  }
  g_follower = nil;
}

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

id Compose(id surface, const std::vector<InkPiece>& ink) {
  IOSurfaceRef from = (__bridge IOSurfaceRef)surface;
  if (!from || IOSurfaceLock(from, kIOSurfaceLockReadOnly, nullptr) != kIOReturnSuccess) return nil;
  const size_t w = IOSurfaceGetWidth(from), h = IOSurfaceGetHeight(from), row = IOSurfaceGetBytesPerRow(from);
  CGColorSpaceRef space = nullptr;
  if (CFTypeRef named = IOSurfaceCopyValue(from, CFSTR("IOSurfaceColorSpace"))) {
    if (CFGetTypeID(named) == CFStringGetTypeID()) space = CGColorSpaceCreateWithName((CFStringRef)named);
    else space = CGColorSpaceCreateWithPropertyList(named);
    CFRelease(named);
  }
  if (!space) space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGDataProviderRef data = CGDataProviderCreateWithData(nullptr, IOSurfaceGetBaseAddress(from), row * h, nullptr);
  CGImageRef image = CGImageCreate(w, h, 8, 32, row, space, CGBitmapInfo(uint32_t(kCGImageAlphaNoneSkipFirst) | uint32_t(kCGBitmapByteOrder32Little)),
                                   data, nullptr, false, kCGRenderingIntentDefault);
  id made = image ? Compose(image, ink) : nil;
  CGImageRelease(image);
  CGDataProviderRelease(data);
  CGColorSpaceRelease(space);
  IOSurfaceUnlock(from, kIOSurfaceLockReadOnly, nullptr);
  return made;
}

slide::Gray Brightness(id surface, const SlideRect& part, int wide) {
  IOSurfaceRef from = (__bridge IOSurfaceRef)surface;
  if (!from || IOSurfaceLock(from, kIOSurfaceLockReadOnly, nullptr) != kIOReturnSuccess) return {};
  const int w = int(IOSurfaceGetWidth(from)), h = int(IOSurfaceGetHeight(from));
  const size_t row = IOSurfaceGetBytesPerRow(from);
  const auto* px = static_cast<const uint8_t*>(IOSurfaceGetBaseAddress(from));
  const int x0 = Clamp(int(std::lround(part.x * w)), 0, w), x1 = Clamp(int(std::lround((part.x + part.w) * w)), x0, w);
  const int y0 = Clamp(int(std::lround(part.y * h)), 0, h), y1 = Clamp(int(std::lround((part.y + part.h) * h)), y0, h);
  const int every = std::max(1, (x1 - x0 + wide - 1) / std::max(wide, 1));  // the mean of so many by so many
  slide::Gray g((x1 - x0) / every, (y1 - y0) / every);
  for (int y = 0; y < g.h; ++y)
    for (int x = 0; x < g.w; ++x) {
      int sum = 0;
      for (int j = 0; j < every; ++j) {
        const uint8_t* p = px + size_t(y0 + y * every + j) * row + size_t(x0 + x * every) * 4;
        for (int i = 0; i < every; ++i, p += 4) sum += (p[2] * 77 + p[1] * 151 + p[0] * 28) >> 8;  // BGRA
      }
      g.At(x, y) = uint8_t(sum / (every * every));
    }
  IOSurfaceUnlock(from, kIOSurfaceLockReadOnly, nullptr);
  return g;
}
}  // namespace screenpicture
