// SPDX-License-Identifier: MIT
// Prototype: the effects on KDE Plasma (Wayland) and other compositors with wlr-layer-shell. Qt 6 only for the event
// loop, D-Bus and the tray; the window itself is plain Wayland on a connection of its own.
// Commands come as lines on stdin, see Command(). Everything that happens goes to stdout with CLOCK_MONOTONIC ms.
#include <QtDBus>
#include <QtWidgets>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include <memory>
#include <thread>

#include "mac/overlay_look.h"

#include "fake-input.h"
#include "fractional-scale-v1.h"
#include "viewporter.h"
#include "wlr-virtual-pointer-unstable-v1.h"
#include "wlr-foreign-toplevel-management-unstable-v1.h"
#define namespace namespace_
#include "wlr-layer-shell-unstable-v1.h"
#undef namespace
#include "xdg-output-unstable-v1.h"

static double Now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
#define LOG(...) (printf("%.1f ", Now()), printf(__VA_ARGS__), putchar('\n'), fflush(stdout), (void)0)

static wl_display* dpy;
static wl_compositor* comp;
static wl_shm* shm;
static wl_seat* seat;
static wl_pointer* pointer;
static zwlr_layer_shell_v1* shell;
static wp_viewporter* viewporter;
static wp_fractional_scale_manager_v1* fractional;
static zxdg_output_manager_v1* xdgOut;
static org_kde_kwin_fake_input* fake;
static zwlr_foreign_toplevel_manager_v1* toplevels;
static zwlr_virtual_pointer_manager_v1* vpm;
static zwlr_virtual_pointer_v1* vp;  // wlroots: stands for uinput

enum class Mode { Through, Hover };  // Hover: the window takes the pointer: position, hidden pointer, clicks
static Mode mode = Mode::Through;
static bool verbose = false;
static QPointF pos(-1000, -1000);  // where the circle is, in the desktop's units
static double posAt = 0;           // when we heard of it
static bool wantEffect = false, lens = false;
static float alpha = 0;            // of the fade
static double lastStep = 0;
static OverlayParams params;
static QImage picture;             // of the screen, for the lens
static std::vector<double> frameTimes, drawTimes, delays;
static int pendingClick = 0;       // forwarded once the pointer has left us

struct Buffer {
  wl_buffer* b = nullptr;
  uint32_t* px = nullptr;
  int w = 0, h = 0;
  bool busy = false;
  QRect hole;        // what is not plain dim in it
  uint32_t dim = 0;  // what it is filled with
  bool filled = false;
};

struct Out {
  wl_output* o = nullptr;
  uint32_t name = 0;
  QString label;
  QRect geo;  // in the desktop's units
  wl_surface* s = nullptr;
  zwlr_layer_surface_v1* layer = nullptr;
  wp_viewport* view = nullptr;
  wp_fractional_scale_v1* frac = nullptr;
  int scale120 = 120, scaleInt = 1;
  int w = 0, h = 0;  // from configure
  Buffer buf[3];
  wl_callback* frame = nullptr;
  bool dirty = false, shown = false;
  std::vector<uint32_t> tile;
  int tw = 0, th = 0;
  uint32_t tileDim = 1;
  QRect lastShown;
};
static std::vector<std::unique_ptr<Out>> outs;
static void Draw(Out& o);

static bool Make(Buffer& b, int w, int h) {
  if (b.b && b.w == w && b.h == h) return true;
  if (b.b) wl_buffer_destroy(b.b), munmap(b.px, size_t(b.w) * b.h * 4);
  b = Buffer();
  const size_t n = size_t(w) * h * 4;
  const int fd = memfd_create("overlay", MFD_CLOEXEC);
  if (fd < 0 || ftruncate(fd, off_t(n))) return false;
  b.px = static_cast<uint32_t*>(mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
  wl_shm_pool* p = wl_shm_create_pool(shm, fd, int(n));
  b.b = wl_shm_pool_create_buffer(p, 0, w, h, w * 4, WL_SHM_FORMAT_ARGB8888);
  wl_shm_pool_destroy(p);
  close(fd);
  b.w = w, b.h = h;
  static const wl_buffer_listener l{[](void* d, wl_buffer*) { static_cast<Buffer*>(d)->busy = false; }};
  wl_buffer_add_listener(b.b, &l, &b);
  return true;
}

static void InputRegion(Out& o, bool take) {
  if (take) return wl_surface_set_input_region(o.s, nullptr);  // everything
  wl_region* r = wl_compositor_create_region(comp);
  wl_surface_set_input_region(o.s, r);
  wl_region_destroy(r);
}

static void Unmap(Out& o) {
  if (!o.shown) return;
  if (o.frame) wl_callback_destroy(o.frame), o.frame = nullptr;
  if (o.view) wp_viewport_destroy(o.view);
  if (o.frac) wp_fractional_scale_v1_destroy(o.frac);
  zwlr_layer_surface_v1_destroy(o.layer);
  wl_surface_destroy(o.s);
  o.view = nullptr, o.frac = nullptr, o.layer = nullptr, o.s = nullptr;
  o.w = o.h = 0, o.shown = false;
  for (Buffer& b : o.buf) b.busy = false;
}

static void Map(Out& o) {
  if (o.shown) return;
  o.s = wl_compositor_create_surface(comp);
  o.layer = zwlr_layer_shell_v1_get_layer_surface(shell, o.s, o.o, 3, "freelight");
  zwlr_layer_surface_v1_set_anchor(o.layer, 15);
  zwlr_layer_surface_v1_set_exclusive_zone(o.layer, -1);  // over panels, too
  zwlr_layer_surface_v1_set_keyboard_interactivity(o.layer, 0);
  static const zwlr_layer_surface_v1_listener l{
      [](void* d, zwlr_layer_surface_v1* s, uint32_t serial, uint32_t w, uint32_t h) {
        Out& o = *static_cast<Out*>(d);
        zwlr_layer_surface_v1_ack_configure(s, serial);
        LOG("configure %s %ux%u", qPrintable(o.label), w, h);
        o.w = int(w), o.h = int(h);
        Draw(o);
      },
      [](void* d, zwlr_layer_surface_v1*) { LOG("layer surface closed"); Unmap(*static_cast<Out*>(d)); }};
  zwlr_layer_surface_v1_add_listener(o.layer, &l, &o);
  if (viewporter) o.view = wp_viewporter_get_viewport(viewporter, o.s);
  if (fractional && o.view) {
    o.frac = wp_fractional_scale_manager_v1_get_fractional_scale(fractional, o.s);
    static const wp_fractional_scale_v1_listener f{[](void* d, wp_fractional_scale_v1*, uint32_t v) {
      Out& o = *static_cast<Out*>(d);
      if (o.scale120 != int(v)) LOG("scale %s %.3f", qPrintable(o.label), v / 120.);
      o.scale120 = int(v);
      if (o.w) Draw(o);
    }};
    wp_fractional_scale_v1_add_listener(o.frac, &f, &o);
  }
  InputRegion(o, mode == Mode::Hover);
  wl_surface_commit(o.s);
  o.shown = true;
}

static void Draw(Out& o) {
  if (!o.shown || !o.w) return;
  if (o.frame) { o.dirty = true; return; }  // wait for the screen
  o.dirty = false;
  const double t0 = Now();
  const double scale = o.frac ? o.scale120 / 120. : o.scaleInt;
  const int W = int(o.w * scale + 0.5), H = int(o.h * scale + 0.5);
  Buffer* b = nullptr;
  for (Buffer& c : o.buf)
    if (!c.busy) { b = &c; break; }
  if (!b) { LOG("no free buffer"); o.dirty = true; }
  if (!b || !Make(*b, W, H)) return;
  // the fade
  const double now = Now();
  alpha = FadeStep(alpha, wantEffect ? 1.f : 0.f, float(std::min(now - lastStep, 34.)));
  lastStep = now;
  const float a = Smooth01(alpha);
  const uint32_t dim = lens ? 0 : uint32_t(DimAlpha(params) * a + 0.5f) << 24;
  QRect full;
  if (!b->filled || b->dim != dim) {
    std::fill(b->px, b->px + size_t(W) * H, dim);
    b->filled = true, b->dim = dim, b->hole = QRect(), full = QRect(0, 0, W, H);
  }
  QRect hole;
  const QPointF c = (pos - QPointF(o.geo.topLeft())) * scale;
  if (!lens) {
    const HoleShape shape = HoleFor(params, false, float(scale));
    if (o.tw != HoleTileW(shape) || o.tileDim != dim) {
      o.tw = HoleTileW(shape), o.th = HoleTileH(shape), o.tileDim = dim;
      o.tile.resize(size_t(o.tw) * o.th);
      DrawHoleTile(o.tile.data(), shape, dim);
    }
    hole = QRect(int(std::floor(c.x() + 0.5)) - o.tw / 2, int(std::floor(c.y() + 0.5)) - o.th / 2, o.tw, o.th);
  } else {
    const LensShape shape = LensFor(params, float(scale));
    const int L = shape.Side();
    if (o.tw != L) o.tile.resize(size_t(L) * L), DrawLensFrame(o.tile.data(), shape), o.tw = o.th = L, o.tileDim = 1;
    hole = QRect(int(std::floor(c.x() + 0.5)) - L / 2, int(std::floor(c.y() + 0.5)) - L / 2, L, L);
  }
  const QRect all(0, 0, W, H);
  const QRect old = b->hole & all, now_ = hole & all;
  for (int y = old.top(); y <= old.bottom(); ++y) std::fill_n(b->px + size_t(y) * W + old.left(), old.width(), dim);
  for (int y = now_.top(); y <= now_.bottom(); ++y)
    std::copy_n(o.tile.data() + size_t(y - hole.top()) * o.tw + (now_.left() - hole.left()), now_.width(), b->px + size_t(y) * W + now_.left());
  if (lens && !picture.isNull()) {
    const LensShape shape = LensFor(params, float(scale));
    const double zoom = params.zoomTenths / 10., R = shape.radius;
    const double pw = double(picture.width()) / W;
    for (int y = now_.top(); y <= now_.bottom(); ++y)
      for (int x = now_.left(); x <= now_.right(); ++x) {
        const double dx = x + 0.5 - c.x(), dy = y + 0.5 - c.y();
        if (dx * dx + dy * dy > R * R) continue;
        const int sx = Clamp(int((c.x() + dx / zoom) * pw), 0, picture.width() - 1);
        const int sy = Clamp(int((c.y() + dy / zoom) * pw), 0, picture.height() - 1);
        b->px[size_t(y) * W + x] = reinterpret_cast<const uint32_t*>(picture.constScanLine(sy))[sx] | 0xFF000000;
      }
  }
  // What has changed on the screen is not only what has changed in this buffer: the last one shown had its own hole.
  const QRect changed[3] = {full, old | now_, o.lastShown};
  for (const QRect& r : changed)
    if (!r.isEmpty()) wl_surface_damage_buffer(o.s, r.x(), r.y(), r.width(), r.height());
  o.lastShown = now_;
  b->hole = now_;
  if (o.view) wp_viewport_set_destination(o.view, o.w, o.h);
  else wl_surface_set_buffer_scale(o.s, int(scale));
  wl_surface_attach(o.s, b->b, 0, 0);
  b->busy = true;
  o.frame = wl_surface_frame(o.s);
  static const wl_callback_listener l{[](void* d, wl_callback* cb, uint32_t) {
    Out& o = *static_cast<Out*>(d);
    wl_callback_destroy(cb);
    o.frame = nullptr;
    frameTimes.push_back(Now());
    const bool fading = alpha != (wantEffect ? 1.f : 0.f);
    if (!wantEffect && alpha <= 0) return Unmap(o);
    if (fading || o.dirty) Draw(o);
  }};
  wl_callback_add_listener(o.frame, &l, &o);
  wl_surface_commit(o.s);
  drawTimes.push_back(Now() - t0);
  if (posAt) delays.push_back(Now() - posAt), posAt = 0;
}

static void DrawAll() {
  for (auto& o : outs) Draw(*o);
  wl_display_flush(dpy);
}

static void MovedTo(QPointF p) {
  pos = p;
  if (!posAt) posAt = Now();
  DrawAll();
}

// ------------------------------------------------------------------ the pointer, while the window takes it
static Out* under;
static void Nudge() {  // compositors only look again who is under the pointer when it moves
  wl_display_roundtrip(dpy);
  for (int d : {1, -1}) {
    if (fake) org_kde_kwin_fake_input_pointer_motion(fake, wl_fixed_from_int(d), 0);
    else if (vp) zwlr_virtual_pointer_v1_motion(vp, uint32_t(Now()), wl_fixed_from_int(d), 0), zwlr_virtual_pointer_v1_frame(vp);
  }
}
static void Forward() {  // the pointer has left us: what was clicked goes to the window below
  if (!pendingClick) return;
  LOG("forward click %d", pendingClick);
  if (fake) {
    org_kde_kwin_fake_input_button(fake, uint32_t(pendingClick), 1);
    org_kde_kwin_fake_input_button(fake, uint32_t(pendingClick), 0);
  }
  else if (vp) {
    for (int s : {1, 0}) zwlr_virtual_pointer_v1_button(vp, uint32_t(Now()), uint32_t(pendingClick), uint32_t(s)), zwlr_virtual_pointer_v1_frame(vp);
  }
  pendingClick = 0;
  QTimer::singleShot(30, [] {  // and we take it again
    if (mode != Mode::Hover) return;
    for (auto& o : outs) if (o->shown) InputRegion(*o, true), wl_surface_commit(o->s);
    Nudge();
    wl_display_flush(dpy);
  });
}
static const wl_pointer_listener pointerListener{
    [](void*, wl_pointer* p, uint32_t serial, wl_surface* s, wl_fixed_t x, wl_fixed_t y) {
      wl_pointer_set_cursor(p, serial, nullptr, 0, 0);
      for (auto& o : outs) if (o->s == s) under = o.get();
      LOG("pointer enter %.1f %.1f", wl_fixed_to_double(x), wl_fixed_to_double(y));
      if (under) MovedTo(QPointF(wl_fixed_to_double(x), wl_fixed_to_double(y)) + under->geo.topLeft());
    },
    [](void*, wl_pointer*, uint32_t, wl_surface*) { LOG("pointer leave"); under = nullptr; Forward(); },
    [](void*, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) {
      if (verbose) LOG("motion %.1f %.1f", wl_fixed_to_double(x), wl_fixed_to_double(y));
      if (under) MovedTo(QPointF(wl_fixed_to_double(x), wl_fixed_to_double(y)) + under->geo.topLeft());
    },
    [](void*, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) {
      LOG("pointer button %u %u", button, state);
      if (state) return;
      pendingClick = int(button);
      for (auto& o : outs) if (o->shown) InputRegion(*o, false), wl_surface_commit(o->s);
      Nudge();
      wl_display_flush(dpy);
    },
    [](void*, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t v) { LOG("pointer axis %u %.1f", axis, wl_fixed_to_double(v)); },
    [](void*, wl_pointer*) {}, [](void*, wl_pointer*, uint32_t) {}, [](void*, wl_pointer*, uint32_t, uint32_t) {},
    [](void*, wl_pointer*, uint32_t, int32_t) {}, [](void*, wl_pointer*, uint32_t, int32_t) {}, [](void*, wl_pointer*, uint32_t, uint32_t) {}};

// ------------------------------------------------------------------ the globals
static void AddOut(wl_registry* r, uint32_t n) {
  auto o = std::make_unique<Out>();
  o->name = n;
  o->o = static_cast<wl_output*>(wl_registry_bind(r, n, &wl_output_interface, 3));
  static const wl_output_listener l{
      [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
      [](void*, wl_output*, uint32_t, int32_t, int32_t, int32_t) {}, [](void*, wl_output*) {},
      [](void* d, wl_output*, int32_t f) { static_cast<Out*>(d)->scaleInt = f; }, [](void*, wl_output*, const char*) {},
      [](void*, wl_output*, const char*) {}};
  wl_output_add_listener(o->o, &l, o.get());
  outs.push_back(std::move(o));
}
static void Global(void*, wl_registry* r, uint32_t n, const char* i, uint32_t v) {
  auto is = [&](const wl_interface& f) { return !strcmp(i, f.name); };
  auto bind = [&](const wl_interface& f, uint32_t max) { return wl_registry_bind(r, n, &f, std::min(v, max)); };
  if (is(wl_compositor_interface)) comp = (wl_compositor*)bind(wl_compositor_interface, 4);
  if (is(wl_shm_interface)) shm = (wl_shm*)bind(wl_shm_interface, 1);
  if (is(wl_seat_interface)) seat = (wl_seat*)bind(wl_seat_interface, 5);
  if (is(zwlr_layer_shell_v1_interface)) shell = (zwlr_layer_shell_v1*)bind(zwlr_layer_shell_v1_interface, 3);
  if (is(wp_viewporter_interface)) viewporter = (wp_viewporter*)bind(wp_viewporter_interface, 1);
  if (is(wp_fractional_scale_manager_v1_interface)) fractional = (wp_fractional_scale_manager_v1*)bind(wp_fractional_scale_manager_v1_interface, 1);
  if (is(zxdg_output_manager_v1_interface)) xdgOut = (zxdg_output_manager_v1*)bind(zxdg_output_manager_v1_interface, 3);
  if (is(org_kde_kwin_fake_input_interface)) fake = (org_kde_kwin_fake_input*)bind(org_kde_kwin_fake_input_interface, 4);
  if (is(zwlr_foreign_toplevel_manager_v1_interface)) toplevels = (zwlr_foreign_toplevel_manager_v1*)bind(zwlr_foreign_toplevel_manager_v1_interface, 3);
  if (is(zwlr_virtual_pointer_manager_v1_interface)) vpm = (zwlr_virtual_pointer_manager_v1*)bind(zwlr_virtual_pointer_manager_v1_interface, 1);
  if (is(wl_output_interface)) AddOut(r, n);
}

// wlroots: the windows, their states and programs
struct Top { QString app, title, state; };
static const zwlr_foreign_toplevel_handle_v1_listener topListener{
    [](void* d, zwlr_foreign_toplevel_handle_v1*, const char* t) { static_cast<Top*>(d)->title = t; },
    [](void* d, zwlr_foreign_toplevel_handle_v1*, const char* t) { static_cast<Top*>(d)->app = t; },
    [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {}, [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
    [](void* d, zwlr_foreign_toplevel_handle_v1*, wl_array* a) {
      QString& s = static_cast<Top*>(d)->state;
      s.clear();
      for (size_t i = 0; i < a->size / 4; ++i) s += QStringList{"maximized ", "minimized ", "ACTIVE ", "FULLSCREEN "}.value(int(static_cast<uint32_t*>(a->data)[i]));
    },
    [](void* d, zwlr_foreign_toplevel_handle_v1*) { Top& t = *static_cast<Top*>(d); LOG("toplevel app=%s title=%s %s", qPrintable(t.app), qPrintable(t.title), qPrintable(t.state)); },
    [](void* d, zwlr_foreign_toplevel_handle_v1*) { LOG("toplevel closed %s", qPrintable(static_cast<Top*>(d)->app)); },
    [](void*, zwlr_foreign_toplevel_handle_v1*, zwlr_foreign_toplevel_handle_v1*) {}};
static const zwlr_foreign_toplevel_manager_v1_listener topsListener{
    [](void*, zwlr_foreign_toplevel_manager_v1*, zwlr_foreign_toplevel_handle_v1* h) { zwlr_foreign_toplevel_handle_v1_add_listener(h, &topListener, new Top); },
    [](void*, zwlr_foreign_toplevel_manager_v1*) {}};

// ------------------------------------------------------------------ D-Bus: a KWin script tells us, screenshots, Esc
class Listener : public QDBusVirtualObject {
 public:
  QString introspect(const QString&) const override { return {}; }
  bool handleMessage(const QDBusMessage& m, const QDBusConnection&) override {
    const auto a = m.arguments();
    if (m.member() == "Pos" && a.size() == 2) {
      if (verbose) LOG("script pos %.1f %.1f", a[0].toDouble(), a[1].toDouble());
      if (mode == Mode::Through) MovedTo({a[0].toDouble(), a[1].toDouble()});
    } else {
      QStringList s;
      for (const auto& v : a) s << v.toString();
      LOG("script %s: %s", qPrintable(m.member()), qPrintable(s.join(" | ")));
    }
    return true;
  }
};
static void Script(const QString& file, const QString& name, bool declarative) {
  QDBusInterface s("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting");
  s.call("unloadScript", name);
  const double t0 = Now();
  QDBusReply<int> r = s.call(declarative ? "loadDeclarativeScript" : "loadScript", QFileInfo(file).absoluteFilePath(), name);
  if (!r.isValid()) return LOG("script failed: %s", qPrintable(r.error().message()));
  QDBusMessage a;
  for (const QString& p : {QString("/%1").arg(r.value()), QString("/Scripting/Script%1").arg(r.value())}) {  // Plasma 5, Plasma 6
    a = QDBusInterface("org.kde.KWin", p, "org.kde.kwin.Script").call("run");
    if (a.type() != QDBusMessage::ErrorMessage) break;
  }
  LOG("script %d run: %s, took %.1f ms", r.value(), qPrintable(a.errorMessage()), Now() - t0);
}

static void Shot(const QString& how, const QString& file, bool cursor) {  // how: a method of ScreenShot2
  int fd[2];
  if (pipe2(fd, O_CLOEXEC)) return;
  QDBusMessage m = QDBusMessage::createMethodCall("org.kde.KWin", "/org/kde/KWin/ScreenShot2", "org.kde.KWin.ScreenShot2", how.section(':', 0, 0));
  QVariantList a;
  if (how.contains(':')) a << how.section(':', 1);
  a << QVariantMap{{"native-resolution", true}, {"include-cursor", cursor}} << QVariant::fromValue(QDBusUnixFileDescriptor(fd[1]));
  close(fd[1]);
  m.setArguments(a);
  const double t0 = Now();
  auto data = std::make_shared<QByteArray>();
  auto* w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m));
  a.clear(), m = QDBusMessage();
  QObject::connect(w, &QDBusPendingCallWatcher::finished, [=] {
    QDBusPendingReply<QVariantMap> r = *w;
    if (r.isError()) LOG("shot %s refused: %s %s", qPrintable(how), qPrintable(r.error().name()), qPrintable(r.error().message()));
    const double t1 = Now();
    w->deleteLater();
    if (r.isError()) { close(fd[0]); return; }
    const QVariantMap v = r.value();
    const int W = v["width"].toInt(), H = v["height"].toInt(), stride = v["stride"].toInt();
    // KWin writes after the reply. (Not until the end of the file: the message still holds the other end.)
    data->resize(qsizetype(stride) * H);
    qsizetype at = 0;
    for (ssize_t n; at < data->size() && (n = read(fd[0], data->data() + at, size_t(data->size() - at))) > 0;) at += n;
    close(fd[0]);
    LOG("shot %s %dx%d format %d, %lld bytes: reply after %.1f ms, all of it after %.1f ms", qPrintable(how), W, H, v["format"].toInt(), (long long)data->size(), t1 - t0, Now() - t0);
    if (data->size() < qsizetype(stride) * H || !W) return;
    picture = QImage(reinterpret_cast<const uchar*>(data->constData()), W, H, stride, QImage::Format(v["format"].toInt())).copy().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (!file.isEmpty()) picture.save(file);
    DrawAll();
  });
}

class Esc : public QObject {  // Esc as a global shortcut, only while an effect is on
  Q_OBJECT
 public:
  const QStringList id{"freelight-versuch", "end-effect", "Freelight", "End the effect"};
  void Grab(bool on) {
    QDBusInterface g("org.kde.kglobalaccel", "/kglobalaccel", "org.kde.KGlobalAccel");
    const double t0 = Now();
    if (!on) {
      QDBusReply<bool> r = g.call("unregister", id[0], id[1]);
      return LOG("esc let go: %d %s", r.value(), qPrintable(r.error().message()));
    }
    g.call("doRegister", id);
    QDBusMessage m = QDBusMessage::createMethodCall("org.kde.kglobalaccel", "/kglobalaccel", "org.kde.KGlobalAccel", "setShortcut");
    m << id << QVariant::fromValue(QList<int>{int(Qt::Key_Escape)}) << uint(2 | 4);
    const QDBusMessage r = QDBusConnection::sessionBus().call(m);
    const bool ok = QDBusConnection::sessionBus().connect("org.kde.kglobalaccel", "/component/freelight_versuch", "org.kde.kglobalaccel.Component",
                                                          "globalShortcutPressed", this, SLOT(Pressed(QString, QString, qlonglong)));
    QList<int> got;
    if (!r.arguments().isEmpty()) got = qdbus_cast<QList<int>>(r.arguments()[0]);
    LOG("esc grabbed: %x %s, connected %d, took %.1f ms", got.value(0), qPrintable(r.errorMessage()), ok, Now() - t0);
  }
 public slots:
  void Pressed(QString c, QString a, qlonglong) { LOG("ESC through the global shortcut (%s %s)", qPrintable(c), qPrintable(a)); }
};
static Esc* esc;

// A second process that only waits for our end: KWin 5 would keep Esc grabbed after a crash, for every program.
static void Guard() {
  int p[2];
  if (pipe(p)) return;
  if (fork()) { close(p[0]); fcntl(p[1], F_SETFD, FD_CLOEXEC); return; }
  close(p[1]);
  setsid();
  for (int fd : {0}) close(fd);
  char c;
  while (read(p[0], &c, 1) > 0) {}
  execlp("gdbus", "gdbus", "call", "--session", "--dest", "org.kde.kglobalaccel", "--object-path", "/kglobalaccel", "--method",
         "org.kde.KGlobalAccel.unregister", "freelight-versuch", "end-effect", static_cast<char*>(nullptr));
  _exit(1);
}

static void Stats() {
  auto show = [](const char* n, std::vector<double> v) {
    if (v.empty()) return LOG("%s: none", n);
    std::sort(v.begin(), v.end());
    LOG("%s: n %zu, median %.2f, 95%% %.2f, max %.2f", n, v.size(), v[v.size() / 2], v[v.size() * 95 / 100], v.back());
  };
  std::vector<double> gaps;
  for (size_t i = 1; i < frameTimes.size(); ++i) gaps.push_back(frameTimes[i] - frameTimes[i - 1]);
  show("frame gaps ms", gaps), show("drawing ms", drawTimes), show("heard -> committed ms", delays);
  frameTimes.clear(), drawTimes.clear(), delays.clear();
  timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
  LOG("cpu used %.1f ms", t.tv_sec * 1e3 + t.tv_nsec / 1e6);
}

static void Command(const QStringList& c) {
  const QString& k = c[0];
  if (k == "spot" || k == "lens") {
    lens = k == "lens", wantEffect = true, lastStep = Now();
    for (auto& o : outs) Map(*o);
    for (auto& o : outs) for (Buffer& b : o->buf) b.filled = false;  // the other effect may still be in it
    for (auto& o : outs) o->tw = 0;
    DrawAll();
  } else if (k == "off") wantEffect = false, lastStep = Now(), DrawAll();
  else if (k == "mode") {
    mode = c.value(1) == "hover" ? Mode::Hover : Mode::Through;
    for (auto& o : outs) if (o->shown) InputRegion(*o, mode == Mode::Hover), wl_surface_commit(o->s);
    wl_display_flush(dpy);
  } else if (k == "at") MovedTo({c.value(1).toDouble(), c.value(2).toDouble()});
  else if (k == "script") Script(c.value(1), "freelight", false);
  else if (k == "qml") Script(c.value(1), "freelight", true);
  else if (k == "unscript") QDBusInterface("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting").call("unloadScript", "freelight");
  else if (k == "shot") Shot(c.value(1), c.value(2), c.value(3) == "cursor");
  else if (k == "esc") esc->Grab(c.value(1) == "on");
  else if (k == "stats") Stats();
  else if (k == "verbose") verbose = c.value(1) != "off";
  else if (k == "say") LOG("== %s", qPrintable(c.mid(1).join(' ')));
  else if (k == "quit") qApp->quit();
  else LOG("what? %s", qPrintable(k));
}

int main(int argc, char** argv) {
  Guard();
  std::unique_ptr<QCoreApplication> app(argc > 1 ? new QApplication(argc, argv) : new QCoreApplication(argc, argv));
  QCoreApplication& a = *app;
  if (argc > 1) QGuiApplication::setDesktopFileName("versuch-overlay"), QGuiApplication::setQuitOnLastWindowClosed(false);
  dpy = wl_display_connect(nullptr);
  if (!dpy) return puts("no display"), 1;
  wl_registry* r = wl_display_get_registry(dpy);
  static const wl_registry_listener rl{Global, [](void*, wl_registry*, uint32_t) {}};
  wl_registry_add_listener(r, &rl, nullptr);
  wl_display_roundtrip(dpy);
  for (auto& o : outs) {
    static const zxdg_output_v1_listener l{
        [](void* d, zxdg_output_v1*, int32_t x, int32_t y) { static_cast<Out*>(d)->geo.moveTo(x, y); },
        [](void* d, zxdg_output_v1*, int32_t w, int32_t h) { static_cast<Out*>(d)->geo.setSize({w, h}); }, [](void*, zxdg_output_v1*) {},
        [](void* d, zxdg_output_v1*, const char* n) { static_cast<Out*>(d)->label = n; }, [](void*, zxdg_output_v1*, const char*) {}};
    if (xdgOut) zxdg_output_v1_add_listener(zxdg_output_manager_v1_get_xdg_output(xdgOut, o->o), &l, o.get());
  }
  static const wl_seat_listener sl{[](void*, wl_seat* s, uint32_t caps) {  // there may be no mouse yet
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !pointer) pointer = wl_seat_get_pointer(s), wl_pointer_add_listener(pointer, &pointerListener, nullptr);
    if (!(caps & WL_SEAT_CAPABILITY_POINTER) && pointer) wl_pointer_release(pointer), pointer = nullptr;
  }, [](void*, wl_seat*, const char*) {}};
  if (seat) wl_seat_add_listener(seat, &sl, nullptr);
  if (toplevels) zwlr_foreign_toplevel_manager_v1_add_listener(toplevels, &topsListener, nullptr);
  if (fake) org_kde_kwin_fake_input_authenticate(fake, "versuch", "test");
  if (vpm) vp = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(vpm, seat);
  wl_display_roundtrip(dpy);
  LOG("layer shell %d, viewporter %d, fractional %d, fake input %d, toplevels %d", !!shell, !!viewporter, !!fractional, !!fake, !!toplevels);
  for (auto& o : outs) LOG("output %s %d,%d %dx%d scale %d", qPrintable(o->label), o->geo.x(), o->geo.y(), o->geo.width(), o->geo.height(), o->scaleInt);
  QSocketNotifier n(wl_display_get_fd(dpy), QSocketNotifier::Read);
  QObject::connect(&n, &QSocketNotifier::activated, [&] {
    if (wl_display_dispatch(dpy) < 0) { LOG("connection lost: %s", strerror(wl_display_get_error(dpy))); a.exit(1); }
    wl_display_flush(dpy);
  });
  Esc e;
  esc = &e;
  Listener listener;
  QDBusConnection bus = QDBusConnection::sessionBus();
  bus.registerService("org.freelight.Versuch");
  bus.registerVirtualObject("/", &listener);
  QSocketNotifier in(0, QSocketNotifier::Read);
  QObject::connect(&in, &QSocketNotifier::activated, [&] {
    char line[400];
    if (!fgets(line, sizeof line, stdin)) { in.setEnabled(false); return; }
    const QStringList c = QString(line).simplified().split(' ');
    if (!c[0].isEmpty()) LOG("> %s", qPrintable(c.join(' '))), Command(c);
  });
  setvbuf(stdin, nullptr, _IONBF, 0);
  std::unique_ptr<QSystemTrayIcon> tray;
  std::unique_ptr<QMenu> menu;
  std::unique_ptr<QWidget> window;
  if (argc > 1) {
    LOG("tray available: %d, platform %s", QSystemTrayIcon::isSystemTrayAvailable(), qPrintable(QGuiApplication::platformName()));
    window.reset(new QLabel("  Freelight settings  \n  (test)  "));
    window->setWindowTitle("Freelight");
    window->resize(500, 300);
    menu.reset(new QMenu);
    menu->addAction("Einstellungen", [&] { LOG("menu: settings"); window->show(); window->raise(); window->activateWindow(); });
    menu->addAction("Pause");
    QPixmap px(64, 64);
    px.fill(QColor(255, 160, 0));
    tray.reset(new QSystemTrayIcon(QIcon(px)));
    tray->setToolTip("Freelight");
    tray->setContextMenu(menu.get());
    QObject::connect(tray.get(), &QSystemTrayIcon::activated, [&](int r) { LOG("tray activated %d", r); window->show(); window->activateWindow(); });
    tray->show();
  }
  return a.exec();
}
#include "overlay.moc"
