// SPDX-License-Identifier: MIT
// macOS can switch the built-in trackpad off while a mouse is connected, but takes the receiver of
// a Logitech Spotlight for a mouse. This keeps that option on only while there is a real mouse.
// It only looks at which devices are there and opens none of them, so it needs no permission.
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDManager.h>
#include <cstdio>
#include <cstring>
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;

static int Num(IOHIDDeviceRef d, const char* key) {
  CFStringRef k = CFStringCreateWithCString(nullptr, key, kCFStringEncodingUTF8);
  CFTypeRef n = IOHIDDeviceGetProperty(d, k);
  CFRelease(k);
  int v = 0;
  if (n && CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)n, kCFNumberIntType, &v);
  if (n && CFGetTypeID(n) == CFBooleanGetTypeID()) v = CFBooleanGetValue((CFBooleanRef)n);
  return v;
}
static bool Spotlight(int vid, int pid) {
  return vid == 0x046D && (pid == 0xC548 || pid == 0xC53E || pid == 0xB506 || pid == 0xB503);
}
static IOHIDManagerRef manager;
static int RealMice(bool print) {
  int real = 0;
  CFSetRef set = IOHIDManagerCopyDevices(manager);
  if (!set) return 0;
  const CFIndex n = CFSetGetCount(set);
  auto* d = new const void*[size_t(n)];
  CFSetGetValues(set, d);
  for (CFIndex i = 0; i < n; i++) {
    auto dev = (IOHIDDeviceRef)d[i];
    const int vid = Num(dev, kIOHIDVendorIDKey), pid = Num(dev, kIOHIDProductIDKey);
    const bool builtIn = Num(dev, "Built-In") != 0;
    const bool counts = !builtIn && !Spotlight(vid, pid);
    if (counts) real++;
    if (print) {
      char name[128] = "", tr[64] = "";
      auto p = (CFStringRef)IOHIDDeviceGetProperty(dev, CFSTR(kIOHIDProductKey));
      auto t = (CFStringRef)IOHIDDeviceGetProperty(dev, CFSTR(kIOHIDTransportKey));
      if (p) CFStringGetCString(p, name, sizeof name, kCFStringEncodingUTF8);
      if (t) CFStringGetCString(t, tr, sizeof tr, kCFStringEncodingUTF8);
      printf("%04X:%04X  %-36s %-10s built-in %d  %s\n", vid, pid, name, tr, builtIn, counts ? "REAL MOUSE" : "ignored");
    }
  }
  delete[] d;
  CFRelease(set);
  return real;
}
static const CFStringRef kDomains[] = {CFSTR("com.apple.AppleMultitouchTrackpad"),
                                       CFSTR("com.apple.driver.AppleBluetoothMultitouch.trackpad")};
static void Set(bool stop) {
  bool changed = false;
  for (CFStringRef dom : kDomains) {
    CFPreferencesAppSynchronize(dom);
    Boolean valid = false;
    const CFIndex now = CFPreferencesGetAppIntegerValue(CFSTR("USBMouseStopsTrackpad"), dom, &valid);
    if (valid && (now != 0) == stop) continue;
    const int v = stop;
    CFNumberRef num = CFNumberCreate(nullptr, kCFNumberIntType, &v);
    CFPreferencesSetAppValue(CFSTR("USBMouseStopsTrackpad"), num, dom);
    CFRelease(num);
    CFPreferencesAppSynchronize(dom);
    changed = true;
  }
  if (!changed) return;
  char path[] = "/System/Library/PrivateFrameworks/SystemAdministration.framework/Resources/activateSettings", u[] = "-u";
  char* argv[] = {path, u, nullptr};
  pid_t pid;
  int st = 0;
  if (!posix_spawn(&pid, path, nullptr, nullptr, argv, environ)) waitpid(pid, &st, 0);
}
static void Later(CFRunLoopTimerRef, void*) { Set(RealMice(false) > 0); }
// A device brings several interfaces: decide once, shortly after the last of them.
static void Changed(void*, IOReturn, void*, IOHIDDeviceRef) {
  static CFRunLoopTimerRef timer;
  if (timer) { CFRunLoopTimerInvalidate(timer); CFRelease(timer); }
  timer = CFRunLoopTimerCreate(nullptr, CFAbsoluteTimeGetCurrent() + 1, 0, 0, 0, Later, nullptr);
  CFRunLoopAddTimer(CFRunLoopGetCurrent(), timer, kCFRunLoopDefaultMode);
}
int main(int argc, char** argv) {
  manager = IOHIDManagerCreate(kCFAllocatorDefault, 0);
  const int page = 1, usage = 2;  // a mouse, wherever in the device
  CFNumberRef a = CFNumberCreate(nullptr, kCFNumberIntType, &page), b = CFNumberCreate(nullptr, kCFNumberIntType, &usage);
  const void *k[] = {CFSTR(kIOHIDDeviceUsagePageKey), CFSTR(kIOHIDDeviceUsageKey)}, *v[] = {a, b};
  CFDictionaryRef m = CFDictionaryCreate(nullptr, k, v, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  IOHIDManagerSetDeviceMatching(manager, m);
  if (argc > 1 && !strcmp(argv[1], "--check")) { printf("real mice: %d\n", RealMice(true)); return 0; }
  if (argc > 2 && !strcmp(argv[1], "--set")) { Set(argv[2][0] == 49); return 0; }
  IOHIDManagerRegisterDeviceMatchingCallback(manager, Changed, nullptr);
  IOHIDManagerRegisterDeviceRemovalCallback(manager, Changed, nullptr);
  IOHIDManagerScheduleWithRunLoop(manager, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
  Changed(nullptr, 0, nullptr, nullptr);
  CFRunLoopRun();
}
