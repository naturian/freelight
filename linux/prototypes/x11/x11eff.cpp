// SPDX-License-Identifier: MIT
// Prototype: spotlight and live magnifier on X11, with and without a compositing manager.
// Qt gives the event loop, everything on the screen is plain X11 on a connection of our own.
// Commands on stdin: spot lens dot off hide show fade quit. --shape: without a compositor a hard hole
// instead of a picture. --timer: no Present, a 16 ms timer. --noraise: do not go back to the top.
#include <QtWidgets>
#include <cstdio>
#include <sys/resource.h>
#include <time.h>
#include "../../../src/overlay_look.h"

#include <X11/Xlib.h>
#include <X11/Xlib-xcb.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/XKBlib.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/Xdamage.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/Xrender.h>
#include <X11/extensions/shape.h>
#include <xcb/present.h>
#undef None
constexpr long None = 0;

static double Ms() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static double Cpu() { rusage u; getrusage(RUSAGE_SELF, &u); return (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e3; }
#define SAY(...) (printf("%.0f ", Ms()), printf(__VA_ARGS__), puts(""), fflush(stdout))
static int xerrors = 0;
static int OnError(Display* d, XErrorEvent* e) {
  char t[200];
  XGetErrorText(d, e->error_code, t, sizeof t);
  if (++xerrors < 20) SAY("XERROR %s request %d.%d", t, e->request_code, e->minor_code);
  return 0;
}

struct Src {  // a window below us
  Window w = 0;
  int x = 0, y = 0, cw = 0, ch = 0;
  bool argb = false;
  Pixmap pm = 0;
  Picture pic = 0;
  Damage dmg = 0;
};
struct Scr {
  int x = 0, y = 0, w = 0, h = 0;
  Window win = 0;
  Picture pic = 0;
  QRect drawn;
};

class Fx : public QObject {
 public:
  enum Mode { Off, Spot, Lens, Dot };
  Display* d;
  xcb_connection_t* xc;
  Window root;
  int xi = 0, fixesEv = 0, damageEv = 0;
  Visual* argbVis = nullptr;
  Colormap argbMap = 0;
  Atom cmSel, opacity;
  bool comp = false, useShape = false, useTimer = false, noRaise = false;
  Mode mode = Off;
  std::vector<Scr> scr;
  std::vector<Src> srcs;
  OverlayParams p;
  Picture tile = 0, lensFrame = 0, lensMask = 0, dot = 0, dimPic = 0;
  int tw = 0, th = 0, lensSide = 0, dotSide = 0;
  int px = -1, py = -1;
  bool hidden = false, waiting = false, dirtyAll = false;
  uint32_t serial = 0;
  uint64_t lastMsc = 0;
  xcb_special_event_t* special = nullptr;
  QTimer pace, stat;
  int frames = 0, damages = 0, raises = 0;
  double lastFrame = 0, maxGap = 0, statAt = Ms(), statCpu = Cpu();
  float scale = 1;

  bool Init() {
    d = XOpenDisplay(nullptr);
    if (!d) return false;
    XSetErrorHandler(OnError);
    xc = XGetXCBConnection(d);
    root = DefaultRootWindow(d);
    int ev, er, a = 0, b = 0, op;
    if (!XQueryExtension(d, "XInputExtension", &xi, &ev, &er)) SAY("no XInput");
    a = 2, b = 2;
    XIQueryVersion(d, &a, &b);
    SAY("XInput %d.%d", a, b);
    XFixesQueryExtension(d, &fixesEv, &er);
    a = 5, b = 0;
    XFixesQueryVersion(d, &a, &b);
    SAY("XFixes %d.%d", a, b);
    XDamageQueryExtension(d, &damageEv, &er);
    a = 1, b = 1;
    XDamageQueryVersion(d, &a, &b);
    XCompositeQueryVersion(d, &a, &b);
    SAY("Composite %d.%d", a, b);
    SAY("Present %s", XQueryExtension(d, "Present", &op, &ev, &er) ? "yes" : "no");
    XVisualInfo vi;
    if (XMatchVisualInfo(d, DefaultScreen(d), 32, TrueColor, &vi)) {
      argbVis = vi.visual;
      argbMap = XCreateColormap(d, root, argbVis, AllocNone);
    }
    cmSel = XInternAtom(d, "_NET_WM_CM_S0", False);
    opacity = XInternAtom(d, "_NET_WM_WINDOW_OPACITY", False);
    XFixesSelectSelectionInput(d, root, cmSel, 7);
    XSelectInput(d, root, SubstructureNotifyMask);
    unsigned char m[XIMaskLen(XI_LASTEVENT)] = {};
    XISetMask(m, XI_RawMotion);
    XISetMask(m, XI_RawKeyPress);
    XISetMask(m, XI_RawButtonPress);
    XIEventMask em{XIAllMasterDevices, sizeof m, m};
    XISelectEvents(d, root, &em, 1);
    XRRSelectInput(d, root, RRScreenChangeNotifyMask);
    MakePictures();
    auto* n = new QSocketNotifier(ConnectionNumber(d), QSocketNotifier::Read, this);
    connect(n, &QSocketNotifier::activated, this, [this] { Events(); });
    connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock, this, [this] { Events(); XFlush(d); });
    auto* in = new QSocketNotifier(0, QSocketNotifier::Read, this);
    connect(in, &QSocketNotifier::activated, this, [this, in] {
      char l[200];
      if (!fgets(l, sizeof l, stdin)) { in->setEnabled(false); return; }
      Command(QString(l).trimmed());
    });
    pace.setSingleShot(true);
    pace.setTimerType(Qt::PreciseTimer);
    connect(&pace, &QTimer::timeout, this, [this] { waiting = false; Frame(); });
    connect(&stat, &QTimer::timeout, this, [this] { Stat(); });
    stat.start(2000);
    XFlush(d);
    return true;
  }
  void Stat() {
    const double now = Ms(), c = Cpu();
    SAY("STAT mode=%d frames/s=%.1f maxgap=%.1f ms own cpu=%.2f %% damages=%d raises=%d", mode, frames * 1e3 / (now - statAt), maxGap, (c - statCpu) * 100 / (now - statAt), damages, raises);
    frames = damages = 0, maxGap = 0, statAt = now, statCpu = c;
  }

  // ------------------------------------------------------------------ pictures
  Picture Upload(const std::vector<uint32_t>& px, int w, int h) {
    Pixmap pm = XCreatePixmap(d, root, w, h, 32);
    XImage* im = XCreateImage(d, argbVis, 32, ZPixmap, 0, (char*)px.data(), w, h, 32, 0);
    GC gc = XCreateGC(d, pm, 0, nullptr);
    XPutImage(d, pm, gc, im, 0, 0, 0, 0, w, h);
    XFreeGC(d, gc);
    im->data = nullptr;
    XDestroyImage(im);
    Picture pic = XRenderCreatePicture(d, pm, XRenderFindStandardFormat(d, PictStandardARGB32), 0, nullptr);
    XFreePixmap(d, pm);
    return pic;
  }
  void MakePictures() {
    const HoleShape h = HoleFor(p, false, scale);
    tw = HoleTileW(h), th = HoleTileH(h);
    std::vector<uint32_t> v(size_t(tw) * th);
    DrawHoleTile(v.data(), h, uint32_t(DimAlpha(p)) << 24);
    tile = Upload(v, tw, th);
    const LensShape l = LensFor(p, scale);
    lensSide = l.Side();
    v.assign(size_t(lensSide) * lensSide, 0);
    DrawLensFrame(v.data(), l);
    lensFrame = Upload(v, lensSide, lensSide);
    for (int y = 0; y < lensSide; ++y)
      for (int x = 0; x < lensSide; ++x) {
        const float c = lensSide * .5f, r = std::hypot(x + .5f - c, y + .5f - c);
        v[size_t(y) * lensSide + x] = uint32_t(Clamp(l.radius + .5f - r, 0.f, 1.f) * 255 + .5f) * 0x01010101u;
      }
    lensMask = Upload(v, lensSide, lensSide);
    const DotShape s = DotFor(p, false, scale);
    dotSide = s.Side();
    v.assign(size_t(dotSide) * dotSide, 0);
    DrawDot(v.data(), s);
    dot = Upload(v, dotSide, dotSide);
    XRenderColor c{0, 0, 0, uint16_t(DimAlpha(p) * 257)};
    dimPic = XRenderCreateSolidFill(d, &c);
  }

  // ------------------------------------------------------------------ what is below us
  // From the lowest window that is needed (one that covers the screen we care about) to the highest.
  void LookBelow() {
    DropBelow();
    Window r, par, *kids = nullptr;
    unsigned n = 0;
    XQueryTree(d, root, &r, &par, &kids, &n);
    const Scr* s = At(px, py);
    for (int i = int(n) - 1; i >= 0; --i) {
      if (Ours(kids[i])) continue;
      XWindowAttributes a;
      if (!XGetWindowAttributes(d, kids[i], &a) || a.map_state != IsViewable || a.c_class != InputOutput) continue;
      Src q;
      q.w = kids[i], q.x = a.x, q.y = a.y, q.cw = a.width + 2 * a.border_width, q.ch = a.height + 2 * a.border_width;
      if (q.x + q.cw <= 0 || q.y + q.ch <= 0) continue;
      q.argb = a.depth == 32;
      XCompositeRedirectWindow(d, q.w, CompositeRedirectAutomatic);
      q.pm = XCompositeNameWindowPixmap(d, q.w);
      XRenderPictureAttributes pa{};
      pa.subwindow_mode = IncludeInferiors;
      q.pic = XRenderCreatePicture(d, q.pm, XRenderFindVisualFormat(d, a.visual), CPSubwindowMode, &pa);
      q.dmg = XDamageCreate(d, q.w, XDamageReportNonEmpty);
      srcs.insert(srcs.begin(), q);
      if (!q.argb && s && q.x <= s->x && q.y <= s->y && q.x + q.cw >= s->x + s->w && q.y + q.ch >= s->y + s->h) break;
    }
    if (kids) XFree(kids);
    SAY("BELOW %zu windows, lowest %dx%d", srcs.size(), srcs.empty() ? 0 : srcs[0].cw, srcs.empty() ? 0 : srcs[0].ch);
  }
  void DropBelow() {
    for (Src& q : srcs) {
      XRenderFreePicture(d, q.pic);
      XFreePixmap(d, q.pm);
      XDamageDestroy(d, q.dmg);
      XCompositeUnredirectWindow(d, q.w, CompositeRedirectAutomatic);
    }
    srcs.clear();
  }
  // Draws what is below us into dst, whose top left corner shows the point (x, y) of the screen, enlarged.
  void DrawBelow(Picture dst, double x, double y, int w, int h, double zoom, Picture mask) {
    for (Src& q : srcs) {
      XTransform t{};
      t.matrix[0][0] = t.matrix[1][1] = XDoubleToFixed(1 / zoom);
      t.matrix[2][2] = XDoubleToFixed(1);
      XRenderSetPictureTransform(d, q.pic, &t);
      XRenderSetPictureFilter(d, q.pic, zoom == 1 ? FilterNearest : FilterBilinear, nullptr, 0);
      const int sx = int(std::lround((x - q.x) * zoom)), sy = int(std::lround((y - q.y) * zoom));
      XRenderComposite(d, PictOpOver, q.pic, mask, dst, sx, sy, 0, 0, 0, 0, w, h);
    }
  }

  // ------------------------------------------------------------------ windows
  bool Ours(Window w) const {
    for (const Scr& s : scr) if (s.win == w) return true;
    return false;
  }
  Scr* At(int x, int y) {
    for (Scr& s : scr) if (x >= s.x && y >= s.y && x < s.x + s.w && y < s.y + s.h) return &s;
    return nullptr;
  }
  void Open() {
    comp = XGetSelectionOwner(d, cmSel) != None;
    int n = 0;
    XRRMonitorInfo* mi = XRRGetMonitors(d, root, True, &n);
    for (int i = 0; i < n; ++i) {
      Scr s;
      s.x = mi[i].x, s.y = mi[i].y, s.w = mi[i].width, s.h = mi[i].height;
      scr.push_back(s);
    }
    if (mi) XRRFreeMonitors(mi);
    if (!comp && !useShape) LookBelow();  // before our windows cover them
    XVisualInfo vi;
    XMatchVisualInfo(d, DefaultScreen(d), DefaultDepth(d, DefaultScreen(d)), TrueColor, &vi);
    for (Scr& s : scr) {
      XSetWindowAttributes a{};
      a.override_redirect = True;
      a.background_pixmap = None;
      a.border_pixel = 0;
      a.colormap = comp ? argbMap : DefaultColormap(d, DefaultScreen(d));
      a.event_mask = ExposureMask;
      Visual* vis = comp ? argbVis : DefaultVisual(d, DefaultScreen(d));
      s.win = XCreateWindow(d, root, s.x, s.y, s.w, s.h, 0, comp ? 32 : DefaultDepth(d, DefaultScreen(d)), InputOutput, vis,
                            CWOverrideRedirect | CWBackPixmap | CWBorderPixel | CWColormap | CWEventMask, &a);
      XserverRegion none = XFixesCreateRegion(d, nullptr, 0);
      XFixesSetWindowShapeRegion(d, s.win, ShapeInput, 0, 0, none);
      XFixesDestroyRegion(d, none);
      XStoreName(d, s.win, "Freelight effect");
      Atom type = XInternAtom(d, "_NET_WM_WINDOW_TYPE_NOTIFICATION", False);
      XChangeProperty(d, s.win, XInternAtom(d, "_NET_WM_WINDOW_TYPE", False), XA_ATOM, 32, PropModeReplace, (unsigned char*)&type, 1);
      long two = 2;  // please do not switch the compositor off
      XChangeProperty(d, s.win, XInternAtom(d, "_NET_WM_BYPASS_COMPOSITOR", False), XA_CARDINAL, 32, PropModeReplace, (unsigned char*)&two, 1);
      s.pic = XRenderCreatePicture(d, s.win, XRenderFindVisualFormat(d, vis), 0, nullptr);
    }
    if (comp && mode == Lens) LookBelow();
    if (!useTimer && !scr.empty()) {
      const uint32_t eid = xcb_generate_id(xc);
      xcb_present_select_input(xc, eid, scr[0].win, XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY);
      special = xcb_register_for_special_xge(xc, &xcb_present_id, eid, nullptr);
      waiting = false;
    }
    SAY("OPEN %zu screens, compositor %s", scr.size(), comp ? "yes" : "no");
    for (Scr& s : scr) {
      if (!comp && useShape) Shape(s);
      XMapRaised(d, s.win);
      s.drawn = QRect();
      PaintRect(s, QRect(0, 0, s.w, s.h));
      s.drawn = Mark(s);
    }
    XFlush(d);
  }
  void Close() {
    for (Scr& s : scr) XRenderFreePicture(d, s.pic), XDestroyWindow(d, s.win);
    scr.clear();
    DropBelow();
    if (special) xcb_unregister_for_special_event(xc, special), special = nullptr;
    waiting = false;
    pace.stop();
    XFlush(d);
  }
  void Shape(Scr& s) {  // nothing but a hard hole
    const int r = tw / 2 - kHolePad;
    std::vector<XRectangle> v;
    const int cx = px - s.x, cy = py - s.y;
    for (int y = 0; y < s.h; ++y) {
      const int dy = y - cy;
      if (std::abs(dy) >= r) { v.push_back({0, short(y), (unsigned short)s.w, 1}); continue; }
      const int k = int(std::sqrt(double(r) * r - double(dy) * dy));
      if (cx - k > 0) v.push_back({0, short(y), (unsigned short)(cx - k), 1});
      if (cx + k < s.w) v.push_back({short(cx + k), short(y), (unsigned short)(s.w - cx - k), 1});
    }
    XShapeCombineRectangles(d, s.win, ShapeBounding, 0, 0, v.data(), int(v.size()), ShapeSet, YXBanded);
  }

  int Side() const { return mode == Spot ? tw : mode == Lens ? lensSide : dotSide; }
  QRect Mark(const Scr& s) const { return QRect(px - s.x - Side() / 2, py - s.y - Side() / 2, Side(), Side()); }
  void PaintRect(Scr& s, QRect r) {
    r &= QRect(0, 0, s.w, s.h);
    if (r.isEmpty()) return;
    if (!comp && useShape) { XRenderComposite(d, PictOpSrc, dimPic, None, s.pic, 0, 0, 0, 0, r.x(), r.y(), r.width(), r.height()); return; }
    Pixmap pm = XCreatePixmap(d, root, r.width(), r.height(), 32);
    Picture b = XRenderCreatePicture(d, pm, XRenderFindStandardFormat(d, PictStandardARGB32), 0, nullptr);
    XRenderColor clear{0, 0, 0, uint16_t(comp ? 0 : 65535)};
    XRenderFillRectangle(d, PictOpSrc, b, &clear, 0, 0, r.width(), r.height());
    if (!comp) DrawBelow(b, s.x + r.x(), s.y + r.y(), r.width(), r.height(), 1, None);
    const QRect m = Mark(s);
    const int ox = m.x() - r.x(), oy = m.y() - r.y();
    if (mode == Spot) {
      const QRegion out = QRegion(QRect(QPoint(), r.size())) - m.translated(-r.topLeft());
      for (const QRect& q : out) XRenderComposite(d, PictOpOver, dimPic, None, b, 0, 0, 0, 0, q.x(), q.y(), q.width(), q.height());
      XRenderComposite(d, PictOpOver, tile, None, b, 0, 0, 0, 0, ox, oy, tw, th);
    } else if (mode == Dot) {
      XRenderComposite(d, PictOpOver, dot, None, b, 0, 0, 0, 0, ox, oy, dotSide, dotSide);
    } else if (mode == Lens && QRect(QPoint(), r.size()).intersects(m.translated(-r.topLeft()))) {
      Pixmap lp = XCreatePixmap(d, root, lensSide, lensSide, 32);
      Picture l = XRenderCreatePicture(d, lp, XRenderFindStandardFormat(d, PictStandardARGB32), 0, nullptr);
      XRenderColor black{0, 0, 0, 65535};
      XRenderFillRectangle(d, PictOpSrc, l, &black, 0, 0, lensSide, lensSide);
      const double z = p.zoomTenths / 10.;
      DrawBelow(l, px - lensSide / 2 / z, py - lensSide / 2 / z, lensSide, lensSide, z, None);
      XRenderComposite(d, PictOpOver, lensFrame, None, b, 0, 0, 0, 0, ox, oy, lensSide, lensSide);
      XRenderComposite(d, PictOpOver, l, lensMask, b, 0, 0, 0, 0, ox, oy, lensSide, lensSide);
      XRenderFreePicture(d, l);
      XFreePixmap(d, lp);
    }
    XRenderComposite(d, PictOpSrc, b, None, s.pic, 0, 0, 0, 0, r.x(), r.y(), r.width(), r.height());
    XRenderFreePicture(d, b);
    XFreePixmap(d, pm);
  }

  // ------------------------------------------------------------------ frames
  void Want() {
    if (waiting || scr.empty()) return;
    waiting = true;
    if (special) xcb_present_notify_msc(xc, scr[0].win, ++serial, lastMsc + 1, 0, 0), xcb_flush(xc);
    else pace.start(16);
  }
  void Frame() {
    if (scr.empty()) return;
    Window r, c;
    int x, y, wx, wy;
    unsigned m;
    XQueryPointer(d, root, &r, &c, &x, &y, &wx, &wy, &m);
    if (x == px && y == py && !dirtyAll) return;
    const bool moved = x != px || y != py;
    px = x, py = y;
    for (Scr& s : scr) {
      const QRect now = Mark(s), old = s.drawn;
      if (dirtyAll && !comp) PaintRect(s, QRect(0, 0, s.w, s.h));
      else if (!comp && useShape) Shape(s);
      else if (now.intersects(old)) PaintRect(s, now | old);
      else PaintRect(s, old), PaintRect(s, now);
      s.drawn = now;
    }
    dirtyAll = false;
    XFlush(d);
    const double t = Ms();
    if (lastFrame && moved && t - lastFrame < 500) maxGap = std::max(maxGap, t - lastFrame);
    lastFrame = t;
    ++frames;
  }

  void Command(const QString& c) {
    SAY("CMD %s", qPrintable(c));
    if (c == "hide" && !hidden) XFixesHideCursor(d, root), hidden = true;
    else if (c == "show" && hidden) XFixesShowCursor(d, root), hidden = false;
    else if (c == "quit") qApp->quit();
    else if (c == "crash") abort();
    else if (c == "fade") {
      auto* t = new QTimer(this);
      auto* k = new int(0);
      connect(t, &QTimer::timeout, this, [this, t, k] {
        unsigned long v = (unsigned long)(0xFFFFFFFFul * (1 - ++*k / 20.));
        for (Scr& s : scr) XChangeProperty(d, s.win, opacity, XA_CARDINAL, 32, PropModeReplace, (unsigned char*)&v, 1);
        if (*k == 10) SAY("HALF"), t->stop();
      });
      t->start(15);
    } else {
      const Mode n = c == "spot" ? Spot : c == "lens" ? Lens : c == "dot" ? Dot : Off;
      Close();
      mode = n;
      const double t = Ms();
      Window r, w;
      int wx, wy;
      unsigned m;
      XQueryPointer(d, root, &r, &w, &px, &py, &wx, &wy, &m);
      if (mode != Off) Open(), XSync(d, False), SAY("opened in %.1f ms", Ms() - t);
    }
    XFlush(d);
  }

  bool in = false;
  void Events() {
    if (in) return;
    in = true;
    while (XPending(d)) {
      XEvent e;
      XNextEvent(d, &e);
      if (e.type == GenericEvent && e.xcookie.extension == xi && XGetEventData(d, &e.xcookie)) {
        auto* r = static_cast<XIRawEvent*>(e.xcookie.data);
        if (e.xcookie.evtype == XI_RawMotion) Want();
        if (e.xcookie.evtype == XI_RawButtonPress) SAY("RAW button %d source %d", r->detail, r->sourceid);
        if (e.xcookie.evtype == XI_RawKeyPress) {
          const bool esc = XkbKeycodeToKeysym(d, KeyCode(r->detail), 0, 0) == XK_Escape;
          SAY("RAW key %s source %d", esc ? "Esc" : "other", r->sourceid);
          if (esc && mode != Off) Close(), mode = Off, SAY("ended by Esc");
        }
        XFreeEventData(d, &e.xcookie);
      } else if (e.type == damageEv + XDamageNotify) {
        auto* n = reinterpret_cast<XDamageNotifyEvent*>(&e);
        XDamageSubtract(d, n->damage, None, None);
        ++damages, dirtyAll = true;
        Want();
      } else if (e.type == fixesEv + XFixesSelectionNotify) {
        const bool now = XGetSelectionOwner(d, cmSel) != None;
        SAY("compositor %s", now ? "came" : "went");
        if (mode != Off && now != comp) Close(), Open();
      } else if (e.type == ConfigureNotify && !scr.empty() && !Ours(e.xconfigure.window)) {
        if (Ours(e.xconfigure.above)) Raise("restack");
        Changed();
      } else if ((e.type == MapNotify || e.type == UnmapNotify) && !scr.empty() && !Ours(e.type == MapNotify ? e.xmap.window : e.xunmap.window)) {
        if (e.type == MapNotify) Raise("map");
        Changed();
      } else if (e.type == Expose && Ours(e.xexpose.window)) {
        for (Scr& s : scr) if (s.win == e.xexpose.window) PaintRect(s, QRect(e.xexpose.x, e.xexpose.y, e.xexpose.width, e.xexpose.height));
      }
    }
    while (special) {
      xcb_generic_event_t* g = xcb_poll_for_special_event(xc, special);
      if (!g) break;
      auto* c = reinterpret_cast<xcb_present_complete_notify_event_t*>(g);
      lastMsc = c->msc;
      free(g);
      waiting = false;
      Frame();
    }
    in = false;
  }
  void Raise(const char* why) {
    if (noRaise) return;
    ++raises;
    if (raises < 30) SAY("RAISE %s", why);
    for (Scr& s : scr) XRaiseWindow(d, s.win);
  }
  void Changed() {  // the windows below: look again, not for every single event
    if (srcs.empty()) return;
    static QTimer* t = nullptr;
    if (!t) {
      t = new QTimer(this);
      t->setSingleShot(true);
      connect(t, &QTimer::timeout, this, [this] { if (!scr.empty()) LookBelow(), dirtyAll = true, Want(); });
    }
    t->start(30);
  }
};

int main(int c, char** v) {
  QApplication a(c, v);
  a.setQuitOnLastWindowClosed(false);
  Fx f;
  f.useShape = a.arguments().contains("--shape");
  f.useTimer = a.arguments().contains("--timer");
  f.noRaise = a.arguments().contains("--noraise");
  if (!f.Init()) return 1;
  const int r = a.exec();
  f.Close();
  return r;
}
