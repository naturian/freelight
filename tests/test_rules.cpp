// SPDX-License-Identifier: MIT
// What macOS and Linux decide without a screen (src/rules.*, src/fades.h). Runs on both.
#include <unistd.h>

#include <cstdio>
#include <cstdlib>

#include "../src/fades.h"
#include "../src/rules.h"
#include "../src/slide_watch.h"

static int g_failures = 0;
#define CHECK(...)                                            \
  do {                                                        \
    const bool ok = (__VA_ARGS__);                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #__VA_ARGS__); \
    if (!ok) ++g_failures;                                    \
  } while (0)

// The screen of a MacBook, and one beside it.
static const DisplayBox kLaptop = {0, 0, 1800, 1169, 38, true, true}, kBeamer = {1800, 0, 1920, 1080, 0, false, false};
static WindowBox Window(int pid, double x, double y, double w, double h, bool shows = false) {
  WindowBox b;
  b.pid = pid, b.x = x, b.y = y, b.w = w, b.h = h, b.program = true, b.shows = shows;
  return b;
}
static WindowBox MenuBar(const DisplayBox& s) {
  WindowBox b;
  b.x = s.x, b.y = s.y, b.w = s.w, b.h = 39, b.layer = 24, b.menuBar = true;
  return b;
}

static void TestShows() {
  printf("what counts as a show\n");
  constexpr int PPT = 10, KEY = 11, PDF = 12;
  const std::vector<DisplayBox> one = {kLaptop}, two = {kLaptop, kBeamer};
  auto find = [](const std::vector<WindowBox>& w, const std::vector<DisplayBox>& d, int front) { return FindShow(w, d, front); };

  ShowState s = find({}, one, 0);
  CHECK(!s.open && !s.running && !s.inFront && s.screen == -1);
  // PowerPoint being edited in a normal window, and one as large as it gets with the Dock hidden.
  s = find({MenuBar(kLaptop), Window(PPT, 100, 80, 1200, 900, true)}, one, PPT);
  CHECK(!s.open && !s.running && s.screen == 0);
  s = find({MenuBar(kLaptop), Window(PPT, 0, 39, 1800, 1130, true)}, one, PPT);
  CHECK(!s.open && !s.running);
  // The show, below the camera and over everything.
  s = find({Window(PPT, 0, 38, 1800, 1131, true)}, one, PPT);
  CHECK(s.open && s.running && s.inFront && s.screen == 0);
  s = find({MenuBar(kLaptop), Window(KEY, 0, 0, 1800, 1169, true)}, one, KEY);
  CHECK(s.open && s.running && s.inFront);
  // No camera on this screen: there the strip is no excuse.
  s = find({Window(PPT, 1800, 30, 1920, 1050, true)}, two, PPT);
  CHECK(!s.open);
  // Presenter view on the laptop, show on the projector, in either order.
  const WindowBox view = Window(PPT, 0, 38, 1800, 1131, true), show = Window(PPT, 1800, 0, 1920, 1080, true);
  CHECK(find({view, show}, two, PPT).screen == 1 && find({show, view}, two, PPT).screen == 1);
  // The show goes on while another program is in front.
  s = find({Window(PDF, 200, 200, 600, 500), show, MenuBar(kLaptop)}, two, PDF);
  CHECK(s.open && s.running && !s.inFront && s.screen == 1);
  // Any other program: only while it is in front.
  const WindowBox pdf = Window(PDF, 1800, 0, 1920, 1080);
  s = find({pdf}, two, PDF);
  CHECK(!s.open && s.running && !s.inFront && s.screen == 1);
  CHECK(!find({pdf}, two, PPT).running);
  // ... but the audience may still be looking at it: no message, no question.
  CHECK(find({pdf}, two, PPT).filled && find({show}, two, PDF).filled && !find({Window(PDF, 200, 200, 600, 500)}, two, PDF).filled);
  // Neither the desktop, nor overlays, nor what cannot be seen.
  WindowBox desktop = pdf, overlay = pdf, clear = pdf;
  desktop.layer = -2147483603;
  overlay.program = false;
  clear.alpha = 0;
  CHECK(!find({desktop, overlay, clear}, two, PDF).running && !find({desktop, overlay, clear}, two, PDF).filled);

  // Our own settings window, however large, is none either. It only tells where the user is.
  WindowBox own = pdf, ownOverlay = pdf;
  own.own = ownOverlay.own = true;
  ownOverlay.layer = 25;
  CHECK(!find({own}, two, PDF).running && !find({own}, two, PDF).filled && find({own}, two, PDF).screen == 1);
  CHECK(find({ownOverlay}, two, PDF).screen == -1);

  CHECK(OnShow({show}, two, 2000, 500) && !OnShow({show}, two, 500, 500) && !OnShow({pdf}, two, 2000, 500));
  double x = 4000, y = -20;
  ClampToScreens(two, &x, &y);
  CHECK(x == 3719 && y == 0);
  x = 1790, y = 1100;
  ClampToScreens(two, &x, &y);
  CHECK(x == 1790 && y == 1100);
  x = 1900, y = 1100;  // below the smaller one
  ClampToScreens(two, &x, &y);
  CHECK(x == 1900 && y == 1079);
}

static void TestClockScreen() {
  printf("the screen for the clock\n");
  constexpr int PPT = 10, KEY = 11, PDF = 12;
  const std::vector<DisplayBox> two = {kLaptop, kBeamer}, turned = {kBeamer, kLaptop};
  const WindowBox view = Window(PPT, 0, 38, 1800, 1131, true), show = Window(PPT, 1800, 0, 1920, 1080, true);
  const WindowBox slides = Window(KEY, 1800, 0, 1920, 1080, true), pdf = Window(PDF, 1800, 0, 1920, 1080);
  const WindowBox pdfHere = Window(PDF, 0, 0, 1800, 1169), edited = Window(PPT, 100, 80, 1200, 900, true);
  CHECK(ClockScreen({}, {}) == -1 && ClockScreen({view}, {kLaptop}) == -1);  // one screen: everybody sees it
  CHECK(ClockScreen({MenuBar(kLaptop), edited}, two) == -1);                 // no show
  CHECK(ClockScreen({view, show}, two) == 0 && ClockScreen({show, view}, two) == 0 && ClockScreen({show, view}, turned) == 1);
  CHECK(ClockScreen({slides}, two) == 0 && ClockScreen({MenuBar(kLaptop), edited, show}, two) == 0);
  CHECK(ClockScreen({pdfHere, show}, two) == 0);  // notes of another program over the whole laptop
  CHECK(ClockScreen({view}, two) == -1);          // slides on the laptop, whoever looks at the other one
  CHECK(ClockScreen({pdf}, two) == 0 && ClockScreen({pdfHere}, two) == -1 && ClockScreen({pdf, pdfHere}, two) == -1);
  // The other screen is the main one, as at a desk: with both full the slides may be on the laptop.
  DisplayBox lap = kLaptop, beam = kBeamer, desk = {-2560, 0, 2560, 1440, 0, false, false};
  lap.main = false, beam.main = true;
  CHECK(ClockScreen({view, show}, {lap, beam}) == -1 && ClockScreen({show}, {lap, beam}) == 0 && ClockScreen({view}, {lap, beam}) == -1);
  // The laptop shows the same as the projector, and a third screen has the presenter view.
  lap = kLaptop, lap.mirrored = true;
  CHECK(ClockScreen({view, Window(PPT, -2560, 0, 2560, 1440, true)}, {lap, desk}) == -1);
  // Closed laptop, two screens: only when no show is on the one with the menu bar.
  desk.main = true;
  const WindowBox onDesk = Window(PPT, -2560, 0, 2560, 1440, true);
  CHECK(ClockScreen({show}, {desk, kBeamer}) == 0 && ClockScreen({onDesk, show}, {desk, kBeamer}) == -1 && ClockScreen({onDesk}, {desk, kBeamer}) == -1);
  // Three: the laptop is free.
  desk.main = false;
  CHECK(ClockScreen({onDesk, show}, {kLaptop, kBeamer, desk}) == 0);
  WindowBox own = pdf, overlay = pdf;
  own.own = true, overlay.program = false;
  CHECK(ClockScreen({own, overlay}, two) == -1);
}

static void TestTimers() {
  printf("timers\n");
  TimerTable t;
  TimerId id{};
  CHECK(t.NextDue() < 0 && !t.TakeDue(1e9, &id));
  t.Start(TIMER_HOLD, 180, 1000);
  t.Start(TIMER_NAV, 20, 1000);
  CHECK(t.NextDue() == 1020 && !t.TakeDue(1019.99, &id));
  CHECK(t.TakeDue(1020, &id) && id == TIMER_NAV && t.NextDue() == 1040);
  t.Start(TIMER_NAV, 20, 1035);  // starting again starts the period again
  CHECK(t.NextDue() == 1055);
  t.Stop(TIMER_NAV);
  t.Start(TIMER_BREATH, 33, 1100);
  // The Mac slept for an hour: once each, then as usual.
  int hold = 0, breath = 0;
  const double woke = 1100 + 3600000;
  while (t.TakeDue(woke, &id)) (id == TIMER_HOLD ? hold : breath)++;
  CHECK(hold == 1 && breath == 1 && t.NextDue() == woke + 33);
  t.Start(TIMER_SAVE, 0, 0);
  CHECK(t.TakeDue(5, &id) && id == TIMER_SAVE && !t.TakeDue(5, &id));
}

static void TestPlaces() {
  printf("screens that show the same\n");
  const DisplayBox laptop = {0, 0, 1920, 1080, 0, true, true}, same = {0, 0, 1920, 1080}, small = {0, 0, 1280, 720}, inside = {320, 180, 1280, 720},
                   beside = {1920, 0, 1920, 1080}, higher = {0, 0, 1920, 1200}, across = {960, 0, 1920, 1080};
  std::vector<int> at;
  CHECK(OnePerPlace({}, &at).empty() && at.empty());
  auto p = OnePerPlace({laptop, beside}, &at);  // the usual two: nothing changes
  CHECK(p.size() == 2 && !p[0].mirrored && !p[1].mirrored && p[1].x == 1920 && at == (std::vector<int>{0, 1}));
  p = OnePerPlace({laptop, same}, &at);
  CHECK(p.size() == 1 && p[0].mirrored && p[0].builtin && p[0].main && p[0].w == 1920 && at == (std::vector<int>{0, 0}));
  p = OnePerPlace({small, laptop}, &at);  // the larger one counts, whichever comes first
  CHECK(p.size() == 1 && p[0].w == 1920 && p[0].h == 1080 && p[0].mirrored && at == (std::vector<int>{0, 0}));
  p = OnePerPlace({inside, beside, laptop, same, small, higher}, &at);  // one within the other within the third
  CHECK(p.size() == 2 && p[0].x == 1920 && !p[0].mirrored && p[1].h == 1200 && p[1].mirrored && p[1].builtin && p[1].main);
  CHECK(at == (std::vector<int>{1, 0, 1, 1, 1, 1}));
  p = OnePerPlace({laptop, {0, 0, 1536, 864.4}, {1919, 0, 1920, 1080}}, &at);  // rounded sizes, and an edge in common
  CHECK(p.size() == 2 && at == (std::vector<int>{0, 0, 1}));
  CHECK(OnePerPlace({laptop, across}).size() == 2);  // only half of it: two
  // Everybody sees both, so there is no screen for the clock.
  const WindowBox show = Window(1, 1920, 0, 1920, 1080, true);
  CHECK(ClockScreen({show}, OnePerPlace({laptop, beside})) == 0 && ClockScreen({show}, OnePerPlace({laptop, same, beside})) == -1);
}

static void TestFullScreen() {
  printf("full screen or only large\n");
  const std::vector<DisplayBox> two = {{0, 0, 1920, 1080, 0, true, true}, {1920, 0, 1920, 1080}};
  WindowBox large = Window(1, 1920, 0, 1920, 1080, true);
  large.normal = true;  // as large as it can be, and the panels hide by themselves
  CHECK(!FindShow({large}, two, 1).running && !FindShow({large}, two, 1).filled && FindShow({large}, two, 1).screen == 1);
  const WindowBox note = Window(2, 2000, 100, 300, 300), show = Window(1, 1920, 0, 1920, 1080, true), below = Window(3, 1920, 0, 1920, 1080);
  CHECK(FillsScreen({note, show, below}, two[1]) == 1 && FillsScreen({note, show, below}, two[0]) == -1);
  // Impress on two screens: two windows of one program, and the keyboard is in the presenter's.
  const ShowState s = FindShow({Window(1, 0, 0, 1920, 1080, true), show}, two, 1);
  CHECK(s.open && s.inFront && s.screen == 1 && ClockScreen({Window(1, 0, 0, 1920, 1080, true), show}, two) == 0);
}

static void TestFileStamp() {
  printf("a file that somebody edits\n");
  std::string dir = "/tmp/freelight-rules-XXXXXX";
  const bool made = mkdtemp(&dir[0]) != nullptr;
  CHECK(made);
  const std::string file = dir + "/a";
  const auto write = [&](const char* text) {
    if (FILE* f = fopen(file.c_str(), "wb")) fputs(text, f), fclose(f);
  };
  FileStamp s;
  s.Take(file);
  CHECK(!s.Changed(file));
  write("one");
  CHECK(s.Changed(file));
  s.Take(file);
  CHECK(!s.Changed(file));
  write("three");
  CHECK(s.Changed(file));
  unlink(file.c_str());
  CHECK(!s.Changed(file));  // the new one may come in a moment
  rmdir(dir.c_str());
}

static void TestFade() {
  printf("fades\n");
  // The fade of the Windows app: 90 ms in, 150 ms out, and back from wherever it is.
  float a = 0;
  for (int i = 0; i < 3; ++i) a = FadeStep(a, 1, 30);
  CHECK(a > 0.999f);
  a = FadeStep(a, 0, 75);
  CHECK(std::fabs(a - 0.5f) < 0.001f && std::fabs(Smooth01(a) - 0.5f) < 0.001f);
  CHECK(FadeStep(a, 1, 1000) == 1.f && FadeStep(a, 0, 1000) == 0.f && FadeStep(1, 1, 5) == 1.f);
}

// Asked for once, never lost, never shown on the wrong screen or after the end.
static void TestPictures() {
  printf("pictures for the magnifier\n");
  PictureWish w;
  CHECK(w.Idle() && w.Want(0, 100) && !w.Want(0, 108) && !w.Has(0) && !w.Idle());
  CHECK(w.Came(w.Number(), true) && w.Has(0) && !w.Has(1) && !w.Want(0, 200));
  CHECK(!w.Came(w.Number(), true));  // twice
  // The slide changes: the old picture stays until there is a new one.
  w.Refresh();
  CHECK(w.Has(0) && w.Want(0, 300) && w.Has(0) && !w.Want(0, 310));
  w.Refresh();  // and once more while that one is being taken
  CHECK(!w.Want(0, 320) && w.Came(w.Number(), true) && w.Has(0) && w.Want(0, 330));
  // The pointer goes to the other screen; the picture of the first one comes too late.
  const int old = w.Number();
  CHECK(w.Want(1, 340) && !w.Has(1) && !w.Came(old, true) && w.Came(w.Number(), true) && w.Has(1) && !w.Has(0));
  // The effect ends while a picture is on its way.
  w.Refresh();
  CHECK(w.Want(1, 400));
  w.Forget();
  CHECK(w.Idle() && !w.Came(w.Number(), true) && !w.Has(1));
  // It did not work: not again in every frame, only once the slide has changed.
  CHECK(w.Want(0, 500) && w.Came(w.Number(), false) && !w.Has(0) && !w.Want(0, 510) && !w.Want(0, 99999));
  w.Refresh();
  CHECK(w.Want(0, 520));
  CHECK(!w.Want(0, 3000) && w.Want(0, 3600));  // that one got lost
  CHECK(w.Want(1, 3610) && w.Came(w.Number(), false) && !w.Want(1, 3620) && w.Want(0, 3630));
}

// Whatever happens, in the end nothing may be left on any screen.
static void TestEndings() {
  printf("in the end nothing is left\n");
  struct Run {
    Fades f;
    double now = 1000;
    bool more = true;
    explicit Run(size_t screens) { f.Reset(screens), f.Start(); }
    int Frames(bool want, int at, int most, bool stalled = false) {  // until it says that all is gone
      int n = 0;
      for (more = true; more && n < most; ++n) now += 8, more = f.Frame(now, {.dim = want}, at, stalled);
      return n;
    }
  };
  {  // let go: gone after 150 ms
    Run r(2);
    r.Frames(true, 0, 30);
    CHECK(r.more && r.f.Dim(0) == 1.f && r.f.Shown(0) && !r.f.Shown(1));
    const int n = r.Frames(false, 0, 1000);
    CHECK(!r.more && n >= 18 && n <= 20 && r.f.Dim(0) == 0.f && !r.f.Shown(0) && !r.f.Shown(1));
  }
  {  // the pointer goes to the other screen, then both end
    Run r(2);
    r.Frames(true, 0, 30);
    r.Frames(true, 1, 5);
    CHECK(r.f.Shown(0) && r.f.Shown(1));
    r.Frames(true, 1, 30);
    CHECK(!r.f.Shown(0) && r.f.Shown(1));
    r.Frames(false, 1, 1000);
    CHECK(!r.more && !r.f.Shown(1));
  }
  {  // the screen does not tick any more: at the next look by the timer
    Run r(1);
    r.f.ShowToast(0, 1100);
    r.Frames(true, 0, 30);
    r.now += 500;
    CHECK(r.Frames(false, 0, 1000, true) == 1 && !r.more && !r.f.Shown(0));
  }
  {  // a slow frame may not skip the fade, nor stretch it
    Run r(1);
    r.now += 5000;
    r.f.Frame(r.now, {.dim = true}, 0, false);
    CHECK(r.f.Dim(0) > 0.1f && r.f.Dim(0) < 0.3f);
  }
  {  // a slow PC, 10 frames a second: a few of them, not the ten or more that a fast one needs
    Run r(1);
    int in = 0, out = 0;
    for (; r.f.Dim(0) < 1.f && in < 50; ++in) r.f.Frame(r.now += 100, {.dim = true}, 0, false);
    for (; r.f.Dim(0) > 0.f && out < 50; ++out) r.f.Frame(r.now += 100, {}, 0, false);
    CHECK(in == 3 && out == 3);
  }
  {  // the screens are others now: from the beginning
    Run r(2);
    r.f.ShowToast(1, 1e9);
    r.Frames(true, 1, 30);
    r.f.Reset(1);
    CHECK(!r.f.Shown(0) && r.f.ToastOn() == -1);
    CHECK(r.Frames(false, 0, 1000) == 1 && !r.more);
  }
  {  // a message: by itself, or ended
    Run r(1);
    r.f.ShowToast(0, r.now + 1100);
    CHECK(r.f.Frame(r.now + 1, {}, 0, false) && r.f.Shown(0));
    const int n = r.Frames(false, 0, 1000);
    CHECK(!r.more && n * 8 > 1200 && n * 8 < 1300);
    r.f.ShowToast(0, r.now + 1100);
    r.Frames(false, 0, 30);
    CHECK(r.more && r.f.Toast() == 1.f);
    r.f.EndToast();
    CHECK(r.Frames(false, 0, 1000) <= 20 && !r.more && !r.f.Shown(0));
  }

  // The others, one after the other as when the user switches between them.
  Fades f;
  f.Reset(2), f.Start();
  double now = 1000;
  auto run = [&](Fades::Want want, int at, int n) {
    bool more = true;
    while (n-- > 0 && more) now += 8, more = f.Frame(now, want, at, false);
    return more;
  };
  CHECK(run({.dot = true}, 0, 30) && f.Dot() == 1.f && f.DotOn() == 0 && f.Shown(0) && !f.Shown(1));
  CHECK(run({.dot = true}, 1, 1) && f.Dot() == 1.f && f.DotOn() == 1 && !f.Shown(0) && f.Shown(1));  // goes along
  CHECK(run({.lens = true}, 0, 2) && f.DotOn() == 1 && f.Dot() < 1.f && f.LensOn() == 0 && f.Shown(0) && f.Shown(1));
  CHECK(run({.lens = true}, 0, 30) && f.Dot() == 0.f && f.Lens() == 1.f && !f.Shown(1));
  CHECK(!run({}, 1, 30) && f.Lens() == 0.f && !f.Shown(0) && !f.Shown(1));
  CHECK(run({.dot = true}, 0, 30) && !run({}, -1, 30) && !f.Shown(0));  // all screens gone
  CHECK(!run({}, 0, 30));
  // Ink stays without any frames, on every screen where there is some, until it is cleared.
  f.Inked(1);
  CHECK(f.HasInk() && !run({}, 0, 30) && f.Ink() == 1.f && f.Shown(1) && !f.Shown(0));
  CHECK(run({.dim = true}, 0, 30) && f.Shown(1) && !run({}, 0, 30) && f.Shown(1));
  f.ClearInk();
  CHECK(f.HasInk() && f.Clearing() && run({}, 0, 5) && f.Ink() < 1.f && f.Shown(1));
  CHECK(!run({}, 0, 30) && !f.HasInk() && !f.Clearing() && !f.Shown(1));
  f.Inked(0), f.ClearInk(), run({}, 0, 5), f.Inked(1);  // drawn on while it fades
  CHECK(f.Ink() == 1.f && !f.Clearing() && !run({}, 0, 30) && f.Shown(0) && f.Shown(1));
  f.ClearInk();
  CHECK(!f.Frame(now += 8, {}, 0, true) && !f.Shown(0) && !f.Shown(1));  // the screen does not tick
  f.ClearInk();
  CHECK(!f.Clearing() && !f.HasInk());
}

// The presenter view: which window, when to look, and where the slide is then.
static void TestSlideWatch() {
  const std::vector<DisplayBox> two{{0, 0, 1440, 900}, {1440, 0, 1920, 1080}};
  const std::vector<WindowBox> w{Window(9, 100, 100, 500, 400), Window(5, 1440, 0, 1920, 1080, true), Window(5, 0, 25, 1440, 875, true)};
  CHECK(PresenterWindow(w, two, 1) == 2 && PresenterWindow(w, two, 0) == -1 && PresenterWindow(w, two, -1) == -1);
  CHECK(PresenterWindow({w[0], w[2]}, two, 1) == -1);  // no show there
  CHECK(PresenterWindow(w, {two[1]}, 0) == -1);
  CHECK(WindowVisible(w, 2, 1000, 800) && !WindowVisible(w, 2, 300, 300) && !WindowVisible(w, 2, 1500, 300));

  SlideWatch s;
  SlideRect slide, show;
  CHECK(!s.Wants(0) && !s.Where(&slide, &show));
  s.Update(w, two, 1);
  CHECK(s.Wants(0) && s.Show() == 1 && s.Screen() == 0 && s.Window() == SlideRect{0, 25, 1440, 875});
  int n = s.Began();
  CHECK(!s.Wants(0));
  s.Failed(n, 100);
  CHECK(!s.Wants(1000) && s.Wants(1700) && !s.Where(&slide, &show));
  n = s.Began();
  const SlideFound f{true, {0.5, 0.2, 0.25, 0.2}, {0.125, 0, 0.75, 1}};
  s.Came(n, f, 2000);
  CHECK(!s.Wants(5000) && s.Wants(10100) && s.Where(&slide, &show));
  CHECK(slide == SlideRect{720, 200, 360, 175} && show == SlideRect{1680, 0, 1440, 1080});
  s.Update(w, two, 1);
  CHECK(s.Where(&slide, &show));
  // Once it is not seen, as in a transition. Not three times.
  s.Failed(s.Began(), 11000);
  CHECK(s.Where(&slide, &show));
  s.Failed(s.Began(), 13000), s.Failed(s.Began(), 17000);
  CHECK(!s.Where(&slide, &show));
  s.Came(s.Began(), f, 20000);
  // Something lies on it, or it has moved.
  auto v = w;
  v[0].x = 700, v[0].y = 150;
  s.Update(v, two, 1);
  CHECK(!s.Where(&slide, &show));
  v = w, v[2].x = 20, v[2].w = 1440;
  s.Update(v, two, 1);
  CHECK(s.Where(&slide, &show) && slide.x == 740);
  // Another size: all over again, and an answer to the old question does not count.
  n = s.Began();
  v[2].w = 1000;
  s.Update(v, two, 1);
  CHECK(!s.Where(&slide, &show) && s.Wants(20001));
  s.Came(n, f, 20002);
  CHECK(!s.Where(&slide, &show));
  s.Came(s.Began(), f, 20003);
  CHECK(s.Where(&slide, &show));
  s.Update({}, two, 1);
  CHECK(!s.Where(&slide, &show) && !s.Wants(1e9));
}

int main() {
  TestShows();
  TestClockScreen();
  TestPlaces();
  TestFullScreen();
  TestTimers();
  TestFileStamp();
  TestFade();
  TestPictures();
  TestEndings();
  TestSlideWatch();
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
