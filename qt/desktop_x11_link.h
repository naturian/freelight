// SPDX-License-Identifier: MIT
// X11Desktop, inside: our own connection to the X server, what it can do, and the questions we ask it. Where there are many, all are
// asked before the first answer is waited for. To be included last: Xlib has macros like None and Above.
#pragma once
#include <QtCore/QRect>
#include <QtGui/QRegion>

#include <map>
#include <set>
#include <string>
#include <vector>

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib-xcb.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/Xdamage.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/Xrender.h>
#include <X11/extensions/shape.h>
#include <xcb/present.h>
#include <xcb/xcb.h>
#undef None
#undef Status
#undef Always
#undef Above
#undef Below

namespace x11 {
constexpr XID kNone = 0;

// A window right below the root: of a program, or the frame of the window manager around it.
struct Top {
  XID w = 0;
  QRect at;  // with its border, on the map of the desktop
  int border = 0, depth = 0;
  XID visual = 0;
  bool shown = false, input = false, over = false;  // input: cannot be seen. over: the window manager has no say
};

struct Link {
  Display* d = nullptr;
  xcb_connection_t* c = nullptr;
  XID root = 0;
  int screen = 0, depth = 0;
  Visual* plain = nullptr;
  Visual* argb = nullptr;  // null: there is none
  Colormap argbMap = 0;
  XRenderPictFormat* argb32 = nullptr;
  int xi = -1;                              // opcode, for the raw events (2.2 or later)
  int fixes = -1, damage = -1, randr = -1, xkb = -1;  // the first event of each, -1: not there
  bool below = false;                       // the windows below can be looked at: Composite and Damage
  bool present = false;

  bool Open();
  void Close();

  Atom A(const char* name);
  QSize Desktop() const { return desktop; }
  QSize desktop;  // of the root window, as last heard of

  xcb_get_property_cookie_t Ask(XID w, const char* name, uint32_t longs = 2048);
  std::vector<uint32_t> Numbers(xcb_get_property_cookie_t q);
  std::string Text(xcb_get_property_cookie_t q);
  std::vector<uint32_t> Numbers(XID w, const char* name) { return Numbers(Ask(w, name)); }
  std::string Text(XID w, const char* name) { return Text(Ask(w, name)); }
  std::string ClassOf(xcb_get_property_cookie_t q);  // from WM_CLASS

  std::vector<Top> Tops();  // from the lowest to the uppermost. Not those that belong to the server itself
  bool Ours(XID w) const { return ours.count(w) != 0; }
  std::set<XID> ours;

  // The answers of the server to requests that need none come later. What has failed since this one?
  unsigned long NextSerial() const { return XNextRequest(d); }
  bool Failed(unsigned long from, unsigned long to);  // after a call that waits, like XSync

  static int OnError(Display* d, XErrorEvent* e);
  std::vector<unsigned long> failed;
  int told = 0;

 private:
  std::map<std::string, Atom> atoms_;
};
}  // namespace x11
