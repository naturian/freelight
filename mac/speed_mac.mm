// SPDX-License-Identifier: MIT
#include "speed_mac.h"

#include "../src/common.h"

#import <Foundation/Foundation.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <IOKit/hidsystem/IOHIDEventSystemClient.h>
#include <IOKit/hidsystem/IOHIDServiceClient.h>

namespace macspeed {
namespace {
// The ten steps of the slider in System Settings.
constexpr double kSteps[] = {0, .125, .5, .6875, .875, 1, 1.5, 2, 2.5, 3};
constexpr int kLast = 9;
const CFStringRef kSpeed = CFSTR("HIDMouseAcceleration");  // kIOHIDMouseAccelerationTypeKey, times 65536
NSString* const kMarker = @"PointerSpeedChanged";

struct Changed {
  IOHIDEventSystemClientRef client;  // without it the pointer refuses to be set back
  IOHIDServiceClientRef pointer;
  int before;
};
std::vector<Changed> g_changed;
int g_level = -1;  // held right now with this one

bool Number(IOHIDServiceClientRef s, CFStringRef key, int* v) {
  const CFTypeRef n = IOHIDServiceClientCopyProperty(s, key);
  const bool ok = n && CFGetTypeID(n) == CFNumberGetTypeID() && CFNumberGetValue(CFNumberRef(n), kCFNumberIntType, v);
  if (n) CFRelease(n);
  return ok;
}

bool Set(IOHIDServiceClientRef s, int v) {
  const CFNumberRef n = CFNumberCreate(nullptr, kCFNumberIntType, &v);
  const bool ok = IOHIDServiceClientSetProperty(s, kSpeed, n);
  CFRelease(n);
  return ok;
}

// The pointers of the remotes and their receivers, with the speed each has now. Looked up afresh every
// time: a receiver may have been plugged in meanwhile.
void EachPointer(const std::function<void(IOHIDEventSystemClientRef, IOHIDServiceClientRef, int)>& found) {
  const IOHIDEventSystemClientRef client = IOHIDEventSystemClientCreateSimpleClient(kCFAllocatorDefault);
  if (!client) return;
  if (const CFArrayRef all = IOHIDEventSystemClientCopyServices(client)) {
    for (CFIndex i = 0; i < CFArrayGetCount(all); ++i) {
      const auto s = IOHIDServiceClientRef(const_cast<void*>(CFArrayGetValueAtIndex(all, i)));
      int vid = 0, pid = 0, speed = 0;
      if (!IOHIDServiceClientConformsTo(s, 1, 2) || !Number(s, CFSTR(kIOHIDVendorIDKey), &vid) || vid != 0x046D ||
          !Number(s, CFSTR(kIOHIDProductIDKey), &pid) || !Number(s, kSpeed, &speed))
        continue;
      if (pid == 0xC548 || pid == 0xC53E || pid == 0xB506 || pid == 0xB503) found(client, s, speed);
    }
    CFRelease(all);
  }
  CFRelease(client);
}
}  // namespace

double Tracking(double system, int level) {
  int at = 0;
  for (int i = 1; i <= kLast; ++i)
    if (std::fabs(kSteps[i] - system) < std::fabs(kSteps[at] - system)) at = i;
  const int want = at + Clamp(level, 0, 9) - 4;
  if (want == at) return system;
  if (want <= 0) return std::min(system, 0.);  // below 0 there is no acceleration at all, and nothing slower
  return want <= kLast ? kSteps[want] : kSteps[kLast] + .75 * (want - kLast);  // the slider ends, macOS does not
}

void Hold(int level) {
  if (level == g_level) return;
  Release();
  g_level = level;
  if (level == 4) return;
  EachPointer([level](IOHIDEventSystemClientRef client, IOHIDServiceClientRef s, int before) {
    const int now = int(std::lround(Tracking(before / 65536., level) * 65536));
    if (now == before) return;
    if (g_changed.empty()) [NSUserDefaults.standardUserDefaults setBool:YES forKey:kMarker];
    const bool ok = Set(s, now);
    static int told = -1;
    if (told != level || !ok)
      Log("pointer: speed %.3f instead of %.3f while the button is held%s", now / 65536., before / 65536., ok ? "" : ": refused");
    told = level;
    if (ok)
      g_changed.push_back({IOHIDEventSystemClientRef(const_cast<void*>(CFRetain(client))),
                           IOHIDServiceClientRef(const_cast<void*>(CFRetain(s))), before});
  });
}

void Release() {
  g_level = -1;
  if (g_changed.empty()) return;
  for (const Changed& c : g_changed) {
    int now = 0;  // no answer: the receiver is gone, and its speed with it
    if (Number(c.pointer, kSpeed, &now) && (!Set(c.pointer, c.before) || !Number(c.pointer, kSpeed, &now) || now != c.before))
      Log("pointer: speed %.3f could not be put back, it is %.3f", c.before / 65536., now / 65536.);
    CFRelease(c.pointer);
    CFRelease(c.client);
  }
  g_changed.clear();
  [NSUserDefaults.standardUserDefaults removeObjectForKey:kMarker];
}

// What we changed stays until the receiver is unplugged. The user's own speed is in the settings.
void RepairAfterCrash() {
  NSUserDefaults* store = NSUserDefaults.standardUserDefaults;
  if (![store boolForKey:kMarker]) return;
  [store removeObjectForKey:kMarker];
  const id own = [store objectForKey:@"com.apple.mouse.scaling"];  // from the domain of all programs
  const double speed = [own respondsToSelector:@selector(doubleValue)] ? [own doubleValue] : kSteps[4];
  EachPointer([speed](IOHIDEventSystemClientRef, IOHIDServiceClientRef s, int) { Set(s, int(std::lround(speed * 65536))); });
  Log("pointer: put back the speed a previous run left changed");
}
}  // namespace macspeed
