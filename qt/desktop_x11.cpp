// SPDX-License-Identifier: MIT
#include "desktop_x11.h"

#include <QtCore/QAbstractEventDispatcher>
#include <QtCore/QSocketNotifier>
#include <QtCore/QTimer>

#include <sys/ipc.h>
#include <sys/shm.h>

#include "canvas.h"
#include "other_x11.h"
#include "signs.h"
#include "slide_copy.h"

#include "desktop_x11_under.h"
#include "desktop_x11_windows.h"

using x11::kNone;
using x11::Link;
using x11::Top;

namespace {
constexpr int kNoTick = 250;       // ms without a frame of the screen: it is off, or there is none
constexpr double kStill = 300;     // ms without any change: no more frames until something happens. Longer than every fade
constexpr int kNow = 250;          // ... but the pointer may be moved without us being told: look this often while an effect is on
constexpr double kLockSure = 200;  // ms: a window that no window manager knows yet may only be new
constexpr int kSettle = 120;       // ms: screens change in several steps

// Memory that we and the X server share, so that pixels do not go through the connection. What was put is used until the server has
// answered once more.
class Pixels {
 public:
  void Start(Link* x) { x_ = x, useShm_ = XShmQueryExtension(x->d) != 0; }
  void Free() {
    if (shm_.shmaddr) XShmDetach(x_->d, &shm_), shmdt(shm_.shmaddr);
    shm_ = {};
    own_ = std::vector<uint32_t>();
    size_ = used_ = 0;
  }
  void Answered() { used_ = 0; }
  uint32_t* Get(size_t pixels) {
    if (used_ + pixels > size_) {
      if (used_) XSync(x_->d, False), used_ = 0;
      if (pixels > size_) Grow(pixels);
    }
    at_ = Base() + used_;
    used_ += pixels;
    return at_;
  }
  // What Get gave last, to the pixel (to.x(), to.y()) of a drawable with 32 bits.
  void Put(Drawable d, GC gc, const QRect& to) {
    const unsigned w = unsigned(to.width()), h = unsigned(to.height());
    if (shm_.shmaddr) {
      XImage* i = XShmCreateImage(x_->d, x_->argb, 32, ZPixmap, reinterpret_cast<char*>(at_), &shm_, w, h);
      XShmPutImage(x_->d, d, gc, i, 0, 0, to.x(), to.y(), w, h, False);
      i->data = nullptr;
      XDestroyImage(i);
    } else {
      XImage* i = XCreateImage(x_->d, x_->argb, 32, ZPixmap, 0, reinterpret_cast<char*>(at_), w, h, 32, 0);
      XPutImage(x_->d, d, gc, i, 0, 0, to.x(), to.y(), w, h);
      i->data = nullptr;
      XDestroyImage(i);
      used_ = 0;
    }
  }

 private:
  uint32_t* Base() { return shm_.shmaddr ? reinterpret_cast<uint32_t*>(shm_.shmaddr) : own_.data(); }
  void Grow(size_t pixels) {
    Free();
    pixels = std::max<size_t>(pixels, 1 << 19);
    if (useShm_) {
      shm_.shmid = shmget(IPC_PRIVATE, pixels * 4, IPC_CREAT | 0600);
      void* p = shm_.shmid >= 0 ? shmat(shm_.shmid, nullptr, 0) : reinterpret_cast<void*>(-1);
      if (p != reinterpret_cast<void*>(-1)) {
        shm_.shmaddr = static_cast<char*>(p);
        shm_.readOnly = True;
        const unsigned long before = x_->NextSerial();
        x_->failed.clear();
        XShmAttach(x_->d, &shm_);
        XSync(x_->d, False);
        if (x_->Failed(before, x_->NextSerial())) shmdt(p), shm_ = {}, useShm_ = false;  // the server is on another computer
      } else {
        useShm_ = false;
      }
      if (shm_.shmid >= 0) shmctl(shm_.shmid, IPC_RMID, nullptr);  // gone as soon as both of us are
    }
    if (!shm_.shmaddr) own_.resize(pixels), Log("x11: no memory shared with the X server, drawing may be slow");
    size_ = pixels;
  }
  Link* x_ = nullptr;
  bool useShm_ = false;
  XShmSegmentInfo shm_{};
  std::vector<uint32_t> own_;
  uint32_t* at_ = nullptr;
  size_t size_ = 0, used_ = 0;
};

QRect Around(double x, double y, int w, int h) { return {int(x) - w / 2, int(y) - h / 2, w, h}; }
}  // namespace

struct X11Desktop::Impl {
  struct Place {  // of the window on it
    QRect at;     // on the map of the desktop
    XID w = 0;
    Picture picture = 0;
    xcb_special_event_t* ticks = nullptr;
    uint32_t ticksId = 0;
    bool shown = false;
    unsigned long painted = 0;  // until this request everything has been drawn
    QRegion shape;  // where the window is; the rest of the place is free
    QRect input;    // where it takes the mouse: the clock
    QRect lensFrom, lensAt;  // what of the desktop is in the lens, and where that is, in pixels of the window
  };
  // A bitmap in the server that grows when it has to.
  struct Bitmap {
    Pixmap map = 0;
    Picture picture = 0;
    QSize size;
  };

  QObject here;
  Link x;
  DesktopHost* host = nullptr;
  OtherX11 others;
  x11::Windows windows;
  x11::Under under;
  Pixels pixels;
  std::unique_ptr<QSocketNotifier> heard;

  std::vector<DisplayBox> screens;
  std::vector<Place> places;
  double unit = 1;
  QTimer settle;

  // What is drawn. Three of them, because the live picture in the lens goes between our own pixels: all but the signs is in canvas,
  // message and clock are above the lens, and what was drawn with the pen is needed once more, alone, to be enlarged.
  Canvas canvas, ink, signs;
  int keep = -1;  // the screen that the pointer is not to leave
  QRect toastAt;
  int toastOn = -1;
  bool toastUp = false;
  ClockView clock;
  int clockOn = -1;
  bool areasStale = false;

  Effect effect = Effect::None;
  bool open = false, composited = false, sees = false, handling = false, ticking = false, hidden = false;
  bool topsStale = true, underStale = true;
  std::vector<Top> tops;
  Canvas::Point last{-1, -1};
  double changedAt = 0;
  bool dragging = false;
  QTimer pace, watch, slow, later;  // no Present: the frames. No tick came. Nothing moves. Look at the windows again
  uint32_t serial = 0;
  x11::RaiseBudget raises;
  XID cover = 0;          // lies over all of a place and is unknown to the window manager
  double coverSince = 0;
  bool blocked = false;   // ... and is a screen locker: nothing is shown

  GC gc = nullptr;
  Cursor arrow = 0;  // above the clock; elsewhere the mouse is not ours
  Bitmap mine, back, small;
  struct Glass {  // where the live picture is seen, in the lens and in its copy
    Picture picture = 0;
    QSize size;
    double x = 0, y = 0, scale = 0;
    Outline form;
    int alpha = -1;
  } glasses[2];
  SlideCopy copy{[this] { Want(); }};
  Atom compositor = 0;

  // ------------------------------------------------------------------ begin and end
  bool Start(DesktopHost& h) {
    host = &h;
    if (!x.Open()) return false;
    Display* d = x.d;
    windows.Start(&x);
    under.Start(&x);
    pixels.Start(&x);
    others.onMotion = [this] { Moved(); };
    others.onOwnWindow = [this] { return dragging; };
    others.locked = [this] { return blocked; };
    if (!others.Start(d, x.xi, h)) Log("x11: no raw events of XInput 2, so keys and clicks of others are not seen");
    compositor = x.A(("_NET_WM_CM_S" + std::to_string(x.screen)).c_str());
    XFixesSelectSelectionInput(d, x.root, compositor,
                               XFixesSetSelectionOwnerNotifyMask | XFixesSelectionWindowDestroyNotifyMask | XFixesSelectionClientCloseNotifyMask);
    if (x.randr >= 0) XRRSelectInput(d, x.root, RRScreenChangeNotifyMask | RRCrtcChangeNotifyMask | RROutputChangeNotifyMask);
    if (x.xkb >= 0) XkbSelectEvents(d, XkbUseCoreKbd, XkbNewKeyboardNotifyMask | XkbMapNotifyMask, XkbNewKeyboardNotifyMask | XkbMapNotifyMask),
                    XkbSelectEventDetails(d, XkbUseCoreKbd, XkbStateNotify, XkbGroupStateMask, XkbGroupStateMask);
    Watch(false);
    const Pixmap one = XCreatePixmap(d, x.root, 1, 1, 32);
    gc = XCreateGC(d, one, 0, nullptr);
    XFreePixmap(d, one);
    arrow = XCreateFontCursor(d, 68);  // XC_left_ptr, from the theme of the user
    canvas.SetLive(true);
    ink.SetInkOnly();
    LookAtScreens();
    sees = windows.Sees();

    QObject::connect(&settle, &QTimer::timeout, &here, [this] {
      if (LookAtScreens()) host->ScreensChanged();
    });
    settle.setSingleShot(true);
    for (QTimer* t : {&pace, &watch, &slow, &later}) t->setSingleShot(true);
    pace.setTimerType(Qt::PreciseTimer);
    QObject::connect(&pace, &QTimer::timeout, &here, [this] { Tick(false); });
    QObject::connect(&watch, &QTimer::timeout, &here, [this] { Tick(true); });
    QObject::connect(&slow, &QTimer::timeout, &here, [this] { Want(); });
    QObject::connect(&later, &QTimer::timeout, &here, [this] { topsStale = true, Want(); });
    heard = std::make_unique<QSocketNotifier>(ConnectionNumber(d), QSocketNotifier::Read);
    QObject::connect(heard.get(), &QSocketNotifier::activated, &here, [this] { Events(); });
    // A call that waits for its answer may have taken in events meanwhile: nobody else would tell us of them.
    QObject::connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock, &here, [this] { Events(); });
    XFlush(d);
    Log("x11: %zu screens, scale %.2f, %s compositor, %s window manager, %s%s", screens.size(), unit, Compositor() ? "with" : "without a",
        sees ? "with" : "without a", x.present ? "" : "no Present, ", x.below ? "magnifier" : "no magnifier");
    return true;
  }

  ~Impl() {
    heard.reset();
    if (!x.d) return;
    ShowPointer(true);
    Close();
    others.Stop();
    windows.Stop();
    if (gc) XFreeGC(x.d, gc);
    x.Close();  // everything of ours goes with it
  }

  bool Compositor() { return XGetSelectionOwner(x.d, compositor) != kNone; }

  // What we want to be told at the root. While something is shown also whatever happens to any window: one of them may cover us.
  void Watch(bool all) {
    XSelectInput(x.d, x.root, PropertyChangeMask | StructureNotifyMask | (all ? SubstructureNotifyMask : 0));
  }

  // ------------------------------------------------------------------ screens
  bool LookAtScreens() {
    const std::vector<DisplayBox> now = OnePerPlace(x11::ScreensOf(x));
    const double u = x11::UnitOf(x);
    const auto same = [](const DisplayBox& a, const DisplayBox& b) {
      return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h && a.main == b.main && a.builtin == b.builtin && a.mirrored == b.mirrored;
    };
    if (u == unit && now.size() == screens.size() && std::equal(now.begin(), now.end(), screens.begin(), same)) return false;
    Close();
    screens = now;
    unit = u;
    places.clear();
    std::vector<Canvas::Place> on;
    for (const DisplayBox& s : screens) {
      Place p;
      p.at = QRect(int(s.x), int(s.y), int(s.w), int(s.h));
      places.push_back(p);
      Canvas::Place c;
      c.x = s.x, c.y = s.y, c.w = s.w, c.h = s.h, c.size = p.at.size(), c.unit = unit;
      on.push_back(c);
    }
    canvas.SetPlaces(on);
    ink.SetPlaces(on);
    clockOn = toastOn = -1;
    areasStale = true;
    LookAtAreas();
    Want();
    return true;
  }

  // The clock keeps clear of the panels. Only the signs know of that: other places would wipe a drawing.
  void LookAtAreas() {
    if (!std::exchange(areasStale, false)) return;
    std::vector<Canvas::Place> on = canvas.Places();
    const std::vector<QRect> areas = x11::AreasOf(x);
    const std::vector<x11::Strut> struts = windows.Struts();
    for (size_t i = 0; i < on.size(); ++i) {
      on[i].area = x11::FreePart(places[i].at, x.desktop, struts, areas).translated(-places[i].at.topLeft());
    }
    if (on == signs.Places()) return;
    signs.SetPlaces(on);
    if (clockOn >= 0) signs.ShowClock(clock, clockOn);
  }

  // ------------------------------------------------------------------ windows
  void Open() {
    if (open) return;
    open = true;
    composited = Compositor();
    Display* d = x.d;
    Watch(true);
    topsStale = underStale = true;
    for (Place& p : places) {
      XSetWindowAttributes a{};
      a.override_redirect = True;
      a.border_pixel = 0;
      a.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask | Button1MotionMask;
      a.colormap = composited ? x.argbMap : DefaultColormap(d, x.screen);
      // Transparent until we have drawn. Without a compositor: as it was before, for nothing is painted then.
      a.background_pixel = 0;
      a.background_pixmap = kNone;
      a.cursor = arrow;
      p.w = XCreateWindow(d, x.root, p.at.x(), p.at.y(), unsigned(p.at.width()), unsigned(p.at.height()), 0, composited ? 32 : x.depth, InputOutput,
                          composited ? x.argb : x.plain,
                          CWOverrideRedirect | CWBorderPixel | CWEventMask | CWColormap | CWCursor | (composited ? CWBackPixel : CWBackPixmap), &a);
      x.ours.insert(p.w);
      XStoreName(d, p.w, "Freelight");
      XClassHint name{const_cast<char*>("freelight"), const_cast<char*>("Freelight")};
      XSetClassHint(d, p.w, &name);
      const Atom type = x.A("_NET_WM_WINDOW_TYPE_NOTIFICATION");
      XChangeProperty(d, p.w, x.A("_NET_WM_WINDOW_TYPE"), XA_ATOM, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(&type), 1);
      const long keep = 2;  // the compositor should not switch itself off because one window fills the screen
      XChangeProperty(d, p.w, x.A("_NET_WM_BYPASS_COMPOSITOR"), XA_CARDINAL, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(&keep), 1);
      p.input = QRect();
      p.shape = QRegion();
      p.shown = false;
      SetRegion(p.w, ShapeInput, QRegion());
      p.picture = XRenderCreatePicture(d, p.w, XRenderFindVisualFormat(d, composited ? x.argb : x.plain), 0, nullptr);
      if (x.present) {
        p.ticksId = xcb_generate_id(x.c);
        xcb_present_select_input(x.c, p.ticksId, xcb_window_t(p.w), XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY);
        p.ticks = xcb_register_for_special_xge(x.c, &xcb_present_id, p.ticksId, nullptr);
      }
    }
  }

  void Close() {
    if (!open) return;
    open = false;
    for (QTimer* t : {&pace, &watch, &slow, &later}) t->stop();
    ticking = dragging = false;
    blocked = false, cover = 0;
    Display* d = x.d;
    for (Place& p : places) {
      if (p.ticks) xcb_unregister_for_special_event(x.c, p.ticks);
      if (p.picture) XRenderFreePicture(d, p.picture);
      if (p.w) XDestroyWindow(d, p.w), x.ours.erase(p.w);
      const QRect at = p.at;
      p = Place();
      p.at = at;
    }
    under.Clear();  // after our windows: what they covered is drawn again from it
    for (Bitmap* b : {&mine, &back, &small}) Drop(*b);
    for (Glass& m : glasses) {
      if (m.picture) XRenderFreePicture(d, m.picture);
      m = Glass();
    }
    XSync(d, False);  // the server may still read from what we free now
    pixels.Free();
    tops.clear();
    Watch(false);
    XFlush(d);
  }

  void SetRegion(XID w, int kind, const QRegion& r) {
    std::vector<XRectangle> v;
    for (const QRect& q : r) v.push_back({short(q.x()), short(q.y()), (unsigned short)(q.width()), (unsigned short)(q.height())});
    XShapeCombineRectangles(x.d, w, kind, 0, 0, v.data(), int(v.size()), ShapeSet, YXBanded);
  }

  // What lies above what. Only when something has changed.
  void LookAtTops(double now) {
    topsStale = false;
    underStale = true;
    tops.clear();
    bool above = false, seen = false;
    std::vector<QRect> on;
    for (const Place& p : places)
      if (p.shown) on.push_back(p.at);
    XID covers = 0;
    std::string who;
    bool locker = false, everywhere = !places.empty();
    const std::vector<Top> all = x.Tops();
    for (const Place& p : places) {
      bool program = false, covered = false;
      for (auto t = all.rbegin(); t != all.rend() && !locker && !covered; ++t) {
        if (!t->shown || t->input || x.Ours(t->w)) continue;
        const bool known = windows.Known(t->w);
        if (!t->at.contains(p.at)) {
          program |= known;  // on whatever screen: nothing lies above a screen lock
          continue;
        }
        // The first that fills this place: a program, a wallpaper below programs, or something that nobody knows.
        if (known || program || (!windows.Sees() && !t->over)) break;
        const std::string app = x.ClassOf(x.Ask(t->w, "WM_CLASS", 64));
        locker = x11::LooksLikeLocker(app);
        if (t->depth == 32 && !locker) continue;  // one can see through it: somebody else draws on the screen, too
        covered = true;
        if (locker || !covers) covers = t->w, who = app;
      }
      everywhere &= covered;
    }
    if (!locker && !everywhere) covers = 0;  // a screen lock covers all of them
    if (covers && cover != covers) Log("x11: %s fills the screen above everything", who.empty() ? "a window without a name" : who.c_str());
    for (const Top& t : all) {
      if (x.Ours(t.w)) {
        for (const Place& p : places) seen |= p.w == t.w && p.shown;
        continue;
      }
      tops.push_back(t);
      if (!seen || !t.shown || t.input) continue;
      for (const QRect& r : on) above |= t.at.intersects(r);
    }
    // Nothing of ours is ever shown over a screen locker. A show that has just been opened looks the same until its window
    // manager has entered it into its list, so for a moment we only do not push ourselves in front.
    if (covers != cover) cover = covers, coverSince = now;
    const bool was = blocked;
    blocked = cover && (locker || now - coverSince >= kLockSure);
    if (blocked != was) Log("x11: %s", blocked ? "it is taken for a screen lock: nothing is shown over it" : "the screen is free again");
    if (cover && !blocked) later.start(int(kLockSure) + 10);
    if (cover || !above) return;
    if (!raises.Take(now)) {
      later.start(int(raises.Wait(now)) + 10);
      return;
    }
    for (const Place& p : places)
      if (p.shown) XRaiseWindow(x.d, p.w);
  }

  // ------------------------------------------------------------------ frames
  bool Where(Canvas::Point* p) {
    Window r, c;
    int rx = 0, ry = 0, wx, wy;
    unsigned m;
    if (!XQueryPointer(x.d, x.root, &r, &c, &rx, &ry, &wx, &wy, &m)) return false;
    *p = {double(rx), double(ry)};
    return true;
  }

  // One more frame, with the next tick of the screen the pointer is on.
  void Want() {
    if (ticking || places.empty()) return;
    if (!open) Open();
    ticking = true;
    slow.stop();
    if (x.present) {
      const int at = std::max(0, canvas.PlaceAt(last));
      xcb_present_notify_msc(x.c, xcb_window_t(places[size_t(at)].w), ++serial, 0, 1, 0);
      watch.start(kNoTick);
    } else {
      pace.start(16);
    }
    XFlush(x.d);
  }

  void Tick(bool stalled) {
    ticking = false;
    pace.stop();
    watch.stop();
    if (!open) return;
    const double now = NowMs();
    Canvas::Point p = last;
    if (Where(&p)) pixels.Answered();  // it has done everything we asked before
    if (canvas.KeepOn(keep, &p)) {
      XWarpPointer(x.d, kNone, x.root, 0, 0, 0, 0, int(std::lround(p.x)), int(std::lround(p.y)));
    }
    const bool moved = p.x != last.x || p.y != last.y;
    last = p;
    if (topsStale) LookAtTops(now);
    LookAtAreas();

    const bool drawing = effect == Effect::None && canvas.HasInk();
    SlideCopy::Order order;
    const bool look = !blocked && x.below && (drawing || effect != Effect::None) &&
                      copy.Look(windows.Get(), screens, drawing ? SlideCopy::kInk : canvas.PlaceAt(p), &order);
    canvas.SetCopy(copy.Copy(canvas.Places()));
    bool more = canvas.Frame(now, p, stalled);
    ink.Frame(now, p, stalled);
    toastUp = signs.Frame(now, p, stalled);
    ShowPointer(blocked || !canvas.PointerHidden());

    std::vector<QRegion> shape(places.size());
    bool left = false;
    QRect need;
    for (size_t i = 0; i < places.size(); ++i) {
      Place& q = places[i];
      left |= canvas.Shown(i) || signs.Shown(i);
      Canvas::LensView v;
      q.lensAt = q.lensFrom = QRect();
      if (blocked) continue;
      const QRect whole(QPoint(), q.at.size());
      // Without a compositor only as much as is needed: for the clock alone not a copy of the whole screen. (With one the rest is
      // transparent, and not every compositor notices when a window changes its shape.)
      if (canvas.Shown(i) || (composited && signs.Shown(i))) shape[i] = whole;
      else if (signs.Shown(i)) shape[i] = SignsOn(i) & whole;
      if (canvas.LensAt(i, &v)) {
        q.lensAt = Around(v.x, v.y, v.shape.W(), v.shape.H());
        const double halfW = v.shape.W() / 2. / v.zoom, halfH = v.shape.H() / 2. / v.zoom;
        q.lensFrom = QRect(QPoint(int(std::floor(v.x - halfW)) - 1, int(std::floor(v.y - halfH)) - 1),
                           QPoint(int(std::ceil(v.x + halfW)) + 1, int(std::ceil(v.y + halfH)) + 1)) & whole;
      }
      if (!composited ? !shape[i].isEmpty() : !q.lensFrom.isEmpty()) need |= q.at;
    }
    // Without a compositor it has to be known what the presenter view looks like before anything of ours lies on it.
    if (const int desk = copy.Screen(); desk >= 0 && size_t(desk) < places.size() && (look || (!composited && !need.isEmpty())))
      need |= places[size_t(desk)].at | places[size_t(look ? order.show : desk)].at;
    bool other = false;  // what is below us is something else now
    if (need.isEmpty()) {
      under.Clear();
    } else if (std::exchange(underStale, false) || need != needed) {
      other = under.Update(tops, need, composited);
    }
    needed = need;
    const QRegion below = under.TakeChanged();
    if (look) copy.Took(order.number, PictureOf(order.at), PictureOf(places[size_t(order.show)].at));

    bool drawn = false;
    for (size_t i = 0; i < places.size(); ++i) {
      Place& q = places[i];
      if (shape[i].isEmpty()) {
        if (q.shown) XUnmapWindow(x.d, q.w), q.shown = false, q.shape = QRegion();
        continue;
      }
      QRegion d = canvas.Damage(i) + signs.Damage(i);
      const QRegion under = below.translated(-q.at.topLeft());
      if (!composited) d += other ? QRegion(QRect(QPoint(), q.at.size())) : under;
      if (!q.lensAt.isEmpty() && (other || under.intersects(q.lensFrom))) d += q.lensAt;
      Canvas::Copy c;
      if (canvas.Copied(i, &c)) {
        const Place& s = places[size_t(c.from)];
        if (!s.lensAt.isEmpty() && (other || below.translated(-s.at.topLeft()).intersects(s.lensFrom))) d += Smaller(c, s.lensAt);
      }
      if (shape[i] != q.shape) {
        SetRegion(q.w, ShapeBounding, q.shape = shape[i]);
        d = shape[i];
      }
      const QRect on = signs.ClockOn(i);
      if (on != q.input) SetRegion(q.w, ShapeInput, q.input = on);
      if (!q.shown) {
        if (cover) continue;  // in a moment we know what that is
        XMapRaised(x.d, q.w);
        q.shown = true;
        d = shape[i];
      }
      d &= shape[i];
      if (d.isEmpty()) continue;
      drawn = true;
      const bool all = d == shape[i];
      Paint(i, d);
      if (all) q.painted = x.NextSerial();
    }
    XFlush(x.d);

    if (drawn || moved || toastUp || canvas.Settling()) changedAt = now;
    more |= toastUp || effect != Effect::None;
    if (!more && !left) return Close();
    if (!more) return;
    if (now - changedAt < kStill) Want();
    else slow.start(kNow);
  }
  QRect needed;

  // The mouse of anybody has moved.
  void Moved() {
    Canvas::Point p;
    if (effect == Effect::Draw && Where(&p)) canvas.Passed(p), ink.Passed(p);
    Want();
  }

  void ShowPointer(bool show) {
    if (show == !hidden) return;
    hidden = !show;
    if (show) XFixesShowCursor(x.d, x.root);
    else XFixesHideCursor(x.d, x.root);
    XFlush(x.d);
  }

  // ------------------------------------------------------------------ pixels
  QRegion SignsOn(size_t i) const {
    QRegion r = signs.ClockOn(i);
    if (toastUp && toastOn == int(i)) r += toastAt;
    return r;
  }

  void Drop(Bitmap& b) {
    if (b.picture) XRenderFreePicture(x.d, b.picture);
    if (b.map) XFreePixmap(x.d, b.map);
    b = Bitmap();
  }
  void Room(Bitmap& b, QSize s) {
    if (b.size.width() >= s.width() && b.size.height() >= s.height()) return;
    const QSize to = b.size.expandedTo(s);
    Drop(b);
    b.size = to;
    b.map = XCreatePixmap(x.d, x.root, unsigned(to.width()), unsigned(to.height()), 32);
    b.picture = XRenderCreatePicture(x.d, b.map, x.argb32, 0, nullptr);
  }

  // As one piece, if that is not much more: then nobody sees a half of it.
  void Paint(size_t i, const QRegion& d) {
    const QRect all = d.boundingRect();
    qint64 area = 0;
    for (const QRect& r : d) area += qint64(r.width()) * r.height();
    if (qint64(all.width()) * all.height() < 2 * area + 300000 && (places[i].shape & all) == QRegion(all)) return PaintRect(i, all);
    for (const QRect& r : d) PaintRect(i, r);
  }

  void PaintRect(size_t i, const QRect& r) {
    Place& q = places[i];
    Display* d = x.d;
    const int w = r.width(), h = r.height();
    const size_t n = size_t(w) * size_t(h);
    Canvas::Copy c;
    const bool copied = canvas.Copied(i, &c) && Smaller(c, places[size_t(c.from)].lensAt).intersects(r);
    const bool lens = q.lensAt.intersects(r) || copied, sign = !(SignsOn(i) & r).isEmpty();
    uint32_t* px = pixels.Get(n);
    canvas.Paint(i, r, px, w);
    if (sign && !lens) LaySigns(i, r, px, w);
    if (composited && !lens) return pixels.Put(q.w, gc, r);

    const QRect at(0, 0, w, h);
    Room(mine, r.size());
    Room(back, r.size());
    pixels.Put(mine.map, gc, at);
    if (composited) {
      XRenderComposite(d, PictOpSrc, mine.picture, 0, back.picture, 0, 0, 0, 0, 0, 0, unsigned(w), unsigned(h));
    } else {
      under.Draw(back.picture, r.translated(q.at.topLeft()));
      XRenderComposite(d, PictOpOver, mine.picture, 0, back.picture, 0, 0, 0, 0, 0, 0, unsigned(w), unsigned(h));
    }
    if (lens) {
      if (q.lensAt.intersects(r)) PaintLens(i, r, nullptr);
      if (copied) PaintLens(size_t(c.from), r, &c);
      if (sign) {
        px = pixels.Get(n);
        signs.Paint(i, r, px, w);
        pixels.Put(mine.map, gc, at);
        XRenderComposite(d, PictOpOver, mine.picture, 0, back.picture, 0, 0, 0, 0, 0, 0, unsigned(w), unsigned(h));
      }
    }
    XRenderComposite(d, PictOpSrc, back.picture, 0, q.picture, 0, 0, 0, 0, r.x(), r.y(), unsigned(w), unsigned(h));
  }

  void LaySigns(size_t i, const QRect& r, uint32_t* px, int stride) {
    for (const QRect& s : SignsOn(i) & r) {
      laid.resize(size_t(s.width()) * size_t(s.height()));
      signs.Paint(i, s, laid.data(), s.width());
      const uint32_t* from = laid.data();
      for (int y = 0; y < s.height(); ++y) {
        uint32_t* to = px + ptrdiff_t(s.y() - r.y() + y) * stride + (s.x() - r.x());
        for (int k = 0; k < s.width(); ++k, ++from, ++to)
          if (*from) *to = Over(*from, *to);
      }
    }
  }
  std::vector<uint32_t> laid;

  // The rim is there already, with a white plate. On it goes the desktop below us with what the pen has drawn, enlarged as in canvas.cpp: between
  // the pixels, and at the edge of the screen it goes on with the last ones.
  // The copy in the presenter view shows the same, only smaller.
  void PaintLens(size_t i, const QRect& r, const Canvas::Copy* c) {
    Place& q = places[i];
    Canvas::LensView v;
    if (!canvas.LensAt(i, &v) || q.lensFrom.isEmpty()) return;
    Display* d = x.d;
    const QRect from = q.lensFrom;
    // Where it goes, its middle there, and how much larger than the desktop it is there.
    const double scale = c ? double(c->at.width()) / c->part.width() : 1, zoom = v.zoom * scale;
    const QRect at = c ? Smaller(*c, q.lensAt) : q.lensAt;
    const double mx = c ? c->at.x() + (v.x - c->part.x()) * scale : v.x, my = c ? c->at.y() + (v.y - c->part.y()) * scale : v.y;
    if (at.isEmpty()) return;
    Drop(small);  // exactly as large as the picture, or its edge would not go on
    Room(small, from.size());
    if (!under.Empty()) under.Draw(small.picture, from.translated(q.at.topLeft()));
    if (canvas.HasInk()) {
      uint32_t* px = pixels.Get(size_t(from.width()) * size_t(from.height()));
      ink.Paint(i, from, px, from.width());
      Bitmap b;
      Room(b, from.size());
      pixels.Put(b.map, gc, QRect(QPoint(), from.size()));
      XRenderComposite(d, PictOpOver, b.picture, 0, small.picture, 0, 0, 0, 0, 0, 0, unsigned(from.width()), unsigned(from.height()));
      Drop(b);
    }
    XTransform t{};
    t.matrix[0][0] = t.matrix[1][1] = XDoubleToFixed(1 / zoom);
    t.matrix[0][2] = XDoubleToFixed(v.x + (at.x() - mx) / zoom - from.x());
    t.matrix[1][2] = XDoubleToFixed(v.y + (at.y() - my) / zoom - from.y());
    t.matrix[2][2] = XDoubleToFixed(1);
    XRenderSetPictureTransform(d, small.picture, &t);
    XRenderSetPictureFilter(d, small.picture, FilterBilinear, nullptr, 0);
    XRenderPictureAttributes a{};
    a.repeat = RepeatPad;
    XRenderChangePicture(d, small.picture, CPRepeat, &a);
    XRenderComposite(d, PictOpOver, small.picture, Mask(glasses[c != nullptr], at.size(), mx - at.x(), my - at.y(), v.shape.glass, scale, v.opacity),
                     back.picture, 0, 0, 0, 0, at.x() - r.x(), at.y() - r.y(), unsigned(at.width()), unsigned(at.height()));
  }

  static QRect Smaller(const Canvas::Copy& c, const QRect& r) {
    if (r.isEmpty()) return {};
    const double sx = double(c.at.width()) / c.part.width(), sy = double(c.at.height()) / c.part.height();
    return QRectF((r.x() - c.part.x()) * sx, (r.y() - c.part.y()) * sy, r.width() * sx, r.height() * sy).toAlignedRect().translated(c.at.topLeft()) & c.at;
  }

  // What the desktop looks like here without us. Only now and then: all of it goes through the connection.
  QImage PictureOf(const QRect& r) {
    if (r.isEmpty() || under.Empty()) return {};
    Bitmap b;
    Room(b, r.size());
    under.Draw(b.picture, r);
    XImage* i = XGetImage(x.d, b.map, 0, 0, unsigned(r.width()), unsigned(r.height()), AllPlanes, ZPixmap);
    Drop(b);
    if (!i) return {};
    QImage q;
    if (i->bits_per_pixel == 32) q = QImage(reinterpret_cast<const uchar*>(i->data), i->width, i->height, i->bytes_per_line, QImage::Format_RGB32).copy();
    XDestroyImage(i);
    return q;
  }

  Picture Mask(Glass& m, QSize size, double cx, double cy, const Outline& form, double scale, float opacity) {
    const int alpha = int(opacity * 255 + 0.5f);
    if (m.picture && m.size == size && m.x == cx && m.y == cy && m.scale == scale && m.form.halfW == form.halfW && m.form.halfH == form.halfH &&
        m.form.corner == form.corner && m.alpha == alpha)
      return m.picture;
    if (m.picture) XRenderFreePicture(x.d, m.picture);
    const int w = size.width(), h = size.height();
    const float halfW = float(form.halfW * scale), halfH = float(form.halfH * scale), corner = float(form.corner * scale);
    uint32_t* px = pixels.Get(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
      for (int k = 0; k < w; ++k) {
        const float dx = float(k + 0.5 - cx), dy = float(y + 0.5 - cy);
        px[size_t(y) * size_t(w) + size_t(k)] = Premul(0, int(Clamp(0.5f - FarFrom(dx, dy, halfW, halfH, corner), 0.f, 1.f) * float(alpha) + 0.5f));
      }
    const Pixmap map = XCreatePixmap(x.d, x.root, unsigned(w), unsigned(h), 32);
    pixels.Put(map, gc, QRect(0, 0, w, h));
    m = {XRenderCreatePicture(x.d, map, x.argb32, 0, nullptr), size, cx, cy, scale, form, alpha};
    XFreePixmap(x.d, map);  // the picture keeps it
    return m.picture;
  }

  // ------------------------------------------------------------------ events
  void Events() {
    if (handling) return;
    handling = true;
    while (XPending(x.d)) {
      XEvent e;
      XNextEvent(x.d, &e);
      Handle(e);
    }
    bool tick = false;
    for (const Place& p : places)
      while (p.ticks) {
        xcb_generic_event_t* g = xcb_poll_for_special_event(x.c, p.ticks);
        if (!g) break;
        tick |= reinterpret_cast<xcb_present_complete_notify_event_t*>(g)->serial == serial;
        free(g);
      }
    if (tick && ticking) Tick(false);
    if (windows.ManagerChanged() && windows.Sees() != sees) {
      sees = !sees;
      Log("x11: %s", sees ? "there is a window manager" : "the window manager has gone");
      host->AbilitiesChanged();
    }
    if (windows.TakeStrutsChanged()) areasStale = true;
    XFlush(x.d);
    handling = false;
  }

  void Handle(XEvent& e) {
    if (others.Handle(e) || e.type == GenericEvent) return;
    if (under.Handle(e)) return Want();
    if (x.fixes >= 0 && e.type == x.fixes + XFixesSelectionNotify) return Recompose();
    if (x.randr >= 0 && (e.type == x.randr + RRScreenChangeNotify || e.type == x.randr + RRNotify)) {
      XRRUpdateConfiguration(&e);
      return settle.start(kSettle);
    }
    if (x.xkb >= 0 && e.type == x.xkb) {
      const auto& k = reinterpret_cast<XkbEvent&>(e);
      if (k.any.xkb_type == XkbMapNotify) XkbRefreshKeyboardMapping(&reinterpret_cast<XkbEvent&>(e).map);
      return others.KeysChanged();
    }
    windows.Handle(e);
    switch (e.type) {
      case MappingNotify:
        XRefreshKeyboardMapping(&e.xmapping);
        return others.KeysChanged();
      case PropertyNotify:
        if (e.xproperty.window != x.root) return;
        if (e.xproperty.atom == x.A("RESOURCE_MANAGER")) settle.start(kSettle);
        if (e.xproperty.atom == x.A("_NET_CURRENT_DESKTOP") || strstr(AtomText(e.xproperty.atom), "WORKAREA")) areasStale = true;
        // Whether one is a program or a screen locker may only be known now.
        if (open && cover && e.xproperty.atom == x.A("_NET_CLIENT_LIST_STACKING")) topsStale = true, Want();
        return;
      case ConfigureNotify:
        if (e.xconfigure.window == x.root) {
          x.desktop = QSize(e.xconfigure.width, e.xconfigure.height);
          return settle.start(kSettle);
        }
        return Restacked(e.xany.window, e.xconfigure.window);
      case CirculateNotify:
        return Restacked(e.xany.window, e.xcirculate.window);
      case MapNotify:
        if (e.xany.window == x.root && !x.Ours(e.xmap.window)) under.Forget(e.xmap.window);  // from now on it has another picture
        return Restacked(e.xany.window, e.xmap.window);
      case UnmapNotify:
        if (e.xany.window == x.root) under.Forget(e.xunmap.window);
        return Restacked(e.xany.window, e.xunmap.window);
      case DestroyNotify:
        if (e.xany.window == x.root) under.Forget(e.xdestroywindow.window);
        return Restacked(e.xany.window, e.xdestroywindow.window);
      case ReparentNotify:
        return Restacked(e.xany.window, e.xreparent.window);
      case Expose:  // somebody was above us. With a compositor everybody keeps his pixels
        for (size_t i = 0; i < places.size() && !composited; ++i)
          if (places[i].w == e.xexpose.window && places[i].shown && e.xexpose.serial >= places[i].painted)
            Paint(i, QRegion(QRect(e.xexpose.x, e.xexpose.y, e.xexpose.width, e.xexpose.height)) & places[i].shape);
        return;
      case ButtonPress:
        if (e.xbutton.button == Button1 && signs.GrabClock({double(e.xbutton.x_root), double(e.xbutton.y_root)})) dragging = true;
        return;
      case MotionNotify:
        if (dragging) signs.DragClock({double(e.xmotion.x_root), double(e.xmotion.y_root)}), Want();
        return;
      case ButtonRelease: {
        if (e.xbutton.button != Button1 || !std::exchange(dragging, false)) return;
        int cx = 0, cy = 0;
        if (signs.DropClock(&cx, &cy)) clock.x = cx, clock.y = cy, host->ClockMoved(cx, cy);
        return Want();
      }
    }
  }

  const char* AtomText(Atom a) {
    auto i = atoms.find(a);
    if (i == atoms.end()) {
      char* name = XGetAtomName(x.d, a);
      i = atoms.emplace(a, name ? name : "").first;
      if (name) XFree(name);
    }
    return i->second.c_str();
  }
  std::map<Atom, std::string> atoms;

  // Only of interest while we have windows ourselves.
  void Restacked(XID told, XID w) {
    if (!open || told != x.root || x.Ours(w)) return;
    topsStale = true;
    Want();
  }

  // A compositor has come or gone: other windows. What was drawn stays.
  void Recompose() {
    const bool now = Compositor();
    if (!open || now == composited) return;
    Log("x11: the compositor has %s", now ? "come" : "gone");
    Close();
    Want();
  }
};

// -------------------------------------------------------------------------- Desktop
X11Desktop::X11Desktop() = default;
X11Desktop::~X11Desktop() = default;

bool X11Desktop::Start(DesktopHost& host) {
  d_ = std::make_unique<Impl>();
  if (d_->Start(host)) return true;
  d_.reset();
  return false;
}
void X11Desktop::Stop() { d_.reset(); }

Abilities X11Desktop::Can() const {
  Abilities a;
  if (!d_) return a;
  a.draws = a.places = a.live = true;
  a.lens = d_->x.below;
  a.sees = d_->sees;
  a.esc = d_->x.xi >= 0 ? Abilities::SeesEsc : Abilities::NoEsc;
  a.paging = d_->x.xi >= 0;
  return a;
}
std::vector<DisplayBox> X11Desktop::Screens() const { return d_ ? d_->screens : std::vector<DisplayBox>(); }
std::vector<WindowInfo> X11Desktop::Windows() const { return d_ ? d_->windows.Get() : std::vector<WindowInfo>(); }
bool X11Desktop::AnimationsOn() const { return !d_ || x11::AnimationsOf(d_->x); }

bool X11Desktop::Pointer(double* x, double* y) {
  Canvas::Point p;
  if (!d_ || !d_->Where(&p)) return false;
  *x = p.x, *y = p.y;
  return true;
}

void X11Desktop::SetLook(const Settings& s) {
  if (!d_) return;
  const OverlayParams look = OverlayParams::From(s);
  for (Canvas* c : {&d_->canvas, &d_->ink, &d_->signs}) c->SetLook(look);
  if (d_->open) d_->Want();
}

void X11Desktop::SetEffect(Effect e) {
  if (!d_) return;
  d_->effect = e;
  d_->canvas.SetEffect(e);
  d_->ink.SetEffect(e);
  d_->others.Motion(e != Effect::None);
  if (e == Effect::None) d_->ShowPointer(true);
  if (e != Effect::None || d_->open) d_->Want();
}

void X11Desktop::SetArea(Area a) {
  if (!d_) return;
  d_->canvas.SetArea(a);
  if (d_->open) d_->Want();
}

void X11Desktop::HideCursor(bool hide) {
  if (!d_) return;
  d_->canvas.HideCursor(hide);
  if (!hide) d_->ShowPointer(true);
  else if (d_->effect != Effect::None) d_->Want();
}

void X11Desktop::ClearInk() {
  if (!d_ || !d_->canvas.HasInk()) return;
  d_->canvas.ClearInk();
  d_->ink.ClearInk();
  d_->Want();
}
bool X11Desktop::HasInk() const { return d_ && d_->canvas.HasInk(); }

void X11Desktop::Toast(const std::wstring& text) {
  if (!d_) return;
  Canvas::Point p;
  if (!d_->Where(&p)) return;
  if (text.empty() && !d_->open) return;
  d_->LookAtAreas();
  d_->signs.Toast(text, NowMs(), p);
  const int at = d_->signs.PlaceAt(p);
  if (!text.empty() && at >= 0) {
    const Canvas::Place& s = d_->signs.Places()[size_t(at)];
    d_->toastOn = at;
    d_->toastAt = signs::ToastPlace(signs::Toast(text, s.size, s.unit).size(), s.size, s.unit);
  }
  d_->Want();
}

void X11Desktop::ShowClock(const ClockView& v, int screen) {
  if (!d_) return;
  const ClockView& o = d_->clock;
  if (d_->clockOn == screen && !d_->areasStale && v.text == o.text && v.look == o.look && v.big == o.big && v.x == o.x && v.y == o.y) return;
  d_->clock = v;
  d_->clockOn = screen;
  d_->LookAtAreas();
  d_->signs.ShowClock(v, screen);
  d_->Want();
}

void X11Desktop::HideClock() {
  if (!d_ || d_->clockOn < 0) return;
  d_->clockOn = -1;
  d_->dragging = false;
  d_->signs.HideClock();
  d_->Want();
}

void X11Desktop::PointerTo(int screen) {
  if (!d_ || screen < 0 || size_t(screen) >= d_->places.size()) return;
  const QPoint c = d_->places[size_t(screen)].at.center();
  XWarpPointer(d_->x.d, kNone, d_->x.root, 0, 0, 0, 0, c.x(), c.y());
  XFlush(d_->x.d);
  if (d_->effect != Effect::None) d_->Want();
}

void X11Desktop::KeepOn(int screen) {
  if (d_) d_->keep = screen;
}

bool X11Desktop::IntoShow() {
  Canvas::Point p;
  if (!d_ || !d_->Where(&p) || !d_->copy.IntoShow(&p.x, &p.y)) return false;
  XWarpPointer(d_->x.d, kNone, d_->x.root, 0, 0, 0, 0, int(std::lround(p.x)), int(std::lround(p.y)));
  XFlush(d_->x.d);
  return true;
}
