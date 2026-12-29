// SPDX-License-Identifier: MIT
#include "input_mac.h"

#import <ApplicationServices/ApplicationServices.h>
#import <Foundation/Foundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/hid/IOHIDLib.h>
#include <IOKit/hidsystem/IOHIDLib.h>

#include <memory>

#include "keys_mac.h"
#include "layout_mac.h"

namespace {
int Number(IOHIDDeviceRef d, CFStringRef key) {
  int v = 0;
  const auto n = static_cast<CFNumberRef>(IOHIDDeviceGetProperty(d, key));
  if (n && CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue(n, kCFNumberIntType, &v);
  return v;
}

// A mouse or keyboard of a remote.
struct Device {
  MacInput::Impl* owner = nullptr;
  uint64_t id = 0;
  IOHIDDeviceRef ref = nullptr;
  Source source = Source::Other;
  ReportDecoder decoder;
  std::vector<uint8_t> buf;
  bool open = false;
  bool refused = false;  // although we have the permission
  int tries = 0;
};
}  // namespace

struct MacInput::Impl {
  PointerFn pointer;
  KeyFn key;
  IONotificationPortRef port = nullptr;
  io_iterator_t arrivals = 0;
  std::map<uint64_t, std::unique_ptr<Device>> devices;
  CFMachPortRef tap = nullptr;
  CFRunLoopSourceRef tapSource = nullptr;
  bool tapRefused = false;
  int tapStops = 0;

  void Arrived(io_iterator_t it);
  void Open(Device& d);
  static void Close(Device& d);
  void Removed(uint64_t id);
  void StartTap();
  void StopTap();
  void OnTap(CGEventType type, CGEventRef e);

  static void OnReport(void* ctx, IOReturn result, void*, IOHIDReportType, uint32_t, uint8_t* report, CFIndex n);
  static void OnRemoved(void* ctx, IOReturn, void*) {
    auto* d = static_cast<Device*>(ctx);
    d->owner->Removed(d->id);
  }
  static CGEventRef TapCallback(CGEventTapProxy, CGEventType type, CGEventRef e, void* ctx) {
    static_cast<Impl*>(ctx)->OnTap(type, e);
    return e;
  }
};

bool MacInput::Allowed() { return IOHIDCheckAccess(kIOHIDRequestTypeListenEvent) == kIOHIDAccessTypeGranted; }
bool MacInput::Answered() { return IOHIDCheckAccess(kIOHIDRequestTypeListenEvent) != kIOHIDAccessTypeUnknown; }

// ------------------------------------------------------------------ the remotes, device by device
void MacInput::Impl::Arrived(io_iterator_t it) {
  while (const io_service_t s = IOIteratorNext(it)) {
    uint64_t id = 0;
    IORegistryEntryGetRegistryEntryID(s, &id);
    IOHIDDeviceRef ref = devices.count(id) ? nullptr : IOHIDDeviceCreate(kCFAllocatorDefault, s);
    IOObjectRelease(s);
    if (!ref) continue;
    auto d = std::make_unique<Device>();
    d->owner = this;
    d->id = id;
    d->ref = ref;
    const int vid = Number(ref, CFSTR(kIOHIDVendorIDKey)), pid = Number(ref, CFSTR(kIOHIDProductIDKey));
    d->source = SourceOf(uint16_t(vid), uint16_t(pid));
    const auto desc = static_cast<CFDataRef>(IOHIDDeviceGetProperty(ref, CFSTR(kIOHIDReportDescriptorKey)));
    if (d->source != Source::Other && desc && CFGetTypeID(desc) == CFDataGetTypeID())
      d->decoder = ReportDecoder(CFDataGetBytePtr(desc), size_t(CFDataGetLength(desc)));
    if (!d->decoder.HasMouse() && !d->decoder.HasKeys()) {
      CFRelease(ref);
      continue;
    }
    d->buf.resize(size_t(std::max(Number(ref, CFSTR(kIOHIDMaxInputReportSizeKey)), 64)));
    Log("input: %04X:%04X has%s%s", vid, pid, d->decoder.HasMouse() ? " a mouse" : "", d->decoder.HasKeys() ? " a keyboard" : "");
    Open(*d);
    devices[id] = std::move(d);
  }
}

void MacInput::Impl::Open(Device& d) {
  // Without the permission not even a try: macOS would ask the user each time.
  if (d.open || !Allowed()) return;
  const IOReturn r = IOHIDDeviceOpen(d.ref, kIOHIDOptionsTypeNone);
  d.refused = r == kIOReturnNotPermitted;
  if (r != kIOReturnSuccess) {
    if (d.tries++ == 0) Log("input: cannot open the device yet (0x%08X)", unsigned(r));
    return;
  }
  d.open = true;
  IOHIDDeviceRegisterInputReportCallback(d.ref, d.buf.data(), CFIndex(d.buf.size()), OnReport, &d);
  IOHIDDeviceRegisterRemovalCallback(d.ref, OnRemoved, &d);
  IOHIDDeviceScheduleWithRunLoop(d.ref, CFRunLoopGetMain(), kCFRunLoopCommonModes);
  Log("input: listening to a %s", d.decoder.HasMouse() ? "mouse" : "keyboard");
}

void MacInput::Impl::Close(Device& d) {
  if (d.open) {
    IOHIDDeviceUnscheduleFromRunLoop(d.ref, CFRunLoopGetMain(), kCFRunLoopCommonModes);
    IOHIDDeviceRegisterInputReportCallback(d.ref, d.buf.data(), CFIndex(d.buf.size()), nullptr, nullptr);
    IOHIDDeviceRegisterRemovalCallback(d.ref, nullptr, nullptr);
    IOHIDDeviceClose(d.ref, kIOHIDOptionsTypeNone);
  }
  d.open = false;
  if (d.ref) CFRelease(d.ref);
  d.ref = nullptr;
}

void MacInput::Impl::Removed(uint64_t id) {
  const auto it = devices.find(id);
  if (it == devices.end()) return;
  Log("input: a device went away");
  // This is a call of that very device: let it return first.
  Device* gone = it->second.release();
  devices.erase(it);
  gone->owner = nullptr;
  CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, ^{
    Close(*gone);
    delete gone;
  });
}

void MacInput::Impl::OnReport(void* ctx, IOReturn result, void*, IOHIDReportType type, uint32_t, uint8_t* report, CFIndex n) {
  auto* d = static_cast<Device*>(ctx);
  if (!d->owner || result != kIOReturnSuccess || type != kIOHIDReportTypeInput || n <= 0) return;
  Impl& me = *d->owner;
  PassOn(d->source, d->decoder, report, size_t(n), me.pointer, me.key);
}

void MacInput::PassOn(Source from, ReportDecoder& decoder, const uint8_t* report, size_t n, const PointerFn& pointer,
                      const KeyFn& key) {
  const ReportDecoder::Result r = decoder.Decode(report, n);
  if (r.mouse) pointer(from, r.pointer);
  for (const ReportDecoder::Key& k : r.keys)
    if (const uint16_t vk = UsageToVk(k.usage)) key(from, vk, k.down);
}

// ------------------------------------------------------------------ everything else
void MacInput::Impl::StartTap() {
  if (tap || !Allowed()) return;
  const CGEventMask what = CGEventMaskBit(kCGEventKeyDown) | CGEventMaskBit(kCGEventKeyUp) | CGEventMaskBit(kCGEventLeftMouseDown) |
                           CGEventMaskBit(kCGEventLeftMouseUp) | CGEventMaskBit(kCGEventScrollWheel);
  tap = CGEventTapCreate(kCGSessionEventTap, kCGTailAppendEventTap, kCGEventTapOptionListenOnly, what, TapCallback, this);
  if (!tap) {
    if (!tapRefused) Log("input: macOS does not let us see keys and clicks yet");
    tapRefused = true;
    return;
  }
  tapRefused = false;
  tapSource = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, tap, 0);
  CFRunLoopAddSource(CFRunLoopGetMain(), tapSource, kCFRunLoopCommonModes);
  CGEventTapEnable(tap, true);
  Log("input: listening to keys and clicks");
}

void MacInput::Impl::StopTap() {
  if (!tap) return;
  CGEventTapEnable(tap, false);
  CFRunLoopRemoveSource(CFRunLoopGetMain(), tapSource, kCFRunLoopCommonModes);
  CFMachPortInvalidate(tap);
  CFRelease(tapSource);
  CFRelease(tap);
  tapSource = nullptr;
  tap = nullptr;
}

void MacInput::Impl::OnTap(CGEventType type, CGEventRef e) {
  if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
    if (tapStops++ < 5) Log("input: macOS stopped the event tap, switching it on again");
    if (tap) CGEventTapEnable(tap, true);
    return;
  }
  // What we sent ourselves MacPlatform tells the engine, with the key it asked for.
  if (uintptr_t(CGEventGetIntegerValueField(e, kCGEventSourceUserData)) == FREELIGHT_KEY) return;
  PointerReport p;
  switch (type) {
    case kCGEventKeyDown:
    case kCGEventKeyUp: {
      // Only compared with the few keys the engine reacts to, then forgotten.
      const auto code = uint16_t(CGEventGetIntegerValueField(e, kCGKeyboardEventKeycode));
      uint16_t vk = KeyCodeToVk(code);
      for (const char c : {'B', 'W'}) {
        const LetterKey k = FindLetter(c);
        if (!vk && k.found && k.code == code) vk = uint16_t(c);
      }
      if (vk) key(Source::Other, vk, type == kCGEventKeyDown);
      return;
    }
    case kCGEventLeftMouseDown: p.leftDown = true; break;
    case kCGEventLeftMouseUp: p.leftUp = true; break;
    case kCGEventScrollWheel: p.wheel = true; break;
    default: return;
  }
  pointer(Source::Other, p);
}

// ------------------------------------------------------------------ from outside
void MacInput::Start(PointerFn pointer, KeyFn key) {
  if (impl_) return;
  impl_ = new Impl;
  impl_->pointer = std::move(pointer);
  impl_->key = std::move(key);
  Impl* me = impl_;
  impl_->StartTap();
  // Logitech's devices, those here now and those that come later.
  impl_->port = IONotificationPortCreate(MACH_PORT_NULL);
  CFRunLoopAddSource(CFRunLoopGetMain(), IONotificationPortGetRunLoopSource(impl_->port), kCFRunLoopCommonModes);
  CFMutableDictionaryRef match = IOServiceMatching(kIOHIDDeviceKey);
  const int vid = 0x046D;
  CFNumberRef n = CFNumberCreate(nullptr, kCFNumberIntType, &vid);
  CFDictionarySetValue(match, CFSTR(kIOHIDVendorIDKey), n);
  CFRelease(n);
  const kern_return_t r = IOServiceAddMatchingNotification(
      impl_->port, kIOMatchedNotification, match,
      [](void* ctx, io_iterator_t it) { static_cast<Impl*>(ctx)->Arrived(it); }, me, &impl_->arrivals);
  if (r == KERN_SUCCESS) me->Arrived(impl_->arrivals);  // also arms it
  else Log("input: cannot watch for devices (0x%08X)", unsigned(r));
}

void MacInput::Stop() {
  if (!impl_) return;
  impl_->StopTap();
  if (impl_->arrivals) IOObjectRelease(impl_->arrivals);
  if (impl_->port) IONotificationPortDestroy(impl_->port);
  for (auto& d : impl_->devices) impl_->Close(*d.second);
  delete impl_;
  impl_ = nullptr;
}

void MacInput::Check() {
  if (!impl_) return;
  impl_->StartTap();
  if (impl_->tap && !CGEventTapIsEnabled(impl_->tap)) CGEventTapEnable(impl_->tap, true);
  for (auto it = impl_->devices.begin(); it != impl_->devices.end();) {
    Device& d = *it->second;
    if (!d.open) {
      // One that was never opened does not tell when it goes.
      const io_service_t s = IOServiceGetMatchingService(MACH_PORT_NULL, IORegistryEntryIDMatching(d.id));
      if (!s) {
        impl_->Close(d);
        it = impl_->devices.erase(it);
        continue;
      }
      IOObjectRelease(s);
      impl_->Open(d);
    }
    ++it;
  }
}

bool MacInput::NeedsRestart() const {
  if (!impl_) return false;
  bool refused = impl_->tapRefused;
  for (const auto& d : impl_->devices) refused |= d.second->refused;
  return refused && Allowed();  // last: it takes some milliseconds
}

bool MacInput::HearsKeys() const { return impl_ && impl_->tap && CGEventTapIsEnabled(impl_->tap); }

bool MacInput::Hears(Source from) const {
  if (!impl_) return false;
  for (const auto& d : impl_->devices)
    if (d.second->open && d.second->source == from && d.second->decoder.HasMouse()) return true;
  return false;
}
