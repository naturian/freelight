// SPDX-License-Identifier: MIT
#include "other_x11.h"

#include "../linux/uinput_device.h"
#include "../src/report.h"
#include "desktop.h"

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <X11/keysym.h>

namespace x11 {
Whose WhoseDevice(const std::string& name, uint16_t vendor, uint16_t product) {
  if (vendor == VirtualDevice::kVendor || name.compare(0, 10, "Freelight ") == 0) return Whose::Ours;
  return SourceOf(vendor, product) == Source::Other ? Whose::Others : Whose::Remote;
}

bool PointerOf(int button, bool down, PointerReport* r) {
  *r = PointerReport();
  if (button == 1) (down ? r->leftDown : r->leftUp) = true;
  else if ((button == 4 || button == 5) && down) r->wheel = true;
  else return false;
  return true;
}
}  // namespace x11

bool OtherX11::Start(Display* d, int opcode, DesktopHost& host) {
  if (opcode < 0) return false;
  d_ = d;
  opcode_ = opcode;
  host_ = &host;
  devices_.clear();
  unsigned char all[XIMaskLen(XI_LASTEVENT)] = {};
  XISetMask(all, XI_HierarchyChanged);
  XIEventMask changes{XIAllDevices, sizeof all, all};
  XISelectEvents(d_, DefaultRootWindow(d_), &changes, 1);
  motion_ = true;
  Motion(false);
  return true;
}

void OtherX11::Motion(bool on) {
  if (!d_ || on == motion_) return;
  motion_ = on;
  unsigned char m[XIMaskLen(XI_LASTEVENT)] = {};
  for (const int e : {XI_RawKeyPress, XI_RawKeyRelease, XI_RawButtonPress, XI_RawButtonRelease}) XISetMask(m, e);
  if (on) XISetMask(m, XI_RawMotion);
  XIEventMask mask{XIAllMasterDevices, sizeof m, m};
  XISelectEvents(d_, DefaultRootWindow(d_), &mask, 1);
}

// Asked once for each device. Its number goes to another one after it was unplugged, but we are told of that before.
x11::Whose OtherX11::Of(int device) {
  const auto known = devices_.find(device);
  if (known != devices_.end()) return known->second;
  std::string name;
  uint32_t id[2] = {};
  int n = 0;
  if (XIDeviceInfo* i = XIQueryDevice(d_, device, &n)) {
    if (n > 0 && i->name) name = i->name;
    XIFreeDeviceInfo(i);
  }
  Atom type = 0;
  int format = 0;
  unsigned long items = 0, left = 0;
  unsigned char* data = nullptr;
  if (XIGetProperty(d_, device, XInternAtom(d_, "Device Product ID", False), 0, 2, False, XA_INTEGER, &type, &format, &items, &left, &data) == Success && data) {
    if (format == 32 && items == 2) memcpy(id, data, sizeof id);  // unlike elsewhere really 32 bits each
    XFree(data);
  }
  const x11::Whose w = x11::WhoseDevice(name, uint16_t(id[0]), uint16_t(id[1]));
  if (devices_.size() > 200) devices_.clear();
  return devices_[device] = w;
}

// Esc also where the layout has put it (Caps Lock as Esc). B and W are where the layout has them, the rest by its place.
uint16_t OtherX11::Key(int code) {
  if (code < 8) return 0;
  if (XkbKeycodeToKeysym(d_, KeyCode(code), 0, 0) == XK_Escape) return VK_ESCAPE;
  if (layoutStale_ && NowMs() - layoutAt_ > 3000) {
    layout_ = KeyLayout::OfSession();
    layoutAt_ = NowMs();
    layoutStale_ = false;
  }
  return CodeToVk(uint16_t(code - 8), [this](char c) { return layout_.Find(c); });
}

bool OtherX11::Handle(XEvent& e) {
  if (!d_ || e.type != GenericEvent || e.xcookie.extension != opcode_ || !XGetEventData(d_, &e.xcookie)) return false;
  const int what = e.xcookie.evtype;
  if (what == XI_HierarchyChanged) {
    devices_.clear();
  } else if (what == XI_RawMotion) {
    if (onMotion) onMotion();
  } else if (what >= XI_RawKeyPress && what <= XI_RawButtonRelease && !(locked && locked())) {
    const auto* r = static_cast<const XIRawEvent*>(e.xcookie.data);
    const x11::Whose whose = Of(r->sourceid);
    PointerReport p;
    if (what == XI_RawKeyPress || what == XI_RawKeyRelease) {
      const uint16_t vk = whose == x11::Whose::Ours ? uint16_t(0) : Key(r->detail);
      if (vk && (whose == x11::Whose::Others || vk == VK_ESCAPE)) host_->OtherKey(vk, what == XI_RawKeyPress);
    } else if (whose == x11::Whose::Others && x11::PointerOf(r->detail, what == XI_RawButtonPress, &p)) {
      if (!(p.leftUp && onOwnWindow && onOwnWindow())) host_->OtherPointer(p);
    }
  }
  XFreeEventData(d_, &e.xcookie);
  return true;
}
