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
    s.c.SetEffect(w.rect ? Effect::Squarelight : Effect::Spotlight);
    s.x = 700.2, s.y = 420.1;
    s.Frame(12);
    const int k = int(w.scale), cx = 700 * k, cy = 420 * k, W = 1280 * k;
    int off = 0;
    for (int x = 0; cx + x < W; ++x) {
      const int at = x - w.from, want = at < 0 ? 0 : at < int(w.a.size()) ? w.a[size_t(at)] : 183;
      off = std::max({off, std::abs(s.Alpha(cx + x, cy) - want), std::abs(s.Alpha(std::max(cx - 1 - x, 0), cy) - (cx - 1 - x < 0 ? 183 : want))});
    }
    printf("  %s at %dx: differs from Windows by at most %d of 255\n", w.rect ? "squarelight" : "spotlight", k, off);
    CHECK(off <= 1 && s.Alpha(0, 0) == 183 && s.c.Shown(0));
    s.Save(w.rect ? "squarelight" : "spotlight");
  }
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
    const int cx = w.left + w.side / 2, cy = w.top + w.side / 2, R = LensFor({}, float(w.scale)).radius;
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

// Whatever comes after whatever: drawing the changes alone is enough, and in the end nothing is left.
void TestAnything() {
  printf("anything after anything\n");
  std::mt19937 r(7);
  const auto any = [&](int n) { return int(r() % unsigned(n)); };
  Screen s({Place(0, 640, 400, 1), Place(640, 512, 320, 1.25, 1.25)});
  OverlayParams look;
  look.spotRadius = 80, look.lensRadius = 80, look.squareWidth = 200;
  s.c.SetLook(look);
  QImage slide(300, 200, QImage::Format_RGB32);
  int wrong = 0, place, number = 0;
  for (int i = 0; i < 1500; ++i) {
    switch (any(12)) {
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
      case 6: look.dimPercent = 50 + any(40), s.c.SetLook(look); break;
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
  for (const Effect e : {Effect::Spotlight, Effect::Magnifier}) {
    Screen s({Place(0, 1920, 1080, 2)});
    s.c.SetEffect(e);
    s.Frame();
    int place, number;
    if (s.c.WantsPicture(&place, &number)) s.c.PictureCame(number, QImage(3840, 2160, QImage::Format_RGB32));
    s.Frame(12);
    const double t = NowMs();
    for (int i = 0; i < 50; ++i) s.x += 5, s.Frame();
    printf("  %s on a screen of 3840 x 2160: %.2f ms\n", EffectKey(e), (NowMs() - t) / 50);
  }
}

}  // namespace

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  if (argc > 1) g_dir = argv[1];
  TestDim();
  TestDots();
  TestLens();
  TestInk();
  TestSigns();
  TestAnything();
  TestSpeed();
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
