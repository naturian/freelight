// SPDX-License-Identifier: MIT
// macOS: everything of the front end that can be decided without a screen, a remote or a
// permission. Opens no window and sends nothing.
#include <cstdio>

#import <Foundation/Foundation.h>

#include "../mac/layout_mac.h"
#include "../mac/report.h"
#include "../mac/rules_mac.h"
#include "../mac/speed_mac.h"

static int g_failures = 0;
#define CHECK(c)                                    \
  do {                                              \
    const bool ok = (c);                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #c); \
    if (!ok) ++g_failures;                          \
  } while (0)

namespace {

std::vector<uint8_t> Hex(const char* s) {
  std::vector<uint8_t> out;
  for (unsigned v; sscanf(s, "%2x", &v) == 1; s += 2) out.push_back(uint8_t(v));
  return out;
}
ReportDecoder Decoder(const char* hex) {
  const auto d = Hex(hex);
  return ReportDecoder(d.data(), d.size());
}
ReportDecoder::Result Feed(ReportDecoder& d, std::vector<uint8_t> report) { return d.Decode(report.data(), report.size()); }

// As the receiver of a Spotlight 2 (046D:C548) describes itself on a Mac.
const char kKeyboard[] =
    "05010906a1019508750115002501050719e029e7810281039505050819012905910295017503910395067508150026ff00050719002aff008100c0";
const char kMouse[] =
    "05010902a10185020901a100951075011500250105091901291081029502751016018026ff7f0501093009318106950175081581257f0938"
    "81069501050c0a38028106c0c0050c0901a101850395027510150126ff0219012aff028100c005010980a101850495017502150125030982"
    "098109838100750115002501099b810675058103c005010913a101850b950175011500250109e18106750f8103c0";
const char kVendor[] =
    "0600ff0901a101851095067508150026ff000901810009019100c00600ff0902a101851195137508150026ff000902810009029100c0";
// The simplest mouse there is: three buttons, 8-bit motion, no report number.
const char kBootMouse[] =
    "05010902a1010901a1000509190129031500250195037501810295017505810305010930093109381581257f750895038106c0c0";

void TestReports() {
  printf("reports\n");
  CHECK(!Decoder(kVendor).HasMouse() && !Decoder(kVendor).HasKeys());
  CHECK(!ReportDecoder(nullptr, 0).HasMouse());

  ReportDecoder k = Decoder(kKeyboard);
  CHECK(k.HasKeys() && !k.HasMouse());
  const std::vector<uint8_t> idle(8, 0), right = {0, 0, 0x4F, 0, 0, 0, 0, 0};
  bool quiet = true;
  for (int i = 0; i < 1000; ++i) {
    const auto r = Feed(k, idle);
    quiet = quiet && r.keys.empty() && !r.mouse;
  }
  CHECK(quiet);  // 24 seconds of the receiver talking to itself
  auto r = Feed(k, right);
  CHECK(r.keys.size() == 1 && r.keys[0].usage == 0x4F && r.keys[0].down);
  CHECK(Feed(k, right).keys.empty() && Feed(k, right).keys.empty());  // still the same press
  r = Feed(k, idle);
  CHECK(r.keys.size() == 1 && r.keys[0].usage == 0x4F && !r.keys[0].down);
  CHECK(Feed(k, idle).keys.empty());
  r = Feed(k, {0x02, 0, 0x3E, 0, 0, 0, 0, 0});  // Shift + F5 in one report
  CHECK(r.keys.size() == 2 && r.keys[0].usage == 0x3E && r.keys[1].usage == 0xE1);
  CHECK(Feed(k, {0x02, 0, 1, 1, 1, 1, 1, 1}).keys.empty());  // too many keys: nothing is certain
  CHECK(Feed(k, {0x02, 0, 0x3E, 0, 0, 0, 0, 0}).keys.empty());
  r = Feed(k, {0, 0, 0x50, 0, 0, 0, 0, 0});  // straight from one key to the next
  CHECK(r.keys.size() == 3 && r.keys[2].usage == 0x50 && r.keys[2].down);

  ReportDecoder m = Decoder(kMouse);
  CHECK(m.HasMouse() && !m.HasKeys());
  auto report = [&](uint16_t buttons, int dx, int dy, int wheel = 0, int pan = 0) {
    return Feed(m, {2, uint8_t(buttons), uint8_t(buttons >> 8), uint8_t(dx), uint8_t(dx >> 8), uint8_t(dy), uint8_t(dy >> 8),
                    uint8_t(wheel), uint8_t(pan)});
  };
  r = report(0, -5, 300);
  CHECK(r.mouse && r.pointer.dx == -5 && r.pointer.dy == 300 && r.pointer.noButtonFlags);
  r = report(0, 0, 0);  // the button is held, the hand is still: that is a report, too
  CHECK(r.mouse && r.pointer.dx == 0 && r.pointer.dy == 0 && r.pointer.noButtonFlags);
  r = report(1, 0, 0);
  CHECK(r.pointer.leftDown && !r.pointer.leftUp && !r.pointer.noButtonFlags);
  r = report(1, 3, 0);
  CHECK(!r.pointer.leftDown && !r.pointer.leftUp && r.pointer.noButtonFlags && r.pointer.dx == 3);
  r = report(0, 0, 0);
  CHECK(r.pointer.leftUp && !r.pointer.leftDown && !r.pointer.noButtonFlags);
  r = report(2, 0, 0);  // the right one
  CHECK(!r.pointer.leftDown && !r.pointer.noButtonFlags);
  report(0, 0, 0);
  r = report(0, 0, 0, -1);
  CHECK(r.pointer.wheel && !r.pointer.noButtonFlags);
  r = report(0, 0, 0, 0, 1);
  CHECK(!r.pointer.wheel && !r.pointer.noButtonFlags);
  CHECK(!Feed(m, {3, 0xE9, 0, 0, 0}).mouse);  // the volume keys of the same interface
  CHECK(!Feed(m, {2}).mouse && !Feed(m, {}).mouse && !Feed(m, {2, 0}).mouse);

  ReportDecoder b = Decoder(kBootMouse);
  r = Feed(b, {1, 0xFF, 2, 0});
  CHECK(r.mouse && r.pointer.leftDown && r.pointer.dx == -1 && r.pointer.dy == 2);

  // Mouse and keyboard in one device, as over Bluetooth: each report changes only its own part.
  std::string both = kBootMouse, keys = kKeyboard;
  both.insert(12, "8501");
  keys.insert(12, "8502");
  ReportDecoder bt = Decoder((both + keys).c_str());
  CHECK(bt.HasMouse() && bt.HasKeys());
  r = Feed(bt, {2, 0, 0, 0x4F, 0, 0, 0, 0, 0});
  CHECK(!r.mouse && r.keys.size() == 1);
  r = Feed(bt, {1, 0, 4, 0, 0});
  CHECK(r.mouse && r.pointer.dx == 4 && r.keys.empty());

  // Broken descriptors must not hurt.
  const auto whole = Hex(kMouse);
  for (size_t n = 0; n < whole.size(); ++n) {
    ReportDecoder d(whole.data(), n);
    Feed(d, {2, 1, 0, 1, 0, 1, 0, 1, 1});
  }
  CHECK(true);
}

void TestKeys() {
  printf("keys and devices\n");
  CHECK(SourceOf(0x046D, 0xC548) == Source::SharedReceiver && SourceOf(0x046D, 0xC53E) == Source::Spotlight1);
  CHECK(SourceOf(0x046D, 0xB506) == Source::Spotlight2 && SourceOf(0x046D, 0xB503) == Source::Spotlight1);
  CHECK(SourceOf(0x046D, 0xC52B) == Source::Other && SourceOf(0x05AC, 0xC548) == Source::Other);
  CHECK(UsageToVk(0x4F) == VK_RIGHT && UsageToVk(0x50) == VK_LEFT && UsageToVk(0x3E) == VK_F5 && UsageToVk(0x29) == VK_ESCAPE);
  CHECK(UsageToVk(0x4B) == VK_PRIOR && UsageToVk(0x4E) == VK_NEXT);
  bool letters = false;  // of a keyboard behind the same receiver: not ours to know
  for (uint16_t u = 0x04; u <= 0x28; ++u) letters |= UsageToVk(u) != 0;
  CHECK(!letters);
  CHECK(KeyCodeToVk(0x35) == VK_ESCAPE && KeyCodeToVk(0x7C) == VK_RIGHT && KeyCodeToVk(0x31) == VK_SPACE);
  CHECK(KeyCodeToVk(0x24) == VK_RETURN && KeyCodeToVk(0x4C) == VK_RETURN && KeyCodeToVk(0x00) == 0);
  // There and back again.
  bool same = true;
  for (uint16_t vk : {VK_ESCAPE, VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_PRIOR, VK_NEXT, VK_HOME, VK_END, VK_SPACE, VK_RETURN, VK_F5}) {
    const MacKey k = TranslateChord(vk, ShowApp::Other);
    same = same && k.kind == MacKey::Code && KeyCodeToVk(k.code) == vk && !k.command && !k.option && !k.shift;
  }
  CHECK(same);

  CHECK(ShowAppOf("com.microsoft.Powerpoint") == ShowApp::PowerPoint && ShowAppOf("com.apple.iWork.Keynote") == ShowApp::Keynote);
  CHECK(ShowAppOf("com.apple.Safari") == ShowApp::Browser && ShowAppOf("com.apple.Preview") == ShowApp::Other && ShowAppOf("") == ShowApp::Other);
  MacKey k = TranslateChord(VK_F5, ShowApp::PowerPoint);
  CHECK(k.kind == MacKey::Code && k.code == 0x24 && k.command && k.shift && !k.option);
  k = TranslateChord(CHORD_SHIFT | VK_F5, ShowApp::PowerPoint);
  CHECK(k.kind == MacKey::Code && k.code == 0x24 && k.command && !k.shift);
  k = TranslateChord(VK_F5, ShowApp::Keynote);
  CHECK(k.kind == MacKey::Letter && k.code == 'P' && k.command && k.option && !k.shift);
  k = TranslateChord(CHORD_SHIFT | VK_F5, ShowApp::Other);
  CHECK(k.code == 0x60 && k.shift && !k.command);
  k = TranslateChord(CHORD_CTRL | VK_F5, ShowApp::PowerPoint);  // somebody's own shortcut
  CHECK(k.code == 0x60 && k.command && !k.shift);
  k = TranslateChord('B', ShowApp::PowerPoint);
  CHECK(k.kind == MacKey::Letter && k.code == 'B' && !k.command && !k.shift);
  k = TranslateChord(CHORD_CTRL | CHORD_ALT | '7', ShowApp::Other);
  CHECK(k.kind == MacKey::Letter && k.code == '7' && k.command && k.option);
  CHECK(TranslateChord(VK_VOLUME_UP, ShowApp::Other).kind == MacKey::Media && TranslateChord(VK_VOLUME_UP, ShowApp::Other).code == 0);
  CHECK(TranslateChord(VK_VOLUME_MUTE, ShowApp::Other).code == 7 && TranslateChord(VK_MEDIA_PLAY_PAUSE, ShowApp::Other).code == 16);
  CHECK(TranslateChord(VK_F12, ShowApp::Other).code == 0x6F && TranslateChord(VK_F1, ShowApp::Other).code == 0x7A);
  // Signs wherever the layout has them, the other keys by their place, the number pad.
  CHECK(TranslateChord(CHORD_CTRL | VK_OEM_PLUS, ShowApp::Other).kind == MacKey::Letter && TranslateChord(VK_OEM_PLUS, ShowApp::Other).code == '+');
  CHECK(TranslateChord(VK_ADD, ShowApp::Other).code == 0x45 && TranslateChord(VK_OEM_4, ShowApp::Other).code == 0x21);
  CHECK(TranslateChord(VK_F24, ShowApp::Other).kind == MacKey::None && TranslateChord(VK_SNAPSHOT, ShowApp::Other).kind == MacKey::None);
}

void TestLayout() {
  printf("keyboard layout\n");
  const LetterKey b = FindLetter('B'), w = FindLetter('W');
  if (!b.found) {
    printf("  --    no keyboard layout in this session, not tested\n");
    return;
  }
  CHECK(w.found && b.code != w.code && !b.shift && !w.shift);
  CHECK(FindLetter('7').found && FindLetter('P').found && FindLetter('+').found && FindLetter('.').found);
  CHECK(KeyLabel(b.code) == L"B" && KeyLabel(0x45) == L"+" && KeyLabel(0x24).empty() && KeyLabel(0x7A).empty());
  LayoutChanged();
  CHECK(FindLetter('B').code == b.code);
}

// The screen of a MacBook, and one beside it.
const DisplayBox kLaptop = {0, 0, 1800, 1169, 38, true, true}, kBeamer = {1800, 0, 1920, 1080, 0, false, false};
WindowBox Window(int pid, double x, double y, double w, double h, ShowApp app = ShowApp::Other) {
  WindowBox b;
  b.pid = pid, b.x = x, b.y = y, b.w = w, b.h = h, b.program = true, b.app = app;
  return b;
}
WindowBox MenuBar(const DisplayBox& s) {
  WindowBox b;
  b.x = s.x, b.y = s.y, b.w = s.w, b.h = 39, b.layer = 24, b.menuBar = true;
  return b;
}

void TestShows() {
  printf("what counts as a show\n");
  constexpr int PPT = 10, KEY = 11, PDF = 12;
  const std::vector<DisplayBox> one = {kLaptop}, two = {kLaptop, kBeamer};
  auto find = [](const std::vector<WindowBox>& w, const std::vector<DisplayBox>& d, int front) { return FindShow(w, d, front); };

  ShowState s = find({}, one, 0);
  CHECK(!s.open && !s.running && !s.inFront && s.screen == -1);
  // PowerPoint being edited in a normal window, and one as large as it gets with the Dock hidden.
  s = find({MenuBar(kLaptop), Window(PPT, 100, 80, 1200, 900, ShowApp::PowerPoint)}, one, PPT);
  CHECK(!s.open && !s.running && s.screen == 0);
  s = find({MenuBar(kLaptop), Window(PPT, 0, 39, 1800, 1130, ShowApp::PowerPoint)}, one, PPT);
  CHECK(!s.open && !s.running);
  // The show, below the camera and over everything.
  s = find({Window(PPT, 0, 38, 1800, 1131, ShowApp::PowerPoint)}, one, PPT);
  CHECK(s.open && s.running && s.inFront && s.screen == 0);
  s = find({MenuBar(kLaptop), Window(KEY, 0, 0, 1800, 1169, ShowApp::Keynote)}, one, KEY);
  CHECK(s.open && s.running && s.inFront);
  // No camera on this screen: there the strip is no excuse.
  s = find({Window(PPT, 1800, 30, 1920, 1050, ShowApp::PowerPoint)}, two, PPT);
  CHECK(!s.open);
  // Presenter view on the laptop, show on the projector, in either order.
  const WindowBox view = Window(PPT, 0, 38, 1800, 1131, ShowApp::PowerPoint), show = Window(PPT, 1800, 0, 1920, 1080, ShowApp::PowerPoint);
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

void TestClockScreen() {
  printf("the screen for the clock\n");
  constexpr int PPT = 10, KEY = 11, PDF = 12;
  const std::vector<DisplayBox> two = {kLaptop, kBeamer}, turned = {kBeamer, kLaptop};
  const WindowBox view = Window(PPT, 0, 38, 1800, 1131, ShowApp::PowerPoint), show = Window(PPT, 1800, 0, 1920, 1080, ShowApp::PowerPoint);
  const WindowBox slides = Window(KEY, 1800, 0, 1920, 1080, ShowApp::Keynote), pdf = Window(PDF, 1800, 0, 1920, 1080);
  const WindowBox pdfHere = Window(PDF, 0, 0, 1800, 1169), edited = Window(PPT, 100, 80, 1200, 900, ShowApp::PowerPoint);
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
  CHECK(ClockScreen({view, Window(PPT, -2560, 0, 2560, 1440, ShowApp::PowerPoint)}, {lap, desk}) == -1);
  // Closed laptop, two screens: only when no show is on the one with the menu bar.
  desk.main = true;
  const WindowBox onDesk = Window(PPT, -2560, 0, 2560, 1440, ShowApp::PowerPoint);
  CHECK(ClockScreen({show}, {desk, kBeamer}) == 0 && ClockScreen({onDesk, show}, {desk, kBeamer}) == -1 && ClockScreen({onDesk}, {desk, kBeamer}) == -1);
  // Three: the laptop is free.
  desk.main = false;
  CHECK(ClockScreen({onDesk, show}, {kLaptop, kBeamer, desk}) == 0);
  WindowBox own = pdf, overlay = pdf;
  own.own = true, overlay.program = false;
  CHECK(ClockScreen({own, overlay}, two) == -1);
}

void TestTimers() {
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

void TestPermissions() {
  printf("permissions\n");
  using P = PermissionFlow;
  const std::function<bool()> no = [] { return false; }, yes = [] { return true; };
  P all;
  CHECK(all.Step(true, true, true, false, 0, no) == P::Nothing);
  P fresh;
  CHECK(fresh.Step(false, false, false, false, 0, no) == P::InputMonitoring);
  CHECK(fresh.Step(false, false, false, false, 2000, no) == P::Nothing);  // the first question is still open
  CHECK(fresh.Step(false, true, false, false, 4000, no) == P::Accessibility);
  int more = 0;
  for (int i = 0; i < 1000; ++i) more += fresh.Step(false, true, false, false, 6000 + i * 2000, no) != P::Nothing;
  CHECK(more == 0);
  P silent;
  silent.Step(false, false, false, false, 0, no);
  CHECK(silent.Step(false, false, false, false, 44000, no) == P::Nothing);
  CHECK(silent.Step(false, false, false, false, 46000, no) == P::Accessibility);
  P half;
  CHECK(half.Step(true, true, false, false, 0, no) == P::Accessibility && half.Step(true, true, false, false, 1, no) == P::Nothing);
  // Never over a running show: both questions wait until it is over.
  P busy;
  CHECK(busy.Step(false, false, false, false, 0, yes) == P::Nothing && busy.Step(false, false, false, false, 60000, yes) == P::Nothing);
  CHECK(busy.Step(false, false, false, false, 62000, no) == P::InputMonitoring);
  CHECK(busy.Step(false, true, false, false, 64000, yes) == P::Nothing && busy.Step(false, true, false, false, 200000, yes) == P::Nothing);
  CHECK(busy.Step(false, true, false, false, 202000, no) == P::Accessibility);
  // Screen Recording only when the magnifier was wanted, after the others, and once.
  P lens;
  CHECK(lens.Step(true, true, true, false, 0, no) == P::Nothing && lens.Step(true, true, true, true, 2000, yes) == P::Nothing);
  CHECK(lens.Step(true, true, true, true, 4000, no) == P::ScreenRecording);
  CHECK(lens.Step(true, true, true, true, 6000, no) == P::Nothing && lens.Step(true, true, true, true, 600000, no) == P::Nothing);
  P three;
  CHECK(three.Step(false, false, false, true, 0, no) == P::InputMonitoring);
  CHECK(three.Step(true, true, false, true, 2000, no) == P::Accessibility);
  CHECK(three.Step(true, true, false, true, 4000, no) == P::Nothing);  // that question is still open
  CHECK(three.Step(true, true, true, true, 6000, no) == P::ScreenRecording);
  P never;  // Accessibility is refused
  never.Step(true, true, false, true, 0, no);
  CHECK(never.Step(true, true, false, true, 44000, no) == P::Nothing && never.Step(true, true, false, true, 46000, no) == P::ScreenRecording);
  // The user presses "Allow..." before it was that one's turn: asked now, and then not once more.
  P hurry;
  hurry.Step(false, false, false, true, 0, no);
  CHECK(!hurry.First(P::InputMonitoring, 1000) && hurry.First(P::Accessibility, 1000) && !hurry.First(P::Accessibility, 2000));
  CHECK(hurry.First(P::ScreenRecording, 1000) && hurry.Step(true, true, true, true, 3000, no) == P::Nothing);
  // Looking for a show costs something, so only when there is a question.
  int looks = 0;
  for (P* p : {&all, &busy}) p->Step(true, true, true, false, 300000, [&looks] { return ++looks > 0; });
  CHECK(looks == 0);
}

void TestRounds() {
  printf("how often macOS is asked about permissions\n");
  const auto count = [](bool input, bool send, bool screen, bool magnifier, bool seen, int rounds) {
    PermissionRounds r;
    PermissionRounds::Look n;
    int all[3] = {};
    for (int i = 0; i < rounds; ++i) n = r.Next(input, send, screen, magnifier, seen), all[0] += n.input, all[1] += n.send, all[2] += n.screen;
    return std::vector<int>{all[0], all[1], all[2]};
  };
  const std::vector<int> minute = {1, 1, 1};
  CHECK(count(true, true, true, true, false, 30) == minute && count(true, true, false, false, false, 30) == minute);
  CHECK((count(false, true, true, false, false, 30) == std::vector<int>{30, 1, 1}));
  CHECK((count(true, true, false, true, false, 30) == std::vector<int>{1, 1, 30}));
  CHECK((count(true, true, true, false, true, 30) == std::vector<int>{30, 30, 30}));  // the window is open
  PermissionRounds r;
  r.Next(true, true, true, false, false);
  CHECK(!r.Next(true, true, true, false, false).Any());
  r.Soon();
  CHECK(r.Next(true, true, true, false, false).Any());
}

void TestOthers() {
  printf("other programs\n");
  CHECK(OtherRemoteApp("logioptionsplus_agent") && std::wstring(OtherRemoteApp("logioptionsplus_agent")) == L"Logi Options+");
  CHECK(OtherRemoteApp("Logi Options+") && OtherRemoteApp("LogiMgrDaemon") && OtherRemoteApp("Logitech Presentation"));
  CHECK(!OtherRemoteApp("login") && !OtherRemoteApp("loginwindow") && !OtherRemoteApp("logd") && !OtherRemoteApp(""));
}

// ------------------------------------------------------------------ twice is once
// What a remote types and clicks also comes through the event tap, as Source::Other. With the real
// engine: the same happens, whether the second one comes or not.
struct Link : RemoteLink {
  Config cfg;
  void Configure(const Config& c) override { cfg = c; }
  void PlayHaptic(uint8_t) override {}
  void PlayAlarm(int, bool) override {}
  void StopAlarm() override {}
  void Rescan() override {}
  void Reconfigure() override {}
  void Activity() override {}
  bool Connected() const override { return true; }
  bool Paused() const override { return false; }
  int Transport() const override { return 1; }
  int Battery() const override { return 80; }
  bool Charging() const override { return false; }
  std::wstring DeviceName() const override { return L"Spotlight 2"; }
  bool LightFromMotion() const override { return true; }
  bool ReceiverShared() const override { return false; }
  bool HasActionButton() const override { return true; }
  bool HasPointerSpeed() const override { return true; }
  bool HasPressure() const override { return true; }
};
struct Desk : Platform {
  std::string log;
  double now = 1000;
  bool ink = false;
  TimerTable timers;
  double Now() const override { return now; }
  int LocalMinutes() const override { return 600; }
  void StartTimer(TimerId id, int ms) override { timers.Start(id, ms, now); }
  void StopTimer(TimerId id) override { timers.Stop(id); }
  void SendChord(uint16_t c) override { log += " key" + std::to_string(c); }
  void MouseClick() override { log += " click"; }
  void MouseButton(bool d) override { log += d ? " down" : " up"; }
  void MouseMove(int, int) override {}
  void MouseWheel(int) override {}
  bool PresentationRunning() override { return true; }
  bool ShowOpen() override { return true; }
  bool ShowInFront() override { return true; }
  bool CanPan() override { return true; }
  void Recenter() override { log += " centre"; }
  void HideCursor(bool) override {}
  void HoldPointerSpeed(int) override {}
  void ReleasePointerSpeed() override {}
  void SetLook(const Settings&) override {}
  void SetEffect(Effect e) override { log += std::string(" ") + EffectKey(e); }
  void Toast(const std::wstring&) override {}
  void ClearInk() override { log += " wiped", ink = false; }
  bool HasInk() override { return ink; }
  void RefreshLens() override { log += " lens"; }
  bool AnimationsOn() override { return true; }
  void ShowClock(const ClockView&) override {}
  void HideClock() override {}
  void StatusChanged() override {}
  void LiveChanged() override {}
  void Notify(const wchar_t*, const wchar_t*) override {}
  void SaveSettings(const Settings&) override {}
};

// One evening with the remote. twice: with the tap, which tells everything again 1 ms later.
std::string Evening(bool twice, bool* timer) {
  Desk os;
  Link two, one;
  Engine e(os, two, one);
  Settings& s = e.Prefs();
  s.timerOn = s.freeze = s.centerOnSlide = true;
  s.keys[SPOTLIGHT_2].light = Effect::Magnifier;
  e.Start();
  e.ApplySettings();
  const Source from = Source::SharedReceiver;
  auto wait = [&](double ms) {
    const double until = os.now + ms;
    for (TimerId id; os.timers.NextDue() >= 0 && os.timers.NextDue() <= until;) {
      os.now = std::max(os.now, os.timers.NextDue());
      while (os.timers.TakeDue(os.now, &id)) e.OnTimer(id);
    }
    os.now = until;
  };
  auto key = [&](uint16_t vk) {
    for (bool down : {true, false}) {
      e.OnKey(from, vk, down);
      wait(1);
      if (twice) e.OnKey(Source::Other, vk, down);
      wait(40);
    }
  };
  auto button = [&](bool down) {
    PointerReport p;
    (down ? p.leftDown : p.leftUp) = true;
    e.OnPointer(from, p);
    wait(1);
    if (twice) e.OnPointer(Source::Other, p);
    wait(40);
  };
  auto hold = [&](int reports) {
    for (int i = 0; i < reports; ++i) {
      PointerReport p;
      p.dx = i % 2;
      p.noButtonFlags = true;
      e.OnPointer(from, p);  // motion is not taken from the tap
      wait(10);
    }
    wait(400);
  };
  os.ink = true;
  key(VK_RIGHT);
  *timer = e.TimerRunning();
  hold(60);
  key(VK_RIGHT);
  hold(60);
  button(true);
  os.ink = true;
  button(false);
  hold(60);
  key(VK_LEFT);
  hold(60);
  key(VK_ESCAPE);
  wait(4000);
  hold(30);
  e.Latch(Effect::Spotlight);
  key(VK_ESCAPE);
  wait(4000);
  e.Shutdown();
  return os.log;
}

void TestTwice() {
  printf("input that comes twice\n");
  bool t1 = false, t2 = false;
  const std::string once = Evening(false, &t1), twice = Evening(true, &t2);
  if (once != twice) printf("  once: %s\n  twice:%s\n", once.c_str(), twice.c_str());
  CHECK(once == twice);
  CHECK(t1 && t2);
  CHECK(once.find("magnifier") != std::string::npos && once.find("wiped") != std::string::npos && once.find("centre") != std::string::npos &&
        once.find("spotlight none") != std::string::npos);  // it was an eventful one
}

}  // namespace

// Every level is another step of macOS' slider, and the middle leaves the user's own speed alone.
void TestSpeed() {
  printf("pointer speed\n");
  using macspeed::Tracking;
  CHECK(Tracking(.875, 4) == .875 && Tracking(.9, 4) == .9 && Tracking(-1, 4) == -1);
  CHECK(Tracking(.875, 0) == 0 && Tracking(.875, 3) == .6875 && Tracking(.875, 5) == 1 && Tracking(.875, 9) == 3);
  bool rises = true;
  for (double own : {.875, 1., 2., 3.})
    for (int l = 0; l < 9; ++l) rises = rises && Tracking(own, l) < Tracking(own, l + 1);
  CHECK(rises);
  CHECK(Tracking(0, 0) == 0 && Tracking(0, 9) == 1);
  CHECK(Tracking(-1, 0) == -1 && Tracking(-1, 9) == 1);  // without acceleration
  CHECK(Tracking(3, 9) < 8);
}

int main() {
  @autoreleasepool {
    TestReports();
    TestKeys();
    TestLayout();
    TestShows();
    TestClockScreen();
    TestTimers();
    TestPermissions();
    TestRounds();
    TestOthers();
    TestTwice();
    TestSpeed();
  }
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
