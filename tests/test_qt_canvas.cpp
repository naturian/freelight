// SPDX-License-Identifier: MIT
// Linux: the pixels that X11 and KDE show, without either of them: the same as on Windows, nothing left behind, and drawing
// only what has changed gives the same picture as drawing everything.
//   test_qt_canvas [folder]   also writes some pictures there
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>

#include <random>

#include "../qt/canvas.h"
#include "../qt/signs.h"
#include "windows_pixels.h"

static int g_failures = 0;
#define CHECK(...)                                            \
  do {                                                        \
    const bool ok = (__VA_ARGS__);                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #__VA_ARGS__); \
    if (!ok) ++g_failures;                                    \
  } while (0)
#define CHECK_QUIET(...)            \
  do {                              \
    if (!(__VA_ARGS__)) CHECK(!#__VA_ARGS__); \
  } while (0)

namespace {

const char* g_dir = nullptr;

struct Screen {  // a Canvas and what is on the screen
  Canvas c;
  double now = 1000, x = 700, y = 420;
  bool more = false;
  std::vector<QImage> shown;
  explicit Screen(std::vector<Canvas::Place> places) {
    c.SetPlaces(places);
    for (const auto& p : places) shown.push_back(QImage(p.size, QImage::Format_ARGB32_Premultiplied)), shown.back().fill(0);
  }
  static void Paint(const Canvas& c, size_t i, QImage& to, const QRegion& what) {
    for (const QRect& r : what)
      c.Paint(i, r, reinterpret_cast<uint32_t*>(to.bits()) + r.y() * to.width() + r.x(), to.width());
  }
  void Frame(int n = 1) {
    while (n-- > 0) {
      now += 16;
      more = c.Frame(now, {x, y});
      for (size_t i = 0; i < shown.size(); ++i) Paint(c, i, shown[i], c.Damage(i));
    }
  }
  // The same as everything drawn at once?
  bool Same() {
    for (size_t i = 0; i < shown.size(); ++i) {
      QImage all(shown[i].size(), QImage::Format_ARGB32_Premultiplied);
      Paint(c, i, all, QRect(QPoint(), all.size()));
      if (all != shown[i]) return false;
    }
    return true;
  }
  bool Empty() const {
    for (const QImage& i : shown)
      for (int y = 0; y < i.height(); ++y)
        for (int x = 0; x < i.width(); ++x)
          if (i.pixel(x, y)) return false;
    return true;
  }
  uint32_t At(int x, int y) const { return reinterpret_cast<const uint32_t*>(shown[0].constScanLine(y))[x]; }
  int Alpha(int x, int y) const { return int(At(x, y) >> 24); }
  void Save(const char* name) const {
    if (!g_dir) return;
    QImage i(shown[0].size(), QImage::Format_ARGB32_Premultiplied);
    i.fill(QColor(0xF4, 0xF4, 0xF0));
    QPainter p(&i);
    for (int k = 0; k * 80 < i.width(); ++k) p.fillRect(k * 80 + 8, i.height() / 4 + k * 37 % 200, 64, i.height(), QColor(50, 80 + 12 * (k % 10), 200));
    p.drawImage(0, 0, shown[0]);
    p.end();
    i.save(QString("%1/%2.png").arg(g_dir, name));
  }
};
Canvas::Place Place(double x, double w, double h, double scale, double unit = 0) {
  Canvas::Place p;
  p.x = x, p.w = w, p.h = h, p.size = QSize(int(w * scale), int(h * scale)), p.unit = unit ? unit : scale;
  return p;
}
int Differ(uint32_t a, uint32_t b) {
  int most = 0;
  for (int s = 0; s < 32; s += 8) most = std::max(most, std::abs(int(a >> s & 255) - int(b >> s & 255)));
  return most;
}

void TestDim() {
  printf("the dimmed screen, as on Windows\n");
  for (const Profile& w : kWindows) {
    Screen s({Place(0, 1280, 800, w.scale)});
    s.c.SetEffect(Effect::Spotlight);
    s.x = 700.2, s.y = 420.1;
    s.Frame(12);
    const int k = int(w.scale), cx = 700 * k, cy = 420 * k, W = 1280 * k;
    int off = 0;
    for (int x = 0; cx + x < W; ++x) {
      const int at = x - w.from, want = at < 0 ? 0 : at < int(w.a.size()) ? w.a[size_t(at)] : 183;
      off = std::max({off, std::abs(s.Alpha(cx + x, cy) - want), std::abs(s.Alpha(std::max(cx - 1 - x, 0), cy) - (cx - 1 - x < 0 ? 183 : want))});
    }
    printf("  spotlight at %dx: differs from Windows by at most %d of 255\n", k, off);
    CHECK(off <= 1 && s.Alpha(0, 0) == 183 && s.c.Shown(0));
    s.Save("spotlight");
  }
}

void TestArea() {
  printf("an area that is drawn\n");
  Screen s({Place(0, 640, 400, 1.5), Place(640, 512, 320, 1)});
  OverlayParams look;
  look.steady = 0;
  const uint32_t dim = uint32_t(DimAlpha(look)) << 24;
  s.c.SetLook(look);
  const auto is = [&](int x0, int y0, int x1, int y1) {  // as if its whole picture had been drawn
    const AreaHole a = HoleForArea(look, x0, y0, x1, y1, 1.5f);
    const int w = HoleTileW(a.shape), h = HoleTileH(a.shape);
    std::vector<uint32_t> px(size_t(w) * size_t(h));
    DrawHoleTile(px.data(), a.shape, dim);
    for (int y = 0; y < s.shown[0].height(); ++y)
      for (int x = 0; x < s.shown[0].width(); ++x) {
        const int tx = x - (a.x - w / 2), ty = y - (a.y - h / 2);
        if (s.At(x, y) != (tx >= 0 && ty >= 0 && tx < w && ty < h ? px[size_t(ty) * size_t(w) + size_t(tx)] : dim)) return false;
      }
    return true;
  };
  s.x = 100, s.y = 80;
  s.c.SetArea(Area::Drag), s.c.SetEffect(Effect::Spotlight);
  s.Frame(12);
  CHECK(is(150, 120, 150, 120) && s.Alpha(155, 125) < 183 && s.Alpha(140, 110) == 183);
  for (const auto& [x, y] : {std::pair{130, 95}, {400, 300}, {20, 200}, {500, 90}}) {
    s.x = x, s.y = y;
    s.Frame();
    CHECK(is(150, 120, x * 3 / 2, int(std::floor(y * 1.5 + 0.5))) && s.Same());
  }
  s.Save("area");
  s.x = 900;  // onto the other screen: it ends at the edge, and that one stays as it is
  s.Frame(3);
  CHECK(is(150, 120, 960, 135) && !s.c.Shown(1));
  Canvas::Point p{900, 500};
  CHECK(s.c.KeepOn(0, &p) && p.x == 639 && p.y == 399 && !s.c.KeepOn(0, &p));
  CHECK(s.c.KeepOn(1, &p) && p.x == 640 && p.y == 319 && !s.c.KeepOn(-1, &p) && !s.c.KeepOn(2, &p));
  s.x = 400, s.y = 300, s.Frame();
  s.c.SetArea(Area::Stay);
  s.x = 30, s.y = 30;
  s.Frame(3);
  CHECK(is(150, 120, 600, 450));
  s.c.SetEffect(Effect::None);
  s.Frame();
  CHECK(s.Same() && s.Alpha(300, 300) == 0);  // it fades out where it was
  s.Frame(20);
  CHECK(!s.more && s.Empty());
  s.c.SetArea(Area::None), s.c.SetEffect(Effect::Spotlight);
  s.x = 320, s.y = 200, s.Frame(12);
  CHECK(s.Alpha(480, 300) == 0 && s.Alpha(480 + 290, 300) == 183);
  s.c.SetArea(Area::Drag);  // pressed harder: from here on it is drawn, and then it points again
  s.Frame();
  CHECK(is(480, 300, 480, 300) && s.Same());
  s.x = 400, s.y = 260, s.Frame();
  CHECK(is(480, 300, 600, 390) && s.Same());
  s.c.SetArea(Area::None), s.Frame();
  CHECK(s.Same() && s.Alpha(600, 390) == 0 && s.Alpha(600 + 290, 390) == 183 && s.Alpha(600 - 200, 390) == 0);
}

void TestDots() {
  printf("laser dot and pen\n");
  for (const WindowsDot& w : kDots) {
    Screen s({Place(0, 1280, 800, w.scale)});
    s.y = 380;  // the Mac counts from below
    s.c.SetEffect(Effect::Laser);
    if (w.pen) {  // only the tip: the ink is below it
      OverlayParams thin;
      thin.penWidth = 6;
      s.c.SetLook(thin);
      s.c.SetEffect(Effect::Draw);
    }
    s.Frame(12);
    const int cx = w.left + w.side / 2, cy = w.top + w.side / 2, odd = w.side % 2;
    int off = 0;
    for (int i = 0; i < int(w.px.size()); ++i)
      for (const uint32_t v : {s.At(cx + i, cy), s.At(cx - 1 + odd - i, cy), s.At(cx, cy + i), s.At(cx, cy - 1 + odd - i)})
        off = std::max(off, Differ(v, w.px[size_t(i)]));
    printf("  %s at %dx: differs from Windows by at most %d of 255\n", w.pen ? "pen" : "laser dot", w.scale, off);
    CHECK(off <= (w.pen ? 4 : 0));
  }
}

uint32_t Slide(int x, int y) { return x % 40 == 0 ? 0xFF303030 : y % 50 == 0 ? 0xFF20A040 : (x / 80 + y / 90) % 3 == 0 ? 0xFF3060D0 : 0xFFFFFFFF; }

void TestLens() {
  printf("magnifier\n");
  for (const WindowsLens& w : kLenses) {
    Screen s({Place(0, 1280, 800, w.scale)});
    QImage slide(s.shown[0].size(), QImage::Format_RGB32);
    for (int y = 0; y < slide.height(); ++y)
      for (int x = 0; x < slide.width(); ++x) slide.setPixel(x, y, Slide(x, y));
    s.y = 380;
    s.c.SetEffect(Effect::Magnifier);
    s.c.HideCursor(true);
    s.Frame();
    int place = -1, number = -1;
    CHECK(s.more && !s.c.Shown(0) && !s.c.PointerHidden());  // nothing to see yet, so the pointer stays
    CHECK(s.c.WantsPicture(&place, &number) && place == 0 && !s.c.WantsPicture(&place, &number));
    s.c.PictureCame(number, slide);
    s.Frame(12);
    CHECK(s.c.PointerHidden() && s.c.Shown(0) && s.Same());
    const int cx = w.left + w.side / 2, cy = w.top + w.side / 2, R = LensFor({}, float(w.scale)).glass.halfW;
    int off = 0, content = 0;
    for (int i = 0; i < int(w.below.size()); ++i) {  // from where the picture ends
      off = std::max(off, std::abs(s.Alpha(cx, cy + R + i) - w.below[size_t(i)]));
      off = std::max(off, std::abs(s.Alpha(cx, cy - 1 - R - i) - w.above[size_t(i)]));
    }
    for (int y = -R; y < R; ++y)
      for (int x = -R; x < R; ++x) {
        if (std::hypot(x + 0.5, y + 0.5) > R - 1) continue;
        const double u = cx + (x + 0.5) / 2.5 - 0.5, v = cy + (y + 0.5) / 2.5 - 0.5, fx = u - std::floor(u), fy = v - std::floor(v);
        const int a = int(std::floor(u)), b = int(std::floor(v));
        uint32_t want = 0xFF000000;
        for (int sh = 0; sh < 24; sh += 8) {
          const auto ch = [&](int px, int py) { return double(Slide(px, py) >> sh & 255); };
          want |= uint32_t((ch(a, b) * (1 - fx) + ch(a + 1, b) * fx) * (1 - fy) + (ch(a, b + 1) * (1 - fx) + ch(a + 1, b + 1) * fx) * fy) << sh;
        }
        content = std::max(content, Differ(s.At(cx + x, cy + y), want));
      }
    printf("  at %dx: the rim differs from Windows by at most %d, the picture from the slide by %d\n", w.scale, off, content);
    CHECK(off <= 1 && content <= 3);
    s.Save("magnifier");
    s.c.RefreshLens();  // the next slide
    s.Frame();
    CHECK(s.c.WantsPicture(&place, &number) && s.c.Shown(0));
    slide.fill(0xFF00FF00);
    s.c.PictureCame(number, slide);
    s.Frame();
    CHECK(s.At(cx, cy) == 0xFF00FF00 && s.Same());
    s.c.SetEffect(Effect::None);
    s.Frame(20);
    CHECK(!s.more && !s.c.Shown(0) && s.Empty() && !s.c.PointerHidden());
  }
  Screen x({Place(0, 1280, 800, 1)});  // X11 draws what is in it by itself
  x.c.SetLive(true);
  x.c.SetEffect(Effect::Magnifier);
  x.Frame(12);
  Canvas::LensView v;
  int place, number;
  CHECK(x.c.Shown(0) && x.c.LensAt(0, &v) && v.x == 700 && v.zoom == 2.5 && v.opacity == 1.f && !x.c.WantsPicture(&place, &number));
  CHECK(x.At(700, 420) == 0xFFFFFFFF && x.more);
}

// Not round: half as wide and high as said, with the corners cut, and in the glass the slide is enlarged up to the edge.
void TestForms() {
  printf("square and wide\n");
  for (const int ratio : {10, 25})
    for (const int scale : {1, 2}) {
      const bool wide = ratio > 10;
      OverlayParams look;
      look.spotForm = look.lensForm = int(Form::Angular);
      look.spotRatio = look.lensRatio = ratio;
      look.softness = 0;
      Screen s({Place(0, 1280, 800, scale)});
      s.c.SetLook(look);
      s.c.SetEffect(Effect::Spotlight);
      s.Frame(12);
      const int cx = 700 * scale, cy = 420 * scale;
      const auto half = [&](int size) { const Outline o = OutlineFor(1, ratio, size * scale, float(scale));
        CHECK(std::abs(o.halfW * 10 - o.halfH * ratio) <= ratio && std::abs(double(o.halfW) * o.halfH / (size * size * scale * scale) - 1) < 0.01);
        return QSize(o.halfW, o.halfH);
      };
      QSize h = half(look.spotRadius);
      CHECK(!s.Alpha(cx + h.width() - 1, cy) && !s.Alpha(cx - h.width(), cy) && !s.Alpha(cx, cy + h.height() - 1) && !s.Alpha(cx, cy - h.height()));
      CHECK(s.Alpha(cx + h.width(), cy) == 183 && s.Alpha(cx - h.width() - 1, cy) == 183 && s.Alpha(cx, cy + h.height()) == 183 &&
            s.Alpha(cx, cy - h.height() - 1) == 183);
      CHECK(s.Alpha(cx + h.width() - 1, cy + h.height() - 1) == 183 && !s.Alpha(cx + h.width() - 8 * scale, cy + h.height() - 8 * scale));
      s.Save(wide ? "spotlight-wide" : "spotlight-square");

      QImage slide(s.shown[0].size(), QImage::Format_RGB32);
      for (int y = 0; y < slide.height(); ++y)
        for (int x = 0; x < slide.width(); ++x) slide.setPixel(x, y, qRgb(x / scale / 8, y / scale / 8, 7));
      s.c.SetEffect(Effect::Magnifier);
      int place, number;
      s.Frame(20);
      CHECK(s.c.WantsPicture(&place, &number));
      s.c.PictureCame(number, slide);
      s.Frame(20);
      h = half(look.lensRadius);
      int off = 0;
      for (const double x : {-0.95, -0.4, 0., 0.4, 0.95})
        for (const double y : {-0.9, 0., 0.9}) {
          const int dx = int(h.width() * x), dy = int(h.height() * y);
          off = std::max(off, Differ(s.At(cx + dx, cy + dy), qRgb(int((700 + dx / scale / 2.5) / 8), int((420 + dy / scale / 2.5) / 8), 7)));
        }
      CHECK(off <= 1);
      CHECK(s.At(cx + h.width() + 1, cy) == 0xFFFFFFFF && s.At(cx, cy - h.height() - 1) == 0xFFFFFFFF);  // the ring
      CHECK(s.Alpha(cx + h.width() + 30 * scale, cy) == 0 && s.Alpha(cx, cy + h.height() + 30 * scale) == 0 && s.Same());
      s.Save(wide ? "magnifier-wide" : "magnifier-square");
    }
}

void TestInk() {
  printf("the pen\n");
  Screen s({Place(0, 1280, 800, 1), Place(1280, 1920, 1080, 1.25)});
  s.x = 1100;
  s.c.SetEffect(Effect::Draw);
  s.Frame();
  for (int i = 0; i < 60; ++i) {  // from one screen to the other
    s.c.Passed({s.x + 3, s.y + 4 * std::sin(i * 0.3)});
    s.x += 6, s.y += 8 * std::sin(i * 0.3);
    s.Frame();
    if (i % 10 == 0) CHECK(s.Same());
  }
  CHECK(s.c.HasInk() && s.c.Shown(0) && s.c.Shown(1));
  s.Save("pen");
  s.c.SetEffect(Effect::None);
  s.Frame(20);
  CHECK(!s.more && s.c.HasInk() && s.c.Shown(0) && s.c.Shown(1) && s.Same());  // stays, without any frame
  s.c.ClearInk();
  CHECK(!s.c.HasInk());  // at once: Esc is not needed for it any more
  s.Frame(3);
  CHECK(s.c.Shown(0));
  s.Frame(20);
  CHECK(!s.more && !s.c.Shown(0) && !s.c.Shown(1) && s.Empty());
}

// The effects once more in the presenter view: smaller, only there, and drawing what has changed is enough.
void TestCopy() {
  printf("on the slide in the presenter view\n");
  Canvas::Place show, desk;
  show.x = 1600, show.w = 1920, show.h = 1080, show.size = {1920, 1080};
  desk.w = 1600, desk.h = 900, desk.size = {1600, 900};
  Screen s({desk, show});
  Canvas::Copy c;
  c.from = 1, c.to = 0, c.part = QRect(240, 0, 1440, 1080), c.at = QRect(101, 77, 607, 455);
  s.c.SetCopy(c);
  s.Frame();
  Canvas::Copy now;
  CHECK(!s.c.Shown(0) && !s.c.Copied(0, &now));
  s.x = 1600 + 960, s.y = 540;
  s.c.SetEffect(Effect::Spotlight);
  s.Frame(40);
  CHECK(s.c.Shown(0) && s.c.Copied(0, &now) && now == c && s.Same());
  CHECK(s.Alpha(0, 0) == 0 && s.Alpha(100, 200) == 0 && s.Alpha(102, 78) == 183 && s.Alpha(707, 531) == 183 && s.Alpha(708, 531) == 0);
  CHECK(s.Alpha(101 + 303, 77 + 227) == 0);  // the hole is in the middle of the slide
  for (int i = 0; i < 40; ++i) {
    s.x += 7.3, s.y -= 3.1;
    s.Frame();
    CHECK_QUIET(s.Same());
  }
  c.at.translate(200, 30);  // its window was moved
  s.c.SetCopy(c);
  s.Frame();
  CHECK(s.Same() && s.Alpha(102, 78) == 0 && s.Alpha(302, 108) == 183);
  s.c.SetEffect(Effect::Draw);
  for (int i = 0; i < 60; ++i) {
    s.x = 1600 + 500 + i * 13, s.y = 300 + i * 5;
    s.Frame();
    if (i % 10 == 0) CHECK_QUIET(s.Same());
  }
  s.c.SetEffect(Effect::None);
  s.Frame(60);
  CHECK(!s.more && s.c.HasInk() && s.c.Shown(0) && s.Same());
  int inked = 0;
  for (int y = c.at.top(); y <= c.at.bottom(); ++y)
    for (int x = c.at.left(); x <= c.at.right(); ++x) inked += s.Alpha(x, y) > 0;
  CHECK(inked > 500);
  s.c.ShowClock({}, 0);
  s.Frame();
  CHECK(s.Same());
  s.c.HideClock();
  s.c.SetCopy({});  // something was laid on it
  s.Frame();
  CHECK(!s.c.Shown(0) && s.c.Shown(1) && s.Same());
  s.c.SetCopy(c);
  s.c.ClearInk();
  s.Frame(60);
  CHECK(!s.more && s.Empty() && !s.c.Shown(0));
  c.at = QRect(1300, 0, 607, 455);  // not on the screen
  s.c.SetCopy(c);
  s.c.SetEffect(Effect::Laser);
  s.Frame(40);
  CHECK(s.c.Shown(1) && !s.c.Shown(0) && s.Same());
}

void TestSigns() {
  printf("message and clock\n");
  Screen s({Place(0, 1280, 800, 1)});
  s.c.Toast(L"Spotlight  \u2013  Esc beendet", s.now, {10, 10});
  s.Frame(12);
  CHECK(s.c.Shown(0) && s.Same() && s.Alpha(640, 800 - 110 - 18) == 230 && s.Alpha(640, 800 - 109) == 0);
  s.Save("message");
  s.Frame(90);
  CHECK(!s.more && s.Empty());  // by itself
  const std::wstring words = L"A long text, so long that it needs more than one line on any screen, because it does not come to an end soon.";
  const QImage wide = signs::Toast(words, {1920, 1080}, 1), small = signs::Toast(words + words, {640, 480}, 1);
  CHECK(wide.width() <= 640 + 46 && wide.height() > 50 && signs::ToastPlace(small.size(), {640, 480}, 1).top() >= 0 && small.width() <= 640);

  ClockView v;
  v.text = L"12:34";
  s.c.ShowClock(v, 0);
  CHECK(s.c.Shown(0));
  s.Frame();
  const QRect at = s.c.ClockOn(0);
  CHECK(!s.more && s.Same() && at.height() == 89 && at.width() == 234 && at.top() == 12 && std::abs(at.center().x() - 640) <= 1);
  s.Save("clock");
  v.look = ClockLook::Over;
  v.big = true;
  s.c.ShowClock(v, 0);
  s.Frame();
  CHECK(s.Same() && s.At(s.c.ClockOn(0).center().x(), s.c.ClockOn(0).top() + 4) == Premul(0xB01818, 240));
  s.Save("clock-over");
  v.big = false;
  s.c.ShowClock(v, 0);
  s.Frame();
  // Dragged, while the time goes on; but not off the screen.
  int x = 0, y = 0;
  CHECK(!s.c.GrabClock({5, 5}) && s.c.GrabClock({640, 50}) && !s.c.DropClock(&x, &y));  // only clicked
  CHECK(s.c.GrabClock({640, 50}));
  s.c.DragClock({740, 250});
  v.text = L"12:35";
  s.c.ShowClock(v, 0);
  s.Frame();
  CHECK(s.c.ClockOn(0).topLeft() == at.topLeft() + QPoint(100, 200) && s.Same());
  s.c.DragClock({5000, 5000});
  s.Frame();
  CHECK(s.c.DropClock(&x, &y) && s.c.ClockOn(0).right() == 1279 && s.c.ClockOn(0).bottom() == 799 && x > 300 && y > 800);
  v.x = x, v.y = y;
  s.c.ShowClock(v, 0);
  CHECK(std::abs(s.c.ClockOn(0).right() - 1279) <= 1);
  s.c.HideClock();
  s.Frame();
  CHECK(!s.c.Shown(0) && s.Empty());
}

double Tremor(double t) { return 4 * std::sin(6.2832 * 9.3 * t) + 1.5 * std::sin(6.2832 * 12.1 * t + 1); }  // as in test_steady.cpp
OverlayParams Steadied(int level) {
  OverlayParams p;
  p.steady = level;
  return p;
}

void TestSteady() {
  printf("a hand that trembles\n");
  for (const double scale : {1., 1.5}) {  // the same screen: a map of its own pixels, or of larger units
    const double unit = 1 / scale;
    for (int level = 0; level <= 3; ++level) {
      Screen s({Place(0, 1920 * unit, 1080 * unit, scale)});
      s.c.SetLive(true);
      s.c.SetLook(Steadied(level));
      s.c.SetEffect(Effect::Magnifier);
      Canvas::LensView v;
      double lo = 1e9, hi = -1e9, lag = 0;
      int drawn = 0;
      const auto frame = [&](double x, double y) {
        s.x = std::round(x) * unit, s.y = std::round(y) * unit;
        s.Frame();
        CHECK_QUIET(s.c.LensAt(0, &v));
        drawn += !s.c.Damage(0).isEmpty();
      };
      for (int i = 0; i < 250; ++i) {
        const double t = i * 0.016;
        if (i == 60) drawn = 0;
        frame(700 + Tremor(t), 420 + Tremor(t + 0.4));
        if (i >= 60) lo = std::min(lo, v.x), hi = std::max(hi, v.x);
      }
      const int still = drawn;
      for (int i = 0; i < 60; ++i) frame(700 + i * 16, 420), lag = std::max(lag, std::fabs(700 + i * 16 - v.x));
      const double end = 700 + 59 * 16;
      int frames = 0;
      while (s.c.Settling() && frames < 1000) frame(end, 420), ++frames;
      const bool there = std::fabs(v.x - end) <= 1 && std::fabs(v.y - 420) <= 1;
      drawn = 0;
      for (int i = 0; i < 100; ++i) frame(end, 420);
      printf("  %.0f %%, level %d: at rest it moves by %.0f pixels, in %d of 190 frames; %.0f behind a fast hand; %d frames until it rests\n", scale * 100, level,
             hi - lo, still, lag, frames);
      CHECK(level ? hi - lo <= (level == 1 ? 4 : 2) && still < (level == 1 ? 120 : 40) : hi - lo > 9 && still > 150);
      CHECK(level ? lag > 0 && lag < 45 && frames > 0 && frames < 10 : lag == 0 && frames == 0);
      CHECK(there && drawn == 0 && !s.c.Settling());
      // A little further, and at rest again: now it takes its time, but gets there, and then needs no more frames.
      s.now += 1000;
      frame(end + 9, 420);
      for (frames = 0; s.c.Settling() && frames < 1000; ++frames) frame(end + 9, 420);
      printf("    a step of 9 pixels: %d frames until it rests\n", frames);
      CHECK(v.x == end + 9 && (level ? frames > 5 && frames < 150 : frames == 0));
      frame(end, 420);
      while (s.c.Settling()) frame(end, 420);
      // No frames while the hand rested, for seconds. Then it trembles again, and that is no way to go at once.
      s.now += 5000;
      frame(end + 4, 420);
      CHECK(level ? std::fabs(v.x - end) <= 1 : v.x == end + 4);
      frame(end - 600, 300);  // put there, not moved there
      CHECK(v.x == std::round(end - 600) && v.y == 300 && s.Same());
      s.c.SetEffect(Effect::None);
      s.Frame(20);
      CHECK(!s.more && !s.c.Settling() && s.Empty());
    }
  }

  // At the edge of a screen it stays on one of them.
  for (const int level : {0, 2}) {
    Screen s({Place(0, 1280, 800, 1), Place(1280, 1920, 1080, 1.25)});
    s.c.SetLook(Steadied(level));
    s.c.SetEffect(Effect::Laser);
    s.x = 1272;
    int beside = 0;
    for (int i = 0; i < 200; ++i) s.Frame(), beside += s.c.At().x >= 1280, s.x = 1276 + std::round(Tremor(i * 0.016));
    CHECK(level ? !beside : beside > 5);
  }

  printf("... and draws\n");
  const auto way = [](int i) { return Canvas::Point{200. + i * 14, 300 + 12 * std::sin(i * 0.4)}; };
  for (const int level : {0, 2, 3}) {
    Screen s({Place(0, 1280, 800, 1)});
    s.c.SetLook(Steadied(level));
    s.c.SetEffect(Effect::Draw);
    QImage want(s.shown[0].size(), QImage::Format_ARGB32_Premultiplied);  // without any stabilizer
    want.fill(0);
    PenStroke stroke;
    const auto line = [&](PenStroke::Point a, PenStroke::Point b) {
      DrawInk(reinterpret_cast<uint32_t*>(want.bits()), want.width(), want.height(), float(a.x), float(a.y), float(b.x), float(b.y), 3, 0xFF3B30);
    };
    for (int i = 0; i <= 8; ++i) {
      if (i) {
        const Canvas::Point half = way(i - 1), q{half.x + 7, half.y + 1};
        s.c.Passed(q), stroke.Add({q.x, q.y}, 1, line);
      }
      s.x = way(i).x, s.y = way(i).y;
      stroke.Add({s.x, s.y}, 1, line);
      s.Frame();
    }
    stroke.End(line);
    const int ex = int(way(8).x), ey = int(std::lround(way(8).y));
    const double behind = std::hypot(s.c.At().x - s.x, s.c.At().y - s.y);
    s.x += 300;  // after it was let go
    s.c.SetEffect(Effect::None);
    s.Frame(20);
    printf("  level %d: the line was %.1f pixels behind the hand when that let go\n", level, behind);
    CHECK(level ? behind > 4 && behind < 40 : behind == 0);
    int off = 0;
    for (int y = 0; y < want.height(); ++y)
      for (int x = 0; x < want.width(); ++x) off = std::max(off, Differ(s.At(x, y), want.pixel(x, y)));
    CHECK(level ? off > 100 : off <= 1);
    CHECK(s.Alpha(ex, ey) == 255 && s.Alpha(ex + 8, ey) == 0 && !s.more && s.Same());
  }

  // X11 draws the ink once more, for the lens. It has to be the same line, whatever the effect was before.
  Screen a({Place(0, 1280, 800, 1)}), b({Place(0, 1280, 800, 1)});
  a.c.SetLive(true), b.c.SetInkOnly();
  for (const Effect e : {Effect::Spotlight, Effect::Draw, Effect::Magnifier, Effect::Draw, Effect::None}) {
    a.c.SetEffect(e), b.c.SetEffect(e);
    for (int i = 0; i < 30; ++i) {
      a.x = b.x += 9 + Tremor(a.now / 1000), a.y = b.y += Tremor(a.now / 1000 + 0.4) / 2;
      a.Frame(), b.Frame();
      if (e == Effect::Spotlight || e == Effect::Magnifier) CHECK_QUIET(b.c.HasInk() || b.Empty());
    }
    if (e == Effect::Draw) b.x = a.x -= 260;
  }
  CHECK(a.c.HasInk() && !a.more && a.shown[0] == b.shown[0]);
}

// Whatever comes after whatever: drawing the changes alone is enough, and in the end nothing is left.
void TestAnything() {
  printf("anything after anything\n");
  std::mt19937 r(7);
  const auto any = [&](int n) { return int(r() % unsigned(n)); };
  Screen s({Place(0, 640, 400, 1), Place(640, 512, 320, 1.25, 1.25)});
  OverlayParams look;
  look.spotRadius = 80, look.lensRadius = 80;
  s.c.SetLook(look);
  QImage slide(300, 200, QImage::Format_RGB32);
  int wrong = 0, place, number = 0;
  for (int i = 0; i < 1500; ++i) {
    switch (any(13)) {
      case 12: s.c.SetArea(Area(any(3))); break;
      case 0: s.c.SetEffect(Effect(any(int(Effect::Count)))); break;
      case 1: s.c.ClearInk(); break;
      case 2: s.c.Toast(any(3) ? L"Spotlight" : L"", s.now, {s.x, s.y}); break;
      case 3: {
        ClockView v;
        v.text = std::to_wstring(any(60)) + L":00", v.big = any(2), v.look = ClockLook(any(4)), v.x = any(1000) - 500, v.y = any(1000);
        s.c.ShowClock(v, any(3));
        break;
      }
      case 4: s.c.HideClock(); break;
      case 5: s.c.RefreshLens(); break;
      case 6: look.dimPercent = 50 + any(40), look.steady = any(4), look.spotForm = any(2), look.lensForm = any(2), look.spotRatio = 10 + any(31), look.lensRatio = 10 + any(31), s.c.SetLook(look); break;
      case 7: s.x = any(1200), s.y = any(420) - 10; break;
      default: s.x = Clamp(s.x + any(61) - 30, 0., 1200.), s.y = Clamp(s.y + any(61) - 30, 0., 420.);
    }
    if (s.c.WantsPicture(&place, &number)) slide.fill(uint32_t(any(1 << 24)) | 0xFF000000), s.c.PictureCame(number, any(5) ? slide : QImage());
    s.Frame(1 + any(4));
    wrong += !s.Same();
    for (size_t p = 0; p < 2; ++p)
      if (!s.c.Shown(p)) {
        const QImage& im = s.shown[p];
        for (int y = 0; y < im.height() && !wrong; y += 3)
          for (int x = 0; x < im.width(); x += 3) wrong += im.pixel(x, y) != 0;
      }
  }
  CHECK(wrong == 0);
  s.c.SetEffect(Effect::None), s.c.ClearInk(), s.c.HideClock(), s.c.Toast(L"", s.now, {});
  s.Frame(30);
  CHECK(!s.more && !s.c.Shown(0) && !s.c.Shown(1) && s.Empty());
  s.c.SetEffect(Effect::Spotlight), s.Frame(10);
  s.c.SetPlaces({});  // all screens have gone
  CHECK(!s.c.Frame(s.now, {}));
}

void TestSpeed() {
  printf("how long a frame takes\n");
  for (const auto& [e, area] : {std::pair{Effect::Spotlight, false}, {Effect::Magnifier, false}, {Effect::Spotlight, true}}) {
    Screen s({Place(0, 1920, 1080, 2)});
    if (area) s.c.SetArea(Area::Drag);  // grows to half of the screen
    s.c.SetEffect(e);
    s.Frame();
    if (area) s.x = 1500, s.y = 900;
    int place, number;
    if (s.c.WantsPicture(&place, &number)) s.c.PictureCame(number, QImage(3840, 2160, QImage::Format_RGB32));
    s.Frame(12);
    const double t = NowMs();
    for (int i = 0; i < 50; ++i) s.x += 5, s.Frame();
    printf("  %s on a screen of 3840 x 2160: %.2f ms\n", area ? "area" : EffectKey(e), (NowMs() - t) / 50);
  }
}

}  // namespace

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  if (argc > 1) g_dir = argv[1];
  TestDim();
  TestArea();
  TestDots();
  TestLens();
  TestForms();
  TestInk();
  TestSteady();
  TestCopy();
  TestSigns();
  TestAnything();
  TestSpeed();
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
