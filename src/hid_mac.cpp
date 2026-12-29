// SPDX-License-Identifier: MIT
// macOS: talks to the remotes through IOKit. As on Linux, one device carries all report types of
// an interface, so the collections come from its report descriptor.
// macOS guards devices that can type ("Input Monitoring" in the privacy settings). The receivers
// have an interface of their own for HID++ that is free; over Bluetooth everything is one device.
#ifdef __APPLE__
#include "hid.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/hid/IOHIDLib.h>
#include <IOKit/hidsystem/IOHIDLib.h>

#include <condition_variable>
#include <map>

namespace {
struct Open {
  IOHIDDeviceRef dev = nullptr;
  CFRunLoopRef loop = nullptr;  // of the reader thread; held, because that may end before Close
  std::vector<uint8_t> buf;
  std::mutex m;
  std::condition_variable cv;
  bool ready = false, gone = false;
};

int Number(IOHIDDeviceRef d, CFStringRef key) {
  int v = 0;
  const auto n = static_cast<CFNumberRef>(IOHIDDeviceGetProperty(d, key));
  if (n && CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue(n, kCFNumberIntType, &v);
  return v;
}

std::wstring Text(IOHIDDeviceRef d, CFStringRef key) {
  char b[256] = {};
  const auto s = static_cast<CFStringRef>(IOHIDDeviceGetProperty(d, key));
  if (s && CFGetTypeID(s) == CFStringGetTypeID()) CFStringGetCString(s, b, sizeof b, kCFStringEncodingUTF8);
  return Widen(b);
}

uint64_t EntryId(io_service_t s) {
  uint64_t id = 0;
  IORegistryEntryGetRegistryEntryID(s, &id);
  return id;
}

// All HID devices of a vendor (0 = all). The caller releases them.
std::vector<IOHIDDeviceRef> Devices(uint16_t vid) {
  std::vector<IOHIDDeviceRef> out;
  CFMutableDictionaryRef match = IOServiceMatching(kIOHIDDeviceKey);
  if (vid && match) {
    const int v = vid;
    CFNumberRef n = CFNumberCreate(nullptr, kCFNumberIntType, &v);
    CFDictionarySetValue(match, CFSTR(kIOHIDVendorIDKey), n);
    CFRelease(n);
  }
  io_iterator_t it = 0;
  if (!match || IOServiceGetMatchingServices(MACH_PORT_NULL, match, &it) != KERN_SUCCESS) return out;  // releases match
  while (const io_service_t s = IOIteratorNext(it)) {
    if (IOHIDDeviceRef d = IOHIDDeviceCreate(kCFAllocatorDefault, s)) out.push_back(d);
    IOObjectRelease(s);
  }
  IOObjectRelease(it);
  return out;
}

// Mice, keyboards and touch pads are what macOS guards.
bool Guarded(IOHIDDeviceRef d) {
  const auto desc = static_cast<CFDataRef>(IOHIDDeviceGetProperty(d, CFSTR(kIOHIDReportDescriptorKey)));
  if (!desc || CFGetTypeID(desc) != CFDataGetTypeID()) return false;
  for (const HidInfo& h : ParseReportDescriptor(CFDataGetBytePtr(desc), size_t(CFDataGetLength(desc))))
    if ((h.usagePage == 0x01 && (h.usage == 1 || h.usage == 2 || h.usage == 6 || h.usage == 7)) || h.usagePage == 0x0D)
      return true;
  return false;
}

// Is this another answer than last time? There is a new try every few seconds.
bool News(const std::wstring& path, IOReturn r) {
  static std::mutex m;
  static std::map<std::wstring, IOReturn> last;
  std::lock_guard<std::mutex> lk(m);
  IOReturn& l = last[path];  // 0 = success
  const bool news = l != r;
  l = r;
  return news;
}

void OnReport(void* ctx, IOReturn result, void*, IOHIDReportType, uint32_t id, uint8_t* report, CFIndex n);
void OnRemoved(void* ctx, IOReturn, void*) {
  auto* o = static_cast<Open*>(ctx);
  o->gone = true;
  CFRunLoopStop(CFRunLoopGetCurrent());
}
}  // namespace

uint64_t HidPresence() {
  uint64_t h = 1469598103934665603u;
  CFMutableDictionaryRef match = IOServiceMatching(kIOHIDDeviceKey);
  io_iterator_t it = 0;
  if (!match || IOServiceGetMatchingServices(MACH_PORT_NULL, match, &it) != KERN_SUCCESS) return 1;
  while (const io_service_t s = IOIteratorNext(it)) {
    h = (h ^ EntryId(s)) * 1099511628211u;
    IOObjectRelease(s);
  }
  IOObjectRelease(it);
  return h ? h : 1;
}

std::vector<HidInfo> EnumerateHid(uint16_t vid, bool readStrings) {
  std::vector<HidInfo> out;
  for (IOHIDDeviceRef d : Devices(vid)) {
    const auto desc = static_cast<CFDataRef>(IOHIDDeviceGetProperty(d, CFSTR(kIOHIDReportDescriptorKey)));
    if (desc && CFGetTypeID(desc) == CFDataGetTypeID()) {
      int col = 0;
      for (HidInfo& h : ParseReportDescriptor(CFDataGetBytePtr(desc), size_t(CFDataGetLength(desc)))) {
        char path[64];
        snprintf(path, sizeof path, "io:%llx&col%02x", (unsigned long long)EntryId(IOHIDDeviceGetService(d)), ++col);
        h.path = Widen(path);
        h.vid = uint16_t(Number(d, CFSTR(kIOHIDVendorIDKey)));
        h.pid = uint16_t(Number(d, CFSTR(kIOHIDProductIDKey)));
        if (readStrings) h.product = Text(d, CFSTR(kIOHIDProductKey));
        out.push_back(h);
      }
    }
    CFRelease(d);
  }
  return out;
}

bool HidChannel::Open(const HidInfo& info, ReportFn onReport, GoneFn onGone) {
  Close();
  unsigned long long id = 0;
  if (sscanf(Narrow(info.path).c_str(), "io:%llx", &id) != 1) return false;
  const io_service_t s = IOServiceGetMatchingService(MACH_PORT_NULL, IORegistryEntryIDMatching(id));
  if (!s) return false;
  auto o = std::make_unique<::Open>();
  o->dev = IOHIDDeviceCreate(kCFAllocatorDefault, s);
  IOObjectRelease(s);
  if (!o->dev) return false;
  // Without the permission not even a try: macOS would ask the user, and this call would wait for
  // the answer. When to ask is up to the app; the next try after it will do.
  const bool allowed = !Guarded(o->dev) || IOHIDCheckAccess(kIOHIDRequestTypeListenEvent) == kIOHIDAccessTypeGranted;
  const IOReturn r = allowed ? IOHIDDeviceOpen(o->dev, kIOHIDOptionsTypeNone) : kIOReturnNotPermitted;
  const bool news = News(info.path, r);
  if (r != kIOReturnSuccess) {
    if (news) Log("hid: cannot open %s (0x%08X)%s", Narrow(info.path).c_str(), unsigned(r),
        r == kIOReturnNotPermitted ? ": allow Freelight under Privacy & Security, Input Monitoring" : "");
    CFRelease(o->dev);
    return false;
  }
  o->buf.resize(size_t(std::max(Number(o->dev, CFSTR(kIOHIDMaxInputReportSizeKey)), 64)));
  ::Open* open = o.release();
  h_ = open;
  info_ = info;
  onReport_ = std::move(onReport);
  onGone_ = std::move(onGone);
  closing_ = false;
  reader_ = std::thread([this] { ReaderLoop(); });
  std::unique_lock<std::mutex> lk(open->m);  // the first answer must not be missed
  open->cv.wait(lk, [open] { return open->ready; });
  return true;
}

namespace {
struct Reader {
  ::Open* open;
  const HidInfo* info;
  const HidChannel::ReportFn* report;
};
void OnReport(void* ctx, IOReturn result, void*, IOHIDReportType, uint32_t id, uint8_t* report, CFIndex n) {
  const auto* r = static_cast<Reader*>(ctx);
  if (result != kIOReturnSuccess || n <= 0) return;
  if (r->info->reportId && id != r->info->reportId) return;
  if (*r->report) (*r->report)(report, size_t(n));  // numbered reports begin with their number
}
}  // namespace

void HidChannel::ReaderLoop() {
  auto* o = static_cast<::Open*>(h_);
  Reader r{o, &info_, &onReport_};
  const CFRunLoopRef loop = CFRunLoopGetCurrent();
  IOHIDDeviceRegisterInputReportCallback(o->dev, o->buf.data(), CFIndex(o->buf.size()), OnReport, &r);
  IOHIDDeviceRegisterRemovalCallback(o->dev, OnRemoved, o);
  IOHIDDeviceScheduleWithRunLoop(o->dev, loop, kCFRunLoopDefaultMode);
  {
    std::lock_guard<std::mutex> lk(o->m);
    o->loop = CFRunLoopRef(CFRetain(loop));
    o->ready = true;
  }
  o->cv.notify_all();
  // In slices: a stop that comes just before the loop starts would otherwise be lost.
  while (!closing_ && !o->gone) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.5, false);
  IOHIDDeviceUnscheduleFromRunLoop(o->dev, loop, kCFRunLoopDefaultMode);
  IOHIDDeviceRegisterInputReportCallback(o->dev, o->buf.data(), CFIndex(o->buf.size()), nullptr, nullptr);
  IOHIDDeviceRegisterRemovalCallback(o->dev, nullptr, nullptr);
  if (o->gone && !closing_ && onGone_) onGone_();
}

void HidChannel::Close() {
  if (h_ == INVALID_HANDLE_VALUE) return;
  auto* o = static_cast<::Open*>(h_);
  closing_ = true;
  CFRunLoopStop(o->loop);
  if (reader_.joinable()) reader_.join();
  CFRelease(o->loop);
  std::lock_guard<std::mutex> lk(writeMutex_);
  IOHIDDeviceClose(o->dev, kIOHIDOptionsTypeNone);
  CFRelease(o->dev);
  delete o;
  h_ = INVALID_HANDLE_VALUE;
}

bool HidChannel::Write(const uint8_t* data, size_t len) {
  std::lock_guard<std::mutex> lk(writeMutex_);
  if (h_ == INVALID_HANDLE_VALUE || info_.outLen == 0) return false;
  std::vector<uint8_t> b(info_.outLen, 0);
  memcpy(b.data(), data, std::min<size_t>(len, b.size()));
  return IOHIDDeviceSetReport(static_cast<::Open*>(h_)->dev, kIOHIDReportTypeOutput, b[0], b.data(),
                              CFIndex(b.size())) == kIOReturnSuccess;
}
#endif
