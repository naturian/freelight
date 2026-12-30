// SPDX-License-Identifier: MIT
// What can be known on X11 without a window of our own: which window fills which screen, which one has the keyboard,
// keys, clicks and motion of every device and which device it was. Prints changes only.
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/XKBlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/Xrandr.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
static Display* d;
static Window root;
static Atom A(const char* n) { return XInternAtom(d, n, False); }
static std::vector<unsigned long> Get(Window w, const char* n) {
  Atom t; int f; unsigned long c = 0, left; unsigned char* p = nullptr;
  std::vector<unsigned long> v;
  if (XGetWindowProperty(d, w, A(n), 0, 4096, False, AnyPropertyType, &t, &f, &c, &left, &p) == Success && p) {
    if (f == 32) v.assign((unsigned long*)p, (unsigned long*)p + c);
    XFree(p);
  }
  return v;
}
static std::string Str(Window w, const char* n) {
  Atom t; int f; unsigned long c = 0, left; unsigned char* p = nullptr;
  std::string s;
  if (XGetWindowProperty(d, w, A(n), 0, 4096, False, AnyPropertyType, &t, &f, &c, &left, &p) == Success && p) { s.assign((char*)p, c); XFree(p); }
  for (char& ch : s) if (!ch) ch = '/';
  return s;
}
static std::string Look() {
  std::string out;
  int n = 0;
  XRRMonitorInfo* m = XRRGetMonitors(d, root, True, &n);
  auto act = Get(root, "_NET_ACTIVE_WINDOW");
  for (Window w : Get(root, "_NET_CLIENT_LIST_STACKING")) {
    XSelectInput(d, w, PropertyChangeMask | StructureNotifyMask);
    XWindowAttributes a;
    if (!XGetWindowAttributes(d, w, &a)) continue;
    int x, y; Window c;
    XTranslateCoordinates(d, w, root, 0, 0, &x, &y, &c);
    bool full = false;
    for (unsigned long s : Get(w, "_NET_WM_STATE")) full |= s == A("_NET_WM_STATE_FULLSCREEN");
    int fills = -1;
    for (int i = 0; i < n; ++i)
      if (x <= m[i].x && y <= m[i].y && x + a.width >= m[i].x + m[i].width && y + a.height >= m[i].y + m[i].height) fills = i;
    auto pid = Get(w, "_NET_WM_PID");
    char b[600];
    snprintf(b, sizeof b, "  %s%s class=%s title=%s pid=%lu %dx%d+%d+%d fullscreen=%d fills-screen=%d viewable=%d\n",
             !act.empty() && act[0] == w ? "[KEYS] " : "", "", Str(w, "WM_CLASS").c_str(), Str(w, "_NET_WM_NAME").c_str(), pid.empty() ? 0 : pid[0],
             a.width, a.height, x, y, full, fills, a.map_state == IsViewable);
    out += b;
  }
  XRRFreeMonitors(m);
  return out;
}
int main() {
  d = XOpenDisplay(nullptr);
  XSetErrorHandler([](Display*, XErrorEvent*) { return 0; });
  root = DefaultRootWindow(d);
  int xi, ev, er, ma = 2, mi = 2;
  XQueryExtension(d, "XInputExtension", &xi, &ev, &er);
  XIQueryVersion(d, &ma, &mi);
  int n;
  XIDeviceInfo* di = XIQueryDevice(d, XIAllDevices, &n);
  for (int i = 0; i < n; ++i) printf("DEVICE %d use %d %s\n", di[i].deviceid, di[i].use, di[i].name);
  XIFreeDeviceInfo(di);
  unsigned char m[XIMaskLen(XI_LASTEVENT)] = {};
  for (int e : {XI_RawKeyPress, XI_RawKeyRelease, XI_RawButtonPress, XI_RawMotion}) XISetMask(m, e);
  XIEventMask em{XIAllMasterDevices, sizeof m, m};
  XISelectEvents(d, root, &em, 1);
  XSelectInput(d, root, PropertyChangeMask);
  std::string last;
  int motions = 0;
  for (;;) {
    std::string now = Look();
    if (now != last) printf("WINDOWS bottom to top\n%s", now.c_str()), last = now;
    fflush(stdout);
    do {
      XEvent e;
      XNextEvent(d, &e);
      if (e.type == GenericEvent && e.xcookie.extension == xi && XGetEventData(d, &e.xcookie)) {
        auto* r = (XIRawEvent*)e.xcookie.data;
        const int t = e.xcookie.evtype;
        if (t == XI_RawMotion) {
          if (motions++ % 50 == 0) printf("RAW motion number %d device %d source %d raw %.2f shown %.2f\n", motions, r->deviceid, r->sourceid,
                                          XIMaskIsSet(r->valuators.mask, 0) ? r->raw_values[0] : 0., XIMaskIsSet(r->valuators.mask, 0) ? r->valuators.values[0] : 0.);
        } else if (t == XI_RawButtonPress) printf("RAW button %d source %d\n", r->detail, r->sourceid);
        else printf("RAW key %s %s source %d\n", XkbKeycodeToKeysym(d, r->detail, 0, 0) == XK_Escape ? "Esc" : "other", t == XI_RawKeyPress ? "down" : "up", r->sourceid);
        XFreeEventData(d, &e.xcookie);
      }
    } while (XPending(d));
  }
}
