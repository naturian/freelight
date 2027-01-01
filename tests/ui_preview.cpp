// SPDX-License-Identifier: MIT
// Prints the settings window to PNG files without a remote and without touching settings.
//   ui_preview.exe <folder> [pictures | demos | menu | input]   without the last: everything
#include <cstdio>
#include <memory>

namespace Gdiplus {
using std::max;
using std::min;
}
#include "../src/ui.h"
#include "../src/timerwin.h"
#include "../src/demo.h"
#include "../src/options.h"
#include <functional>
#include <gdiplus.h>

void UiPreviewKey(int k);
void UiPreviewCapture(int gesture);
void UiPreviewDemo(const demo::What& w, double ms);
demo::What UiPreviewShown();
std::wstring UiPreviewTip();
float UiPreviewScroll();
HWND UiPreviewSetup(int pane, Effect fx, int dpi, bool focus, bool dark);

struct FakeHost : UiHost {
  Settings s;
  LPARAM now = 0;
  bool connected = true, paused = false;
  int only = -1;  // the one remote that is connected, -1 = both
  Settings& Prefs() override { return s; }
  int tried = 0, changes = 0;
  void PrefsChanged() override {
    ++changes;
    RefreshSettingsWindow();  // like the real app
  }
  std::wstring StatusLine() override {
    return connected ? Tr(L"Spotlight 2 · USB receiver · battery 85%", L"Spotlight 2 · USB-Empfänger · Akku 85 %")
                     : Tr(L"Looking for your Spotlight 2… press a button on it",
                          L"Suche deinen Spotlight 2 … drück eine Taste daran");
  }
  int StatusLevel() override { return connected ? 1 : 0; }
  void TryEffect(Effect e) override { tried = int(e); }
  void Preview(Effect) override {}
  bool HasActionButton(Model m) override { return connected && m == SPOTLIGHT_2; }
  bool HasPointerSpeed() override { return connected; }
  bool HasPressure(Model m) override { return connected && m == SPOTLIGHT_2; }
  LPARAM RemoteButtons(Model) override { return now; }
  bool RemoteConnected(Model m) override { return connected && (only < 0 || only == m); }
  bool timer = false;
  double breath = -1;
  int resets = 0;
  std::wstring TimerLine() override { return timer ? Tr(L"12:34 left", L"Noch 12:34") : Tr(L"Not running", L"Läuft gerade nicht"); }
  bool TimerRunning() override { return timer; }
  void ToggleTimer() override {
    timer = !timer;
    RefreshSettingsWindow();
  }
  double BreathMs() override { return breath; }
  void ToggleBreath() override {
    breath = breath < 0 ? 5000 : -1;
    RefreshSettingsWindow();
  }
  void ResetSettings(HWND) override { ++resets; }
  int saves = 0, loads = 0;
  void SaveSettingsFile(HWND) override { ++saves; }
  void LoadSettingsFile(HWND) override { ++loads; }
  bool Autostart() override { return true; }
  void SetAutostartPref(bool) override {}
};

static int g_failures = 0;
#define CHECK(c)                                              \
  do {                                                        \
    const bool ok = (c);                                      \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #c);           \
    if (!ok) ++g_failures;                                    \
  } while (0)

// Drives the window with the messages a mouse and a keyboard send (100% scaling, DIP = pixels).
static void TestInput(FakeHost& host) {
  BYTE none[256] = {};  // whatever somebody is typing elsewhere meanwhile
  g_german = 1;
  HWND h = UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  auto press = [&](int x, int y) { SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y)); };
  auto release = [&](int x, int y) { SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, y)); };
  auto click = [&](int x, int y) { press(x, y); release(x, y); };
  auto key = [&](WPARAM k) {
    SetKeyboardState(none);
    SendMessageW(h, WM_KEYDOWN, k, 0);
  };
  Settings& s = host.s;
  s = Settings();
  printf("mouse\n");
  click(375, 380);
  CHECK(s.keys[0].second == Effect::Magnifier && s.keys[0].light == Effect::Spotlight);
  click(680, 260);
  CHECK(s.keys[0].light == Effect::None);
  click(430, 455);
  CHECK(s.pressure == 0);
  press(375, 380);
  release(700, 20);  // let go somewhere else: nothing happens
  CHECK(s.keys[0].second == Effect::Magnifier);
  click(202, 94);
  CHECK(s.pane == 1);
  click(100, 170);
  click(610, 300);  // the shape: the second of two, and then how wide it is
  CHECK(s.spotForm == int(Form::Angular) && s.spotRatio == 20);
  press(322, 358);
  SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(750, 358));
  release(750, 358);
  CHECK(s.spotRatio == 40);
  click(400, 300);
  CHECK(s.spotForm == int(Form::Round));
  press(322, 358);  // first slider, far left ... far right
  SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(300, 358));
  CHECK(s.spotRadius == 80);
  SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(750, 358));
  release(750, 358);
  CHECK(s.spotRadius == 500);
  click(100, 578);
  CHECK(host.tried == int(Effect::Spotlight));
  click(290, 578);
  CHECK(s.spotRadius == Settings().spotRadius && s.spotRatio == 20);
  click(439, 94);
  CHECK(s.pane == 3);
  click(690, 190);
  CHECK(s.timerOn);
  click(690, 380);
  CHECK(host.timer);
  click(690, 585);
  CHECK(host.breath >= 0);
  click(690, 585);
  CHECK(host.breath < 0);
  click(321, 94);
  CHECK(s.pane == 2);
  click(690, 300);
  CHECK(!s.recenter);
  click(558, 94);
  CHECK(s.pane == 4);
  click(393, 304);
  CHECK(s.hapticStep == 0);
  click(560, 619);
  CHECK(host.saves == 1 && host.loads == 0);
  click(680, 619);
  CHECK(host.saves == 1 && host.loads == 1);
  click(680, 675);
  CHECK(host.resets == 1);
  printf("Spotlight 1\n");
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  s = Settings();
  auto choose = [&](WPARAM arrow) {  // in the list of remotes; the open list reads these keys
    PostMessageW(h, WM_KEYDOWN, arrow, 0);
    PostMessageW(h, WM_KEYDOWN, VK_RETURN, 0);
    click(110, 144);
  };
  choose(VK_UP);
  CHECK(s.model == SPOTLIGHT_1);
  click(375, 380);
  CHECK(s.keys[0].second == Effect::Laser);  // no hard press here: nothing changed
  CHECK(s.keys[1].act[G_TAP2] == KeyAction::HoldMagnifier && s.keys[0].act[G_TAP2] == KeyAction::Default);
  click(375, 260);
  CHECK(s.keys[1].light == Effect::Magnifier && s.keys[0].light == Effect::Spotlight);
  click(110, 292);  // back, in the drawing
  for (int i = 0; i < 5; ++i) key(VK_TAB);  // show focus, which button, press, double-press, hold
  key(VK_RIGHT);
  CHECK(s.keys[1].act[G_BACK_HOLD] == KeyAction::LastSlide);
  CHECK(s.keys[0].act[G_BACK_HOLD] == KeyAction::FirstSlide);
  choose(VK_DOWN);
  CHECK(s.model == SPOTLIGHT_2);
  printf("own key\n");
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  s = Settings();
  UiPreviewCapture(G_NEXT_HOLD);
  key(VK_CONTROL);  // waits for the key itself
  CHECK(s.keys[0].act[G_NEXT_HOLD] == KeyAction::Default);
  key(VK_F9);
  CHECK(s.keys[0].act[G_NEXT_HOLD] == KeyAction::Custom && s.keys[0].chord[G_NEXT_HOLD] == VK_F9);
  UiPreviewCapture(G_NEXT_HOLD);
  key(VK_ESCAPE);  // given up: stays as it was, and the window stays open
  CHECK(IsWindow(h) && s.keys[0].chord[G_NEXT_HOLD] == VK_F9);
  UiPreviewCapture(G_NEXT_HOLD);
  SendMessageW(h, WM_KEYDOWN, VK_RETURN, 1 << 30);  // still held from choosing the menu entry
  SetKeyboardState(none);
  SendMessageW(h, WM_SYSKEYDOWN, VK_F4, 0);
  CHECK(s.keys[0].chord[G_NEXT_HOLD] == VK_F4);
  SendMessageW(h, WM_SYSKEYDOWN, VK_F4, 1 << 30);  // held on: must not close the window
  UiPreviewCapture(G_NEXT_HOLD);
  key(VK_ESCAPE);
  SendMessageW(h, WM_KEYDOWN, VK_ESCAPE, 1 << 30);
  CHECK(IsWindow(h));
  UiPreviewCapture(G_ACTION);
  host.only = SPOTLIGHT_1;  // the remote it was meant for has gone
  RefreshSettingsWindow();
  key(VK_F7);
  CHECK(s.keys[1].act[G_ACTION] == KeyAction::Default && s.keys[0].act[G_ACTION] == KeyAction::Default);
  host.only = -1;
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  UiPreviewCapture(G_BACK);
  click(202, 94);  // another page: no longer waiting
  key(VK_F8);
  CHECK(s.keys[0].act[G_BACK] == KeyAction::Default);
  s.keys[0].act[G_TAP] = KeyAction::MoveScroll;  // makes no sense for a short press
  s.keys[0].act[G_NEXT] = KeyAction::Custom;     // without a key
  s.alarmAt = 5000;
  s.Sanitize();
  CHECK(s.keys[0].act[G_TAP] == KeyAction::Default && s.keys[0].act[G_NEXT] == KeyAction::Default && s.alarmAt == -1);
  CHECK(ChordName(CHORD_CTRL | CHORD_SHIFT | VK_F5) == L"Strg + Umschalt + F5");
  printf("only one remote connected\n");
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  s = Settings();
  host.only = SPOTLIGHT_1;
  RefreshSettingsWindow();  // the Spotlight 2 was shown and has gone
  for (int i = 0; i < 40; ++i) SendMessageW(h, WM_TIMER, 1, 0);  // a switch was still moving
  click(375, 260);
  CHECK(s.keys[1].light == Effect::Magnifier);
  s = Settings();
  RefreshSettingsWindow();
  click(153, 144);  // no switch there any more
  CHECK(s.model == SPOTLIGHT_2);
  click(375, 260);
  CHECK(s.keys[1].light == Effect::Magnifier && s.keys[0].light == Effect::Spotlight);
  host.only = SPOTLIGHT_2;
  RefreshSettingsWindow();
  click(375, 260);
  CHECK(s.keys[0].light == Effect::Magnifier);
  host.only = -1;
  RefreshSettingsWindow();
  printf("demos\n");
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  s = Settings();
  UiPreviewDemo(demo::What(), 0);
  auto move = [&](int x, int y) { SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(x, y)); };
  auto wait = [&](int ms) {
    Sleep(ms);
    SendMessageW(h, WM_TIMER, 2, 0);
  };
  move(375, 380);  // the magnifier tile of the hard press
  BOOL moves = TRUE;
  SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moves, 0);
  if (GetEnvironmentVariableW(L"FREELIGHT_STILL", nullptr, 0)) moves = FALSE;
  CHECK(moves ? !UiPreviewShown() : UiPreviewShown().press == demo::kHard);  // not at once, unless Windows has no animations
  wait(150);
  CHECK(UiPreviewShown().press == demo::kHard && UiPreviewShown().effect == Effect::Magnifier);
  move(250, 344);  // its heading: what is set now
  wait(150);
  CHECK(UiPreviewShown().effect == s.keys[0].second);
  host.now = BTN_NEXT;  // the real button comes first
  RepaintSettingsWindow();
  CHECK(!UiPreviewShown());
  host.now = 0;
  RepaintSettingsWindow();
  wait(150);
  CHECK(UiPreviewShown().press == demo::kHard);
  move(110, 230);
  wait(150);
  CHECK(UiPreviewShown().press == demo::kLight && UiPreviewShown().effect == s.keys[0].light);
  SendMessageW(h, WM_MOUSELEAVE, 0, 0);
  wait(330);
  CHECK(!UiPreviewShown());
  move(375, 380);
  wait(150);
  click(202, 94);  // another page
  CHECK(!UiPreviewShown());
  printf("tooltips\n");
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  move(375, 380);
  CHECK(UiPreviewTip().empty());  // its demo says it
  move(250, 455);  // beside the control: the whole row
  CHECK(UiPreviewTip() == TipOf(&Settings::pressure));
  move(110, 230);
  CHECK(UiPreviewTip() == RemoteTip());
  move(110, 144);
  CHECK(UiPreviewTip() == ModelTip());
  move(430, 94);  // a tab says it itself
  CHECK(UiPreviewTip().empty());
  UiPreviewSetup(1, Effect::Spotlight, 96, false, false);
  move(100, 170);
  CHECK(UiPreviewTip() == TipOf(Effect::Spotlight));
  move(290, 578);
  CHECK(UiPreviewTip() == ResetEffectTip());
  SendMessageW(h, WM_MOUSELEAVE, 0, 0);
  CHECK(UiPreviewTip().empty());
  UiPreviewSetup(3, Effect::Spotlight, 96, false, false);
  host.timer = false;
  RefreshSettingsWindow();
  move(690, 380);
  CHECK( UiPreviewTip() == TimerTip(false));
  click(690, 380);  // now it stops it, and the pointer has not moved
  CHECK(host.timer && UiPreviewTip().empty());
  click(690, 380);
  UiPreviewSetup(4, Effect::Spotlight, 96, false, false);
  move(560, 619);
  CHECK(UiPreviewTip() == FileSaveTip());
  move(680, 619);
  CHECK(UiPreviewTip() == FileLoadTip());
  move(680, 675);
  CHECK(UiPreviewTip() == FactoryTip());
  key(VK_TAB);  // the keyboard leads
  SendMessageW(h, WM_TIMER, 2, 0);
  RefreshSettingsWindow();
  CHECK(UiPreviewTip().empty());
  int bad = 0, demos = 0;
  for (int m = 0; m < MODEL_COUNT; ++m)
    for (int g = 0; g <= demo::kLaserHold; ++g)
      for (int a = 0; a < (g < G_COUNT ? int(KeyAction::Count) : int(Effect::Count)); ++a) {
        demo::What w;
        w.model = Model(m);
        w.press = g;
        if (g < G_COUNT) w.action = KeyAction(a);
        else w.effect = Effect(a);
        const double len = demo::Length(w, s);
        ++demos;
        if (!(len > 1000 && len < 9000) || demo::Title(w).empty() || demo::Says(w, s).empty() || !demo::Still(w, s).buttons) ++bad;
        bool pressed = false;
        for (double t = 0; t < len; t += 37) {
          const demo::Frame f = demo::At(w, s, t);
          pressed |= f.buttons != 0;
          int open = 0;
          for (const demo::Shape& p : f.shapes) {
            if (!std::isfinite(p.x + p.y + p.w + p.h + p.r + p.a) || p.w < 0 || p.h < 0 || p.a < 0 || p.a > 1.001f) ++bad;
            if (p.kind == demo::Shape::Clip) ++open;
            if (p.kind == demo::Shape::Unclip && --open < 0) ++bad;
            if (p.kind == demo::Shape::Area && p.pts.size() < 3) ++bad;
          }
          if (open || f.shapes.empty()) ++bad;
        }
        if (!pressed) ++bad;
      }
  printf("  %d demos\n", demos);
  CHECK(bad == 0);
  printf("keyboard\n");
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  s = Settings();
  key(VK_TAB);
  key(VK_TAB);  // which remote
  key(VK_TAB);  // which button
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.keys[0].light == Effect::Magnifier);
  key(VK_TAB);
  key(VK_LEFT);
  CHECK(s.keys[0].second == Effect::Magnifier);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.pressure == 3);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.keys[0].act[G_TAP] == KeyAction::Nothing);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.keys[0].act[G_TAP2] == KeyAction::MouseClick);
  key(VK_TAB);  // past the end: back at the tabs
  key(VK_TAB);
  key(VK_TAB);
  key(VK_RIGHT);  // Back & Next
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.keys[0].act[G_BACK] == KeyAction::Nothing);
  click(140, 230);  // the action button in the drawing
  key(VK_TAB);
  key(VK_TAB);
  key(VK_TAB);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.keys[0].act[G_ACTION2] == KeyAction::VolumeUp);
  key(VK_TAB);  // the real laser: nothing to set, but its demo
  wait(150);
  key(VK_RIGHT);
  CHECK(s.keys[0].act[G_ACTION2] == KeyAction::VolumeUp);
  key(VK_TAB);
  key(VK_RIGHT);
  key(VK_RIGHT);
  CHECK(s.pane == 2);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.pointerSpeed == 5);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.steady == 3);
  key(VK_TAB);
  key(VK_SPACE);
  CHECK(!s.recenter);
  key(VK_TAB);
  key(VK_SPACE);
  CHECK(s.centerOnSlide);
  for (int p = 0; p < 6; ++p) {  // every pane: tab through everything, both languages
    UiPreviewSetup(p, Effect(1 + p % 5), 192, false, true);
    g_german = p & 1;
    for (int i = 0; i < 20; ++i) {
      key(VK_TAB);
      key(i & 1 ? VK_LEFT : VK_RIGHT);
    }
  }
  key(VK_ESCAPE);  // only ends an effect
  CHECK(IsWindow(h));
  SendMessageW(h, WM_CLOSE, 0, 0);
  CHECK(!IsWindow(h));
}

static void Save(HWND h, const std::wstring& file);

// The menu of a pop-up button. It runs its own loop, so a timer goes through it, step by step.
static HWND g_menuOwner;
static std::vector<std::function<void(HWND)>> g_menuSteps;
static size_t g_menuStep;
static HWND OpenMenu() {
  HWND menu = nullptr;
  while ((menu = FindWindowExW(nullptr, menu, L"FreelightMenu", nullptr)) != nullptr)
    if (GetWindowThreadProcessId(menu, nullptr) == GetCurrentThreadId()) return menu;
  return nullptr;
}
static std::vector<uint32_t> Grab(HWND h) {
  RECT rc;
  GetClientRect(h, &rc);
  BITMAPINFO bi{};
  bi.bmiHeader = {sizeof bi.bmiHeader, rc.right, -rc.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
  void* bits = nullptr;
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HGDIOBJ old = SelectObject(dc, bmp);
  SendMessageW(h, WM_PRINTCLIENT, WPARAM(dc), PRF_CLIENT);
  GdiFlush();
  const uint32_t* p = static_cast<const uint32_t*>(bits);
  std::vector<uint32_t> out(p, p + size_t(rc.right) * size_t(rc.bottom));
  SelectObject(dc, old);
  DeleteObject(bmp);
  DeleteDC(dc);
  return out;
}
static void CALLBACK MenuStep(HWND, UINT, UINT_PTR id, DWORD) {
  HWND menu = OpenMenu();
  if (g_menuStep >= g_menuSteps.size() || !menu) {
    CHECK(g_menuStep >= g_menuSteps.size());  // else it closed too early
    KillTimer(nullptr, id);
    if (menu) PostMessageW(g_menuOwner, WM_KEYDOWN, VK_ESCAPE, 0);
    return;
  }
  g_menuSteps[g_menuStep++](menu);
}
static void WithMenu(HWND h, int x, int y, std::vector<std::function<void(HWND)>> steps) {
  // What Windows still has to say about the window must not close the menu.
  for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
  g_menuOwner = h;
  g_menuSteps = std::move(steps);
  g_menuStep = 0;
  const UINT_PTR id = SetTimer(nullptr, 0, 160, MenuStep);  // longer than a demo waits
  SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
  SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
  KillTimer(nullptr, id);
  CHECK(g_menuStep == g_menuSteps.size());
  CHECK(!OpenMenu());
}
static void TestMenu(FakeHost& host, const std::wstring& dir) {
  printf("menu\n");
  Settings& s = host.s;
  auto key = [](WPARAM vk) { PostMessageW(g_menuOwner, WM_KEYDOWN, vk, 0); };
  auto tick = [] { SendMessageW(g_menuOwner, WM_TIMER, 2, 0); };
  auto shows = [&](int press, KeyAction a) {
    auto is = [&] { return UiPreviewShown().press == press && UiPreviewShown().action == a; };
    tick();
    for (int i = 0; i < 40 && !is(); ++i) Sleep(25), tick();  // opening the menu may take a while on a busy PC
    CHECK(is());
  };
  for (int dark = 0; dark < 2; ++dark) {
    s = Settings();
    s.model = SPOTLIGHT_2;
    HWND h = UiPreviewSetup(0, Effect::Spotlight, 96, false, dark == 1);
    WithMenu(h, 600, 549, {
        [&](HWND) { shows(G_TAP2, KeyAction::Default); key(VK_DOWN); },
        [&](HWND) { shows(G_TAP2, KeyAction::MouseClick); key(VK_DOWN); },
        [&](HWND m) {
          shows(G_TAP2, KeyAction::HoldSpotlight);
          Save(m, dir + (dark ? L"\\menue-dunkel.png" : L"\\menue-hell.png"));
          key(VK_RIGHT);
        },
        [&](HWND) {
          tick();
          CHECK(UiPreviewShown().action > KeyAction::EndShow);  // the other column
          key(VK_ESCAPE);
        }});
    CHECK(s.keys[SPOTLIGHT_2].act[G_TAP2] == KeyAction::Default);  // left as it was
    CHECK(IsWindow(h));                                  // Esc closed only the menu
    WithMenu(h, 600, 549, {[&](HWND) { key(VK_DOWN); key(VK_DOWN); key(VK_RETURN); }});
    CHECK(s.keys[SPOTLIGHT_2].act[G_TAP2] == KeyAction::HoldSpotlight);
    WithMenu(h, 600, 549, {  // the pointer
        [&](HWND m) { SendMessageW(m, WM_MOUSEMOVE, 0, MAKELPARAM(60, 20)); },
        [&](HWND m) { shows(G_TAP2, KeyAction::Default); SendMessageW(m, WM_MOUSEMOVE, 0, MAKELPARAM(60, 52)); },
        [&](HWND m) { shows(G_TAP2, KeyAction::MouseClick); SendMessageW(m, WM_LBUTTONUP, 0, MAKELPARAM(60, 52)); }});
    CHECK(s.keys[SPOTLIGHT_2].act[G_TAP2] == KeyAction::MouseClick);
    WithMenu(h, 600, 549, {[&](HWND m) { SendMessageW(m, WM_LBUTTONDOWN, 0, MAKELPARAM(-40, 20)); }});  // beside it
    WithMenu(h, 600, 549, {[&](HWND) { SendMessageW(g_menuOwner, WM_KILLFOCUS, 0, 0); }});
    CHECK(s.keys[SPOTLIGHT_2].act[G_TAP2] == KeyAction::MouseClick);
  }
  for (int dark = 0; dark < 2; ++dark) {  // Which remote is set up: a list of names, if both are there.
    s = Settings();
    s.model = SPOTLIGHT_2;
    HWND h = UiPreviewSetup(0, Effect::Spotlight, 96, false, dark == 1);
    WithMenu(h, 110, 144, {[&](HWND m) {
      tick();
      CHECK(!UiPreviewShown());  // no press, so no demo
      Save(m, dir + (dark ? L"\\liste-dunkel.png" : L"\\liste-hell.png"));
      key(VK_RIGHT);  // there is only one column
      key(VK_UP);
      key(VK_RETURN);
    }});
    CHECK(s.model == SPOTLIGHT_1);
    WithMenu(h, 110, 144, {[&](HWND) { key(VK_DOWN); key(VK_ESCAPE); }});
    CHECK(s.model == SPOTLIGHT_1);
    WithMenu(h, 110, 144, {[&](HWND m) { SendMessageW(m, WM_LBUTTONUP, 0, MAKELPARAM(60, 52)); }});
    CHECK(s.model == SPOTLIGHT_2);
    SendMessageW(h, WM_KEYDOWN, VK_TAB, 0);  // the keyboard is on it: without opening it
    SendMessageW(h, WM_KEYDOWN, VK_LEFT, 0);
    CHECK(s.model == SPOTLIGHT_1);
    SendMessageW(h, WM_KEYDOWN, VK_RIGHT, 0);
    SendMessageW(h, WM_KEYDOWN, VK_RIGHT, 0);
    CHECK(s.model == SPOTLIGHT_2);
  }
  {  // In a small, scrolled window the menu looks the same, and what is pointed at is what is seen.
    s = Settings();
    s.model = SPOTLIGHT_2;
    HWND h = UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
    std::vector<uint32_t> tall, low;
    WithMenu(h, 600, 549, {[&](HWND m) { tall = Grab(m); }, [&](HWND m) { SendMessageW(m, WM_KEYDOWN, 0, 0); key(VK_ESCAPE); }});
    RECT rc;
    GetWindowRect(h, &rc);
    SetWindowPos(h, nullptr, 0, 0, rc.right - rc.left, 470, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(h, WM_MOUSEWHEEL, MAKEWPARAM(0, -5 * WHEEL_DELTA), 0);
    for (int i = 0; i < 60; ++i) SendMessageW(h, WM_TIMER, 1, 0);
    CHECK(UiPreviewScroll() > 60);
    WithMenu(h, 600, 549 - int(UiPreviewScroll()), {[&](HWND m) { low = Grab(m); key(VK_ESCAPE); }});
    CHECK(!tall.empty() && tall == low);
    SetWindowPos(h, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    WithMenu(h, 600, 549, {[&](HWND) { PostMessageW(h, WM_KEYDOWN, VK_RETURN, 1 << 30); },  // held on since it opened
                           [&](HWND) { host.now = BTN_NEXT; key(VK_RIGHT); },               // from the remote
                           [&](HWND) { host.now = 0; tick(); },
                           [&](HWND) { shows(G_TAP2, KeyAction::Default); key(VK_ESCAPE); }});
    SendMessageW(h, WM_KEYDOWN, VK_ESCAPE, 1 << 30);
    CHECK(IsWindow(h));
  }
  {  // A real press shows what is set for it, for three seconds.
    s = Settings();
    s.model = SPOTLIGHT_2;
    HWND h = UiPreviewSetup(0, Effect::Spotlight, 96, false, true);
    g_menuOwner = h;
    UiPreviewDemo(demo::What(), 0);
    auto pressed = [](Model m, int press, Effect e = Effect::None, KeyAction a = KeyAction::Default, bool after = false) {
      demo::What w;
      w.model = m;
      w.press = press;
      w.effect = e;
      w.action = a;
      w.after = after;
      SettingsWindowPressed(w);
    };
    pressed(SPOTLIGHT_1, G_NEXT);  // the other remote
    CHECK(!UiPreviewShown());
    // On another page: nothing there, and nothing that turns up when this one is opened.
    SendMessageW(h, WM_LBUTTONDOWN, 0, MAKELPARAM(202, 94));
    SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(202, 94));
    CHECK(s.pane == 1);
    pressed(SPOTLIGHT_2, G_TAP);
    SendMessageW(h, WM_LBUTTONDOWN, 0, MAKELPARAM(82, 94));
    SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(82, 94));
    SendMessageW(h, WM_MOUSELEAVE, 0, 0);
    CHECK(s.pane == 0);
    tick();
    CHECK(!UiPreviewShown());
    host.now = BTN_NEXT;
    pressed(SPOTLIGHT_2, G_NEXT);
    shows(G_NEXT, KeyAction::Default);
    host.now = 0;
    Sleep(1000);
    Save(h, dir + L"\\gedrueckt-weiter.png");
    pressed(SPOTLIGHT_2, demo::kHard, Effect::Magnifier);  // the next one takes over at once
    host.now = BTN_HARD;
    Sleep(1500);
    tick();
    CHECK(UiPreviewShown().press == demo::kHard && UiPreviewShown().effect == Effect::Magnifier);
    Save(h, dir + L"\\gedrueckt-fest.png");
    Sleep(1400);
    tick();
    host.now = 0;
    Sleep(300);
    tick();
    CHECK(UiPreviewShown().press == demo::kHard);  // held for longer: until a moment after
    Sleep(900);
    tick();
    CHECK(!UiPreviewShown());
    for (int g = 0; g <= demo::kLaserHold; ++g)
      for (int a = 0; a < (g < G_COUNT ? int(KeyAction::Count) : int(Effect::Count)); ++a) {
        demo::What w;
        w.press = g;
        if (g < G_COUNT) w.action = KeyAction(a);
        else w.effect = Effect(a);
        const demo::Take t = demo::Once(w, s);
        if (!(t.from >= 0 && t.to > t.from + 500 && t.to < demo::Length(w, s))) {
          printf("  %d %d\n", g, a);
          CHECK(false);
        }
      }
  }
  // Clicked without moving after the keyboard was used: the demo is that of what was clicked.
  s = Settings();
  s.model = SPOTLIGHT_2;
  HWND h = UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(515, 260));
  SendMessageW(h, WM_KEYDOWN, VK_TAB, 0);
  SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(515, 260));
  SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(515, 260));
  Sleep(150);
  SendMessageW(h, WM_TIMER, 2, 0);
  CHECK(s.keys[SPOTLIGHT_2].light == Effect::Laser && UiPreviewShown().press == demo::kLight && UiPreviewShown().effect == Effect::Laser);

  // What a press just made has changed, not what the next one would do.
  {
    demo::What w;
    w.press = G_TAP2;
    w.action = KeyAction::NextEffect;
    w.after = true;
    w.effect = Effect::Magnifier;
    CHECK(demo::Says(w, s).find(EffectName(Effect::Magnifier)) != std::wstring::npos);
    w.action = KeyAction::HoldMagnifier;  // switched back
    w.effect = Effect::Spotlight;
    CHECK(demo::Says(w, s).find(EffectName(Effect::Spotlight)) != std::wstring::npos);
    bool dims = false;
    for (double ms = 0; ms < demo::Length(w, s); ms += 100)
      for (const demo::Shape& p : demo::At(w, s, ms).shapes) dims |= p.kind == demo::Shape::Dim;
    CHECK(dims);
    w.effect = Effect::None;
    CHECK(demo::Says(w, s).find(EffectName(Effect::Magnifier)) == std::wstring::npos);
  }

  // A double press that is not set shows what two short presses do.
  auto says = [&](const demo::What& w, double ms, const wchar_t* text) {
    for (const demo::Shape& p : demo::At(w, s, ms).shapes)
      if (p.kind == demo::Shape::Text && p.text == text && p.x >= 0 && p.x < demo::kW) return true;
    return false;
  };
  demo::What two;
  two.model = SPOTLIGHT_2;
  two.press = G_BACK2;
  s.keys[SPOTLIGHT_2].act[G_BACK] = KeyAction::FirstSlide;
  CHECK(says(two, 100, L"5") && says(two, 2000, L"1"));
  s.keys[SPOTLIGHT_2].act[G_BACK] = KeyAction::Default;
  CHECK(says(two, 2000, L"3"));
  s.keys[SPOTLIGHT_2].act[G_BACK] = KeyAction::Custom;
  s.keys[SPOTLIGHT_2].chord[G_BACK] = VK_F7;
  CHECK(says(two, 700, L"F7"));
  two.press = G_ACTION2;  // the picture that stays: highlight is held while the effect shows
  two.action = KeyAction::HoldMagnifier;
  CHECK(demo::Still(two, s).buttons == BTN_SOFT && demo::Still(two, s).ringAt == BTN_ACTION);
  s = Settings();
}

static void Save(HWND h, const std::wstring& file) {
  RECT rc;
  GetClientRect(h, &rc);
  HDC sdc = GetDC(nullptr), dc = CreateCompatibleDC(sdc);
  HBITMAP bmp = CreateCompatibleBitmap(sdc, rc.right, rc.bottom);
  HGDIOBJ old = SelectObject(dc, bmp);
  SendMessageW(h, WM_PRINTCLIENT, WPARAM(dc), PRF_CLIENT);
  SelectObject(dc, old);
  {
    Gdiplus::Bitmap b(bmp, nullptr);
    CLSID png;
    CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
    b.Save(file.c_str(), &png, nullptr);
  }
  DeleteObject(bmp);
  DeleteDC(dc);
  ReleaseDC(nullptr, sdc);
}

// Every demo in eight moments and its still picture, only the left column.
static void SaveDemos(FakeHost& host, const std::wstring& dir) {
  std::vector<demo::What> all;
  auto add = [&](Model m, int press, KeyAction a, Effect e = Effect::None, uint16_t chord = 0) {
    demo::What w;
    w.model = m;
    w.press = press;
    w.action = a;
    w.effect = e;
    w.chord = chord;
    all.push_back(w);
  };
  for (int e = 0; e < int(Effect::Count); ++e) add(e & 1 ? SPOTLIGHT_1 : SPOTLIGHT_2, demo::kLight, KeyAction::Default, Effect(e));
  add(SPOTLIGHT_2, demo::kHard, KeyAction::Default, Effect::Laser);
  add(SPOTLIGHT_2, demo::kLaserHold, KeyAction::Default);
  add(SPOTLIGHT_2, G_ACTION, KeyAction::Default);
  for (int a = int(KeyAction::Nothing); a < int(KeyAction::Count); ++a) {
    static const int presses[] = {G_TAP2, G_BACK, G_NEXT2, G_ACTION, G_TAP, G_ACTION2};
    const bool hold = KeyAction(a) == KeyAction::PageBack || KeyAction(a) == KeyAction::PageForward || IsMove(KeyAction(a));
    add(a % 4 ? SPOTLIGHT_2 : SPOTLIGHT_1, hold ? (a & 1 ? G_BACK_HOLD : G_NEXT_HOLD) : presses[a % (a % 4 ? 6 : 3)], KeyAction(a),
        Effect::None, KeyAction(a) == KeyAction::Custom ? CHORD_CTRL | CHORD_SHIFT | VK_F5 : 0);
  }
  add(SPOTLIGHT_2, G_NEXT_HOLD, KeyAction::VolumeUp);
  constexpr int kCols = 9, kPerSheet = 4, kCw = 196, kCh = 520;
  for (size_t at = 0; at < all.size(); at += kPerSheet) {
    Gdiplus::Bitmap sheet(kCols * kCw, kPerSheet * kCh, PixelFormat32bppRGB);
    Gdiplus::Graphics g(&sheet);
    for (size_t i = at; i < all.size() && i < at + kPerSheet; ++i)
      for (int c = 0; c < kCols; ++c) {
        host.s.model = all[i].model;
        HWND h = UiPreviewSetup(0, Effect::Spotlight, 96, false, i % 8 > 5);
        const double ms = demo::Length(all[i], host.s) * (c + 0.75) / (kCols - 1);
        UiPreviewDemo(all[i], c == kCols - 1 ? -1 : ms);
        RECT rc;
        GetClientRect(h, &rc);
        HDC sdc = GetDC(nullptr), dc = CreateCompatibleDC(sdc);
        HBITMAP bmp = CreateCompatibleBitmap(sdc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(dc, bmp);
        SendMessageW(h, WM_PRINTCLIENT, WPARAM(dc), PRF_CLIENT);
        SelectObject(dc, old);
        Gdiplus::Bitmap b(bmp, nullptr);
        g.DrawImage(&b, INT(c * kCw), INT((i - at) * kCh), 12, 124, kCw, kCh, Gdiplus::UnitPixel);
        DeleteObject(bmp);
        DeleteDC(dc);
        ReleaseDC(nullptr, sdc);
      }
    CLSID png;
    CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
    sheet.Save((dir + L"\\demo-" + std::to_wstring(10 + at / kPerSheet) + L".png").c_str(), &png, nullptr);
  }
  UiPreviewDemo(demo::What(), 0);
  // The pictures in the rows: every action once.
  for (int part = 0; part < 6; ++part) {
    host.s = Settings();
    KeyPrefs& k = host.s.keys[0];
    for (int g = 0; g < 6; ++g) {
      static const int presses[] = {G_BACK, G_BACK2, G_BACK_HOLD, G_NEXT, G_NEXT2, G_NEXT_HOLD};
      k.act[presses[g]] = KeyAction((part * 6 + g) % int(KeyAction::Count));
      k.chord[presses[g]] = CHORD_CTRL | VK_F5;
    }
    UiPreviewKey(1);
    Save(UiPreviewSetup(0, Effect::Spotlight, 144, false, part % 2 == 1), dir + L"\\zeilen-" + std::to_wstring(part) + L".png");
  }
  UiPreviewKey(0);
  host.s = Settings();
}

// The clock on the presenter's screen, in its three looks and with a long text.
static void SaveTimers(const std::wstring& file) {
  Gdiplus::Bitmap b(560, 480, PixelFormat32bppARGB);
  Gdiplus::Graphics g(&b);
  g.Clear(Gdiplus::Color(255, 90, 110, 130));
  const wchar_t* texts[] = {L"24:59", L"4:12", L"+1:08", L"+125:30", L"0:00"};
  for (int i = 0; i < 5; ++i) {
    g.ResetTransform();
    g.TranslateTransform(20.f + (i % 2) * 270.f, 30.f + (i / 2) * 150.f);
    DrawTimer(g, 252, 96, texts[i], i == 4 ? TimerWindow::Flash : TimerWindow::Look(i > 2 ? 2 : i));
  }
  CLSID png;
  CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
  b.Save(file.c_str(), &png, nullptr);
}

int wmain(int argc, wchar_t** argv) {
  // On a desktop of its own: no key typed meanwhile gets into the test, and the test takes the focus from nobody.
  const std::wstring desk = L"FreelightTest" + std::to_wstring(GetCurrentProcessId());
  if (HDESK d = CreateDesktopW(desk.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr); !d || !SetThreadDesktop(d))
    printf("(no desktop of its own: %lu)\n", GetLastError());
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  const std::wstring dir = argc > 1 ? argv[1] : L".";
  ULONG_PTR tok;
  Gdiplus::GdiplusStartupInput in;
  Gdiplus::GdiplusStartup(&tok, &in, nullptr);
  const std::wstring only = argc > 2 ? argv[2] : L"";
  auto part = [&](const wchar_t* name) { return only.empty() || only == name; };
  if (part(L"pictures")) SaveTimers(dir + L"\\29-uhr.png");
  FakeHost host;
  host.s.keys[0].second = Effect::Magnifier;
  ShowSettingsWindow(GetModuleHandleW(nullptr), &host);
  auto shot = [&](const wchar_t* name, int pane, Effect fx, int dpi, bool dark, bool de, bool focus = false) {
    g_german = de;
    if (part(L"pictures")) Save(UiPreviewSetup(pane, fx, dpi, focus, dark), dir + L"\\" + name + L".png");
  };
  shot(L"1-tasten-hell", 0, Effect::Spotlight, 144, false, true);
  host.now = BTN_SOFT;
  shot(L"2-tasten-leicht-dunkel", 0, Effect::Spotlight, 144, true, true);
  host.now = BTN_HARD;
  shot(L"3-tasten-fest-hell", 0, Effect::Spotlight, 144, false, true);
  host.now = 0;
  shot(L"4-effekt-spotlight-hell", 1, Effect::Spotlight, 144, false, true);
  shot(L"5-effekt-stift-dunkel", 1, Effect::Draw, 144, true, true);
  host.s.alarmAt = 890;
  shot(L"27-zeiger-hell", 2, Effect::Spotlight, 144, false, true);
  shot(L"28-zeiger-dunkel", 2, Effect::Spotlight, 144, true, true);
  shot(L"20-vortrag-hell", 3, Effect::Spotlight, 144, false, true);
  host.timer = true;
  host.breath = 6200;
  shot(L"21-vortrag-dunkel", 3, Effect::Spotlight, 144, true, true);
  host.timer = false;
  host.breath = -1;
  shot(L"6-allgemein-hell", 4, Effect::Spotlight, 144, false, true);
  shot(L"7-hilfe-dunkel", 5, Effect::Spotlight, 144, true, true);
  shot(L"22-hilfe-adressen", 5, Effect::Spotlight, 144, false, true, true);
  shot(L"8-fokus-100-prozent", 0, Effect::Spotlight, 96, false, true, true);
  UiPreviewKey(1);
  host.now = BTN_BACK;
  host.s.keys[0].act[G_NEXT_HOLD] = KeyAction::BlackScreen;
  shot(L"11-zurueck-weiter-hell", 0, Effect::Spotlight, 144, false, true);
  host.now = 0;
  host.s.keys[0].act[G_BACK2] = KeyAction::FirstSlide;
  shot(L"12-zurueck-weiter-dunkel", 0, Effect::Spotlight, 144, true, true, true);
  UiPreviewKey(2);
  host.s.keys[0].act[G_ACTION2] = KeyAction::BlackScreen;
  shot(L"13-action-hell", 0, Effect::Spotlight, 144, false, true);
  shot(L"14-hilfe-voll", 5, Effect::Spotlight, 144, false, true);
  UiPreviewKey(0);
  host.s.model = SPOTLIGHT_1;
  host.now = BTN_SOFT;
  shot(L"15-spotlight1-hell", 0, Effect::Spotlight, 144, false, true);
  host.now = 0;
  shot(L"16-spotlight1-dunkel", 0, Effect::Spotlight, 144, true, true);
  UiPreviewKey(1);
  host.s.keys[1].act[G_BACK_HOLD] = KeyAction::MoveScroll;
  host.s.keys[1].act[G_NEXT_HOLD] = KeyAction::Custom;
  host.s.keys[1].chord[G_NEXT_HOLD] = CHORD_CTRL | CHORD_SHIFT | VK_F5;
  shot(L"17-spotlight1-tasten", 0, Effect::Spotlight, 144, false, true);
  shot(L"18-spotlight1-hilfe", 5, Effect::Spotlight, 144, false, true);
  shot(L"19-effekt-lupe", 1, Effect::Magnifier, 144, false, true);
  host.s.lensForm = int(Form::Angular), host.s.lensRatio = 25;
  shot(L"31-lupe-eckig", 1, Effect::Magnifier, 144, false, false);
  host.s.lensForm = int(Form::Round), host.s.lensRatio = 20;
  host.s.spotForm = int(Form::Angular), host.s.spotDraw = true;
  shot(L"32-spotlight-eckig-aufziehen", 1, Effect::Spotlight, 144, false, true);
  UiPreviewKey(0);
  host.s = Settings();
  shot(L"9-englisch", 0, Effect::Spotlight, 96, true, false);
  if (part(L"pictures"))
    for (bool de : {false, true}) {  // with the demo of the spotlight
      g_german = de;
      HWND h = UiPreviewSetup(0, Effect::Spotlight, 144, false, false);
      demo::What w;
      w.press = demo::kLight;
      w.effect = Effect::Spotlight;
      UiPreviewDemo(w, 1700);
      Save(h, dir + (de ? L"\\docs-settings.de.png" : L"\\docs-settings.png"));
      UiPreviewDemo(demo::What(), 0);
    }
  host.s.spotForm = int(Form::Angular);
  shot(L"docs-effects", 1, Effect::Spotlight, 144, false, false);
  shot(L"docs-effects.de", 1, Effect::Spotlight, 144, false, true);
  host.s.spotForm = int(Form::Round);
  host.breath = 6200;
  shot(L"docs-talk", 3, Effect::Spotlight, 144, false, false);
  shot(L"docs-talk.de", 3, Effect::Spotlight, 144, false, true);
  host.breath = -1;
  host.only = SPOTLIGHT_1;
  shot(L"24-nur-spotlight1", 0, Effect::Spotlight, 144, false, true);
  shot(L"25-nur-spotlight1-effekte", 1, Effect::Magnifier, 144, false, true);
  host.only = SPOTLIGHT_2;
  shot(L"30-nur-spotlight2-allgemein", 4, Effect::Spotlight, 144, false, true);
  shot(L"26-nur-spotlight2", 0, Effect::Spotlight, 144, true, true);
  host.only = -1;
  host.connected = false;
  shot(L"10-getrennt", 0, Effect::Spotlight, 96, false, true);
  host.connected = true;
  g_german = true;
  if (part(L"demos")) SaveDemos(host, dir);
  if (part(L"menu")) TestMenu(host, dir);
  if (part(L"input")) TestInput(host);
  Gdiplus::GdiplusShutdown(tok);
  printf("\n%s (%d failures)\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
