// SPDX-License-Identifier: MIT
#include <unistd.h>

#include "../src/common.h"
#include "desktop_x11_link.h"

namespace x11 {
namespace {
// The handlers are there once for the whole program, and Qt has a connection of its own.
Link* g_link = nullptr;
XErrorHandler g_errorBefore = nullptr;

template <class T>
struct Reply {  // an answer of xcb; null if there was an error
  T* r;
  explicit Reply(T* p) : r(p) {}
  ~Reply() { free(r); }
  Reply(const Reply&) = delete;
  Reply& operator=(const Reply&) = delete;
  T* operator->() const { return r; }
  explicit operator bool() const { return r != nullptr; }
};
}  // namespace

// Windows of others may go at any time, between two calls of ours: that is no mistake.
int Link::OnError(Display* d, XErrorEvent* e) {
  if (!g_link || d != g_link->d) return g_errorBefore ? g_errorBefore(d, e) : 0;
  if (g_link->failed.size() < 1000) g_link->failed.push_back(e->serial);
  const bool usual = e->error_code == BadWindow || e->error_code == BadDrawable || e->error_code == BadMatch || e->error_code == BadPixmap ||
                     (g_link->damage >= 0 && e->error_code >= 128);
  if (!usual && ++g_link->told <= 10) {
    char text[120] = {};
    XGetErrorText(d, e->error_code, text, sizeof text);
    Log("x11: %s (request %d.%d)", text, e->request_code, e->minor_code);
  }
  return 0;
}

bool Link::Open() {
  if (g_link) return false;
  d = XOpenDisplay(nullptr);
  if (!d) return false;
  g_link = this;
  g_errorBefore = XSetErrorHandler(OnError);
  // The server has ended. No call to Xlib can go on after that (it writes into memory that is not there), and Qt ends the program as
  // well. For the guard this is a crash: it gives the remotes their buttons back.
  XSetIOErrorExitHandler(d, [](Display*, void*) {
    Log("x11: the X server has ended, and so do we");
    _exit(1);
  }, nullptr);
  c = XGetXCBConnection(d);
  screen = DefaultScreen(d);
  root = RootWindow(d, screen);
  depth = DefaultDepth(d, screen);
  plain = DefaultVisual(d, screen);
  desktop = QSize(DisplayWidth(d, screen), DisplayHeight(d, screen));

  int event, error, op, major, minor;
  const auto has = [&](const char* name) { return XQueryExtension(d, name, &op, &event, &error) != 0; };
  if (!has("XFIXES") || !has("SHAPE") || !has("RENDER")) return Close(), false;
  XFixesQueryExtension(d, &fixes, &error);
  major = 5, minor = 0;
  XFixesQueryVersion(d, &major, &minor);
  if (major < 4) return Close(), false;
  if (has("XInputExtension")) {
    xi = op;
    major = 2, minor = 2;  // from 2.1 on the raw events also come while somebody else has the mouse to himself
    if (XIQueryVersion(d, &major, &minor) != Success || major * 10 + minor < 21) xi = -1;
  }
  if (has("RANDR")) XRRQueryExtension(d, &randr, &error);
  if (has("Composite") && has("DAMAGE")) {
    major = 0, minor = 4;
    XCompositeQueryVersion(d, &major, &minor);
    below = major > 0 || minor >= 2;
    major = 1, minor = 1;
    XDamageQueryExtension(d, &damage, &error);
    XDamageQueryVersion(d, &major, &minor);
  }
  if (has("Present")) {
    const Reply<xcb_present_query_version_reply_t> r(xcb_present_query_version_reply(c, xcb_present_query_version(c, 1, 0), nullptr));
    present = bool(r);
  }
  major = XkbMajorVersion, minor = XkbMinorVersion;
  if (!XkbQueryExtension(d, &op, &xkb, &error, &major, &minor)) xkb = -1;

  argb32 = XRenderFindStandardFormat(d, PictStandardARGB32);
  XVisualInfo want{};
  want.screen = screen, want.depth = 32, want.c_class = TrueColor;
  int n = 0;
  XVisualInfo* v = XGetVisualInfo(d, VisualScreenMask | VisualDepthMask | VisualClassMask, &want, &n);
  for (int i = 0; i < n && !argb; ++i)
    if (XRenderFindVisualFormat(d, v[i].visual) == argb32) argb = v[i].visual;
  if (v) XFree(v);
  if (argb) argbMap = XCreateColormap(d, root, argb, AllocNone);
  if (!argb || !argb32) return Close(), false;
  return true;
}

void Link::Close() {
  if (!d) return;
  XCloseDisplay(d);
  XSetErrorHandler(g_errorBefore);
  g_link = nullptr;
  d = nullptr;
  c = nullptr;
  argb = nullptr;
  atoms_.clear();
  ours.clear();
}

Atom Link::A(const char* name) {
  auto it = atoms_.find(name);
  if (it == atoms_.end()) it = atoms_.emplace(name, XInternAtom(d, name, False)).first;
  return it->second;
}

xcb_get_property_cookie_t Link::Ask(XID w, const char* name, uint32_t longs) {
  return xcb_get_property(c, 0, xcb_window_t(w), xcb_atom_t(A(name)), XCB_GET_PROPERTY_TYPE_ANY, 0, longs);
}
std::vector<uint32_t> Link::Numbers(xcb_get_property_cookie_t q) {
  const Reply<xcb_get_property_reply_t> r(xcb_get_property_reply(c, q, nullptr));
  if (!r || r->format != 32) return {};
  const auto* v = static_cast<const uint32_t*>(xcb_get_property_value(r.r));
  return {v, v + xcb_get_property_value_length(r.r) / 4};
}
std::string Link::Text(xcb_get_property_cookie_t q) {
  const Reply<xcb_get_property_reply_t> r(xcb_get_property_reply(c, q, nullptr));
  if (!r || r->format != 8) return {};
  return {static_cast<const char*>(xcb_get_property_value(r.r)), size_t(xcb_get_property_value_length(r.r))};
}
std::string Link::ClassOf(xcb_get_property_cookie_t q) {  // "soffice\0libreoffice-impress\0"
  const std::string both = Text(q);
  const size_t end = both.find('\0');
  const std::string name = both.substr(0, end), cls = end == std::string::npos ? "" : std::string(both.c_str() + end + 1);
  return cls.empty() ? name : cls;
}

std::vector<Top> Link::Tops() {
  std::vector<Top> out;
  const Reply<xcb_query_tree_reply_t> tree(xcb_query_tree_reply(c, xcb_query_tree(c, xcb_window_t(root)), nullptr));
  if (!tree) return out;
  // Numbers without the part of a client are the server's: the window that a compositor draws on, which has the whole screen with
  // everything of ours in it, and its own screen saver. Nothing can come above them.
  const uint32_t mask = ~xcb_get_setup(c)->resource_id_mask & 0x1FFFFFFF;
  const xcb_window_t* w = xcb_query_tree_children(tree.r);
  const int n = xcb_query_tree_children_length(tree.r);
  std::vector<std::pair<xcb_get_window_attributes_cookie_t, xcb_get_geometry_cookie_t>> asked;
  for (int i = 0; i < n; ++i) asked.push_back({xcb_get_window_attributes(c, w[i]), xcb_get_geometry(c, w[i])});
  for (int i = 0; i < n; ++i) {
    const Reply<xcb_get_window_attributes_reply_t> a(xcb_get_window_attributes_reply(c, asked[size_t(i)].first, nullptr));
    const Reply<xcb_get_geometry_reply_t> g(xcb_get_geometry_reply(c, asked[size_t(i)].second, nullptr));
    if (!a || !g || !(w[i] & mask)) continue;
    Top t;
    t.w = w[i];
    t.border = g->border_width;
    t.at = QRect(g->x, g->y, g->width + 2 * t.border, g->height + 2 * t.border);
    t.depth = g->depth;
    t.visual = a->visual;
    t.shown = a->map_state == XCB_MAP_STATE_VIEWABLE;
    t.input = a->_class == XCB_WINDOW_CLASS_INPUT_ONLY;
    t.over = a->override_redirect;
    out.push_back(t);
  }
  return out;
}

bool Link::Failed(unsigned long from, unsigned long to) {
  bool any = false;
  for (const unsigned long s : failed) any |= s >= from && s < to;
  return any;
}
}  // namespace x11
