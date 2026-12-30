// SPDX-License-Identifier: MIT
// Freelight: tray app that turns the Logitech Spotlight 2 highlight button into
// smooth on-screen effects, without Logi Options+.
#include "common.h"

#include <commctrl.h>
#include <dbt.h>
#include <tlhelp32.h>

#include <map>
#include <set>

#include "cursor.h"
#include "diag.h"
#include "nav.h"
#include "overlay.h"
#include "presenter.h"
#include "settings.h"
#include "talk.h"
#include "timerwin.h"
#include "demo.h"
#include "ui.h"

namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>

#include "../res/resource.h"

namespace {

enum : UINT_PTR {
  TIMER_HOLD = 1,
  TIMER_MOTION,
  TIMER_OTHER_APPS,
  TIMER_RESCAN,
  TIMER_SAVE,
  TIMER_DIAG,
  TIMER_TAP,
  TIMER_DEMO,
  TIMER_NAV,
  TIMER_NAV_LIT,
  TIMER_REPEAT,
  TIMER_LENS,
  TIMER_TALK,
  TIMER_BREATH,
  TIMER_BUZZ_END,
  TIMER_FEEL,
  TIMER_MOVE,
  TIMER_CLOCK,
  TIMER_SCREEN,
  TIMER_FLASH,
};

enum : UINT {
  ID_STATUS = 100,
  ID_SOFT_BASE = 200,  // + Effect
  ID_HARD_BASE = 300,  // + Effect
  ID_SOFT1_BASE = 500,  // the same for the Spotlight 1
  ID_REAL_LASER = 400,
  ID_CLEAR_INK,
  ID_TIMER,
  ID_BREATHE,
  ID_PAUSE,
  ID_SETTINGS,
  ID_DIAGNOSTICS,
  ID_AUTOSTART,
  ID_QUIT,
};

const GUID kHidGuid = {0x4D1E55B2, 0xF16F, 0x11CF, {0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30}};

// Haptic waveforms of feature 0x19B0.
constexpr uint8_t kWaveSharp = 0x00;
constexpr uint8_t kWaveSubtle = 0x04;

// Another program that talks to the remote and would fight with us, or null.
const wchar_t* OtherRemoteApp() {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return nullptr;
  PROCESSENTRY32W pe{};
  pe.dwSize = sizeof pe;
  const wchar_t* found = nullptr;
  if (Process32FirstW(snap, &pe)) {
    do {
      if (_wcsicmp(pe.szExeFile, L"logioptionsplus_agent.exe") == 0 ||
          _wcsicmp(pe.szExeFile, L"LogiOptionsPlus.exe") == 0 ||
          _wcsicmp(pe.szExeFile, L"LogiOptions.exe") == 0) {
        found = L"Logi Options+";
        break;
      }
      if (_wcsicmp(pe.szExeFile, L"LogiPresentation.exe") == 0 ||
          _wcsicmp(pe.szExeFile, L"LogiPresentationUI.exe") == 0)
        found = L"Logitech Presentation";
      if (_wcsicmp(pe.szExeFile, L"Limelight.exe") == 0) found = L"Limelight";
    } while (Process32NextW(snap, &pe));
  }
  CloseHandle(snap);
  return found;
}

// PowerPoint's slide show itself, wherever the presenter view is.
HWND SlideShow() {
  HWND show = FindWindowW(L"screenClass", nullptr);
  return show && IsWindowVisible(show) ? show : nullptr;
}

// The screens that some program fills completely (a show, a PDF, a video, a game).
std::set<HMONITOR> CoveredMonitors() {
  std::set<HMONITOR> found;
  EnumWindows([](HWND h, LPARAM l) -> BOOL {
    if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
    if (GetWindowLongW(h, GWL_EXSTYLE) & (WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return TRUE;
    if ((GetWindowLongW(h, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) return TRUE;
    DWORD cloaked = 0;
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    wchar_t cls[32] = {};
    GetClassNameW(h, cls, 32);
    if (cloaked || !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW")) return TRUE;
    RECT r{};
    MONITORINFO mi{sizeof mi};
    HMONITOR m = MonitorFromWindow(h, MONITOR_DEFAULTTONULL);
    if (m && GetWindowRect(h, &r) && GetMonitorInfoW(m, &mi) && r.left <= mi.rcMonitor.left &&
        r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom)
      reinterpret_cast<std::set<HMONITOR>*>(l)->insert(m);
    return TRUE;
  }, reinterpret_cast<LPARAM>(&found));
  return found;
}

// A slide show or anything else that fills a screen (PDF, Google Slides, ...). With two screens
// PowerPoint keeps the presenter view in front, so look for the show itself, too.
bool PresentationRunning() {
  if (SlideShow()) return true;
  HWND h = GetForegroundWindow();
  DWORD pid = 0;
  GetWindowThreadProcessId(h, &pid);
  wchar_t cls[32] = {};
  GetClassNameW(h, cls, 32);
  if (!h || pid == GetCurrentProcessId() || !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW")) return false;
  RECT r{};
  MONITORINFO mi{sizeof mi};
  GetWindowRect(h, &r);
  GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
  return (GetWindowLongW(h, GWL_STYLE) & WS_CAPTION) != WS_CAPTION && r.left <= mi.rcMonitor.left &&
         r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
}

// Would dragging pan here? A PowerPoint show takes the end of a drag for a click and turns the
// slide, except while it is zoomed in: then the pointer is a hand of its own. (The system's
// hand means a link, and that should not be clicked either.)
bool CanPan() {
  // What counts is the window under the pointer: with two screens the presenter view is in front.
  POINT at{};
  GetCursorPos(&at);
  const HWND show = SlideShow();
  if (!show || GetAncestor(WindowFromPoint(at), GA_ROOT) != show) return true;
  CURSORINFO c{sizeof c};
  return GetCursorInfo(&c) && (c.flags & CURSOR_SHOWING) && c.hCursor && c.hCursor != LoadCursorW(nullptr, IDC_ARROW) &&
         c.hCursor != LoadCursorW(nullptr, IDC_HAND);
}

// Presses a key with CHORD_* modifiers.
void SendChord(uint16_t chord) {
  INPUT in[8] = {};
  UINT n = 0;
  auto add = [&](WORD key, bool up) {
    INPUT& i = in[n++];
    i.type = INPUT_KEYBOARD;
    i.ki.wVk = key;
    i.ki.dwExtraInfo = FREELIGHT_KEY;
    i.ki.wScan = WORD(MapVirtualKeyW(key, MAPVK_VK_TO_VSC));
    i.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (IsExtendedKey(key) ? KEYEVENTF_EXTENDEDKEY : 0);
  };
  const struct {
    uint16_t bit;
    WORD vk;
  } mods[] = {{CHORD_CTRL, VK_CONTROL}, {CHORD_ALT, VK_MENU}, {CHORD_SHIFT, VK_SHIFT}};
  const WORD vk = WORD(chord & 0xFF);
  if (!vk) return;
  for (auto& m : mods)
    if (chord & m.bit) add(m.vk, false);
  add(vk, false);
  add(vk, true);
  for (int i = 2; i >= 0; --i)
    if (chord & mods[i].bit) add(mods[i].vk, true);
  SendInput(n, in, sizeof(INPUT));
}
void SendKeyTap(WORD vk) { SendChord(vk); }

void SendMouse(DWORD flags, LONG dx = 0, LONG dy = 0, DWORD data = 0) {
  INPUT in{};
  in.type = INPUT_MOUSE;
  in.mi.dx = dx;
  in.mi.dy = dy;
  in.mi.mouseData = data;
  in.mi.dwFlags = flags;
  in.mi.dwExtraInfo = FREELIGHT_KEY;
  SendInput(1, &in, sizeof in);
}

// A finger leaving a hard press passes through the light one for up to this long (ms).
constexpr double kLettingGo = 350;

// How far the remote has to move for one step while back or next is held. Measured: moving the
// arm up or down once reports 400 to 800 with a Spotlight 2 and about 1200 with a Spotlight 1.
constexpr int kScrollStep = 160, kVolumeStep = 60, kPanStart = 12;

void SendLeftClick() {
  INPUT in[2] = {};
  in[0].type = in[1].type = INPUT_MOUSE;
  in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
  in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
  SendInput(2, in, sizeof(INPUT));
}

// One of the two remotes: its connection and what its buttons are doing right now.
struct Remote {
  explicit Remote(Model m) : model(m), p(m) {}
  const Model model;
  Presenter p;
  PressLogic presses;
  LPARAM buttons = 0;
  double lastButtonChange = -1e9;
  double motionUntil = 0;  // the pointer is moving: the highlight button is held
  double motionBurstStart = 0;
  int motionBurst = 0;
  double holdHardUntil = 0;
  double hardUp = -1e9;    // when the hard press ended
  double heldSince = 0;
  int heldPath = 0;        // how far the pointer was moved in it
  int heldMotion = 0;      // pointer reports during this hold
  bool movedInHold = false;  // the remote does move the pointer while we take the hold over
  int stillHolds = 0;
  int repeats = 0;
  double lastNudge = -1e9;
  LPARAM navLit = 0;
  double navUntil = 0;
  KeyAction repeat = KeyAction::Default;
  // Back or next is held and the remote's motion does something.
  KeyAction move = KeyAction::Default;
  int moveX = 0, moveY = 0;    // not yet turned into a step
  int movedX = 0, movedY = 0;  // in all, for the log
  int moves = 0;
  bool dragging = false;       // the left mouse button is down for panning
  bool batteryLow = false;     // told about it since the last charge
  bool batteryBuzz = false;    // ... but not yet felt: with the next press
  double swallowTaps = 0;      // a tap just ended a frozen effect, so this one does nothing
  // Set by a press: holding the highlight button shows this instead of the usual effect.
  Effect holdFx = Effect::None;
  Effect usual = Effect::None;  // the usual effect, to notice when it is changed in Settings
  // For Settings, which shows what a press does.
  int holdTold = -1;            // demo::kLight or kHard: told that this is held
  double lastPress = 0;         // when a press that may wait for a second one came in

  // The light press, when it is left to the remote: it is held while the remote moves the
  // pointer (its gyro reports constantly while the button is down).
  bool MotionLight() const { return p.LightFromMotion() && NowMs() < motionUntil; }
  bool Held() const { return (buttons & (BTN_SOFT | BTN_HARD)) || MotionLight(); }
  // Letting go of a hard press passes through the light press for a moment.
  // Left to the remote, the light press only counts once motion arrives after that.
  bool StillHard(double now) const {
    return now < holdHardUntil || (!(buttons & BTN_SOFT) && motionUntil - 250 < hardUp + kLettingGo);
  }
};

class App : public UiHost {
 public:
  int Run(HINSTANCE inst, bool background, Effect demo = Effect::None);

  // UiHost
  Settings& Prefs() override { return s_; }
  void PrefsChanged() override;
  std::wstring StatusLine() override;
  int StatusLevel() override;
  void TryEffect(Effect e) override;
  void Preview(Effect e) override {
    previewEffect_ = e;
    UpdateEffect();
  }
  void OpenDiagnostics() override;
  bool HasActionButton(Model m) override { return r_[m].p.HasActionButton(); }
  bool HasPointerSpeed() override { return r_[0].p.HasPointerSpeed() || r_[1].p.HasPointerSpeed(); }
  bool HasPressure(Model m) override { return r_[m].p.HasPressure(); }
  LPARAM RemoteButtons(Model m) override {
    const Remote& r = r_[m];
    return r.buttons | (r.MotionLight() ? BTN_SOFT : 0) | (NowMs() < r.navUntil ? r.navLit : 0);
  }
  bool RemoteConnected(Model m) override { return r_[m].p.Connected(); }
  std::wstring TimerLine() override;
  bool TimerRunning() override { return talk_.Running(); }
  void ToggleTimer() override { talk_.Running() ? StopTimer() : StartTimer(); }
  double BreathMs() override { return breathStart_ < 0 ? -1 : NowMs() - breathStart_; }
  void ToggleBreath() override;
  void ResetSettings(HWND owner) override;
  bool Autostart() override { return AutostartEnabled(); }
  void SetAutostartPref(bool on) override { SetAutostart(on); }

  static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM w, LPARAM l);

 private:
  LRESULT Handle(UINT msg, WPARAM w, LPARAM l);
  void AddTrayIcon();
  void UpdateTray();
  void Balloon(const wchar_t* title, const wchar_t* text);
  void WarnOtherApp();
  void ShowMenu();
  void OnCommand(UINT id);
  void ApplySettings();
  Presenter::Config PresenterConfig(Model m) const;
  bool AnyHeld() const { return r_[0].Held() || r_[1].Held(); }
  Effect Desired() const;
  void UpdateEffect();
  void Recenter();
  void OnButtons(Remote& r, LPARAM mask);
  void OnHold(Remote& r);
  void OnHoldEnd(Remote& r);
  void OnPresses(Remote& r, LPARAM mask, LPARAM old);
  void ShowNav(Remote& r, LPARAM bits);
  void Tell(const Remote& r, Gesture g, KeyAction a);
  void TellHolds();
  Effect HoldAfter(const Remote& r, KeyAction a) const;
  void Do(Remote& r, KeyAction a, Gesture g);
  void OnMove(Remote& r, int dx, int dy);
  void EndMove(Remote& r);
  void SlideTurned();
  bool Unfreeze();
  void Freeze(Remote& r, Effect e);
  void MotionEnded();
  // What holding lightly / pressing hard shows: nothing while the real laser does it.
  bool RealLaser(const Remote& r, int cid) const {
    return r.model == SPOTLIGHT_2 && s_.physicalLaser && s_.laserKnown && s_.laserSrcCid == cid;
  }
  Effect LightEffect(const Remote& r) const {
    return RealLaser(r, 0x00D8) ? Effect::None : r.holdFx != Effect::None ? r.holdFx : s_.keys[r.model].light;
  }
  Effect HardEffect(const Remote& r) const { return RealLaser(r, 0x01A8) ? Effect::None : s_.keys[r.model].second; }
  void CheckBattery(Remote& r);
  void OnClock();
  void UpdateTimerWindow();
  void FlashClock(int ms, const std::wstring& text = L"");
  void ArmLens();
  void StartTimer();
  void TimerStarted();
  void StopTimer();
  void OnTalkTick();
  void OnBreathTick();
  void StopBreath();
  void OnSlideButton(bool next);
  void Buzz(int pulses, uint8_t wave = kWaveSharp, Remote* only = nullptr);
  void OnRawInput(HRAWINPUT h);
  int Classify(HANDLE dev);
  void OnRemoteMotion(Remote& r);
  void Latch(Effect e);
  void Haptic(Remote& r, uint8_t wf) {
    if (s_.haptics != HapticMode::Off) r.p.PlayHaptic(wf);
  }

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr;
  NOTIFYICONDATAW nid_{};
  UINT wmTaskbarCreated_ = 0;
  HICON trayIcon_ = nullptr, appIcon_ = nullptr;
  HDEVNOTIFY devNotify_ = nullptr;
  Settings s_;
  Overlay overlay_;
  Remote r_[MODEL_COUNT] = {Remote(SPOTLIGHT_2), Remote(SPOTLIGHT_1)};

  TalkTimer talk_;
  int talkShown_ = 0;         // minute shown in the tray
  double breathStart_ = -1, breathEnd_ = -1e9;
  Breath::Phase breathPhase_ = Breath::Done;
  TimerWindow timerWindow_;
  double flashUntil_ = 0;      // the clock is large and blinks
  std::wstring flashText_;     // ... showing this, if it would not show the time left
  int alarmSet_ = -1, lastClock_ = 0;  // the alarm as last seen, and the minute of the last look
  Effect frozen_ = Effect::None;       // stays on the screen after letting go
  double buzzUntil_ = -1;     // vibration stays on in the remote for the pulses
  int feltStrength_ = -1;     // vibration strength the remote last demonstrated
  double screenChanged_ = -1e9;  // when a key or click last changed what is on the screen
  int keyLogs_ = 0;
  bool oneFromMotion_ = false;  // Spotlight 1: see the hold as pointer motion (until restart)
  Effect latched_ = Effect::None;  // switched on, stays without holding a button
  Effect previewEffect_ = Effect::None;
  Effect shown_ = Effect::None;
  bool shownFromRemote_ = false;
  double lastEffectEnd_ = -1e9;
  const wchar_t* otherApp_ = nullptr;
  bool otherAppWarned_ = false;
  HANDLE diagProcess_ = nullptr;
  Effect demo_ = Effect::None;
  std::map<HANDLE, int> rawKinds_;
};

App* g_app = nullptr;

LRESULT CALLBACK App::WndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
  if (msg == WM_NCCREATE) {
    g_app->hwnd_ = h;
  }
  if (g_app && g_app->hwnd_ == h) return g_app->Handle(msg, w, l);
  return DefWindowProcW(h, msg, w, l);
}

LONG WINAPI CrashFilter(EXCEPTION_POINTERS*) {
  syscursor::Restore();
  pointerspeed::Release();
  return EXCEPTION_CONTINUE_SEARCH;
}

int App::Run(HINSTANCE inst, bool background, Effect demo) {
  inst_ = inst;
  s_.Load();
  feltStrength_ = s_.hapticStrength;
  talk_.Set(s_.talkMinutes, s_.remind1, s_.remind2, NowMs());
  const bool firstRun = !s_.welcomed;

  appIcon_ = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
  trayIcon_ = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(IDI_TRAY), IMAGE_ICON,
                                            GetSystemMetrics(SM_CXSMICON),
                                            GetSystemMetrics(SM_CYSMICON), 0));
  if (!trayIcon_) trayIcon_ = appIcon_;

  WNDCLASSEXW wc{sizeof wc};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = inst;
  wc.lpszClassName = APP_MAIN_CLASS;
  wc.hIcon = appIcon_;
  RegisterClassExW(&wc);
  // A hidden top-level window (not message-only) so display/device broadcasts reach us.
  CreateWindowExW(WS_EX_TOOLWINDOW, APP_MAIN_CLASS, APP_NAME, WS_POPUP, 0, 0, 0, 0, nullptr,
                  nullptr, inst, nullptr);
  if (!hwnd_) return 1;

  wmTaskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
  ChangeWindowMessageFilterEx(hwnd_, wmTaskbarCreated_, MSGFLT_ALLOW, nullptr);

  // Raw input: watch (never block) the remote's motion and slide keys.
  RAWINPUTDEVICE rid[2] = {};
  rid[0].usUsagePage = 0x01;
  rid[0].usUsage = 0x02;  // mouse
  rid[0].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
  rid[0].hwndTarget = hwnd_;
  rid[1].usUsagePage = 0x01;
  rid[1].usUsage = 0x06;  // keyboard
  rid[1].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
  rid[1].hwndTarget = hwnd_;
  if (!RegisterRawInputDevices(rid, 2, sizeof(RAWINPUTDEVICE)))
    Log("RegisterRawInputDevices failed: %lu", GetLastError());

  DEV_BROADCAST_DEVICEINTERFACE_W filter{};
  filter.dbcc_size = sizeof filter;
  filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
  filter.dbcc_classguid = kHidGuid;
  devNotify_ = RegisterDeviceNotificationW(hwnd_, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);

  for (Remote& r : r_) {
    r.presses.fire = [this, &r](PressLogic::Button b, bool twice) {
      static const Gesture gestures[][2] = {{G_TAP, G_TAP2}, {G_BACK, G_BACK2}, {G_NEXT, G_NEXT2}};
      const Gesture g = gestures[b][twice ? 1 : 0];
      KeyAction a = s_.keys[r.model].act[g];
      if (a == KeyAction::Default) {  // taken over, so do what the remote would have done
        a = g == G_TAP ? KeyAction::MouseClick : g == G_BACK ? KeyAction::PreviousSlide
            : g == G_NEXT ? KeyAction::NextSlide : KeyAction::Nothing;
      }
      Tell(r, g, s_.keys[r.model].act[g]);
      if (r.lastPress < r.heldSince) r.holdTold = -1;  // it only waited for a second one: show the hold again
      Do(r, a, g);
    };
  }

  overlay_.Start();
  overlay_.SetParams(OverlayParams::From(s_));
  for (Remote& r : r_) {
    r.p.Configure(PresenterConfig(r.model));
    r.p.Start(hwnd_);
  }
  timerWindow_.moved = [this](int x, int y) {
    s_.clockX = x;
    s_.clockY = y;
    SetTimer(hwnd_, TIMER_SAVE, 400, nullptr);
  };
  AddTrayIcon();
  ApplySettings();  // also starts what depends on the time: alarm, clock

  otherApp_ = OtherRemoteApp();
  Log("app: other programs for the remote: %s", otherApp_ ? Narrow(otherApp_).c_str() : "none");
  SetTimer(hwnd_, TIMER_OTHER_APPS, 30000, nullptr);

  if (firstRun) {
    s_.welcomed = true;
    s_.Save();
    ShowSettingsWindow(inst_, this);
    Balloon(Tr(L"Freelight is running", L"Freelight läuft"),
            Tr(L"Hold the highlight button for the spotlight, press it hard "
               L"(Spotlight 1: press twice, then hold) for the second one. "
               L"Settings live in the tray icon.",
               L"Highlight-Taste halten für den ersten Effekt, fest drücken (Spotlight 1: "
               L"doppelt drücken, dann halten) für den zweiten. "
               L"Die Einstellungen findest du über das Symbol neben der Uhr."));
  } else if (!background) {
    ShowSettingsWindow(inst_, this);
  }
  if (otherApp_) WarnOtherApp();

  if (demo != Effect::None) {  // developer aid: --demo=<effect> shows it for 5 seconds
    Latch(demo);
    demo_ = demo;
    SetTimer(hwnd_, TIMER_DEMO, 5000, nullptr);
  }

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (IsSettingsDialogMessage(&msg)) continue;
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  CloseSettingsWindow();
  for (Remote& r : r_) EndMove(r);
  timerWindow_.Hide();
  syscursor::Restore();
  pointerspeed::Release();
  for (Remote& r : r_) r.p.Stop();
  overlay_.Stop();
  Shell_NotifyIconW(NIM_DELETE, &nid_);
  if (devNotify_) UnregisterDeviceNotification(devNotify_);
  s_.Save();
  return 0;
}

void App::AddTrayIcon() {
  nid_ = NOTIFYICONDATAW{};
  nid_.cbSize = sizeof nid_;
  nid_.hWnd = hwnd_;
  nid_.uID = 1;
  nid_.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
  nid_.uCallbackMessage = WM_APP_TRAY;
  nid_.hIcon = trayIcon_;
  wcscpy_s(nid_.szTip, L"Freelight");
  Shell_NotifyIconW(NIM_ADD, &nid_);
  nid_.uVersion = NOTIFYICON_VERSION_4;
  Shell_NotifyIconW(NIM_SETVERSION, &nid_);
  UpdateTray();
}

void App::UpdateTray() {
  std::wstring tip = L"Freelight — " + (talk_.Running() ? TimerLine() + L" · " : L"") + StatusLine();
  wcsncpy_s(nid_.szTip, tip.c_str(), _TRUNCATE);
  nid_.uFlags = NIF_TIP | NIF_SHOWTIP;
  Shell_NotifyIconW(NIM_MODIFY, &nid_);
  RefreshSettingsWindow();
}

void App::Balloon(const wchar_t* title, const wchar_t* text) {
  NOTIFYICONDATAW n = nid_;
  n.uFlags = NIF_INFO;
  wcsncpy_s(n.szInfoTitle, title, _TRUNCATE);
  wcsncpy_s(n.szInfo, text, _TRUNCATE);
  n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
  n.hBalloonIcon = appIcon_;
  Shell_NotifyIconW(NIM_MODIFY, &n);
}

void App::WarnOtherApp() {
  otherAppWarned_ = true;
  Balloon((std::wstring(otherApp_) + Tr(L" is running", L" läuft")).c_str(),
          Tr(L"It also controls the remote and will fight with Freelight. Quit it from its "
             L"tray icon, or uninstall it.",
             L"Es steuert den Spotlight ebenfalls und stört Freelight. Beende es über sein "
             L"Symbol neben der Uhr oder deinstalliere es."));
}

std::wstring App::StatusLine() {
  if (r_[0].p.Paused()) return Tr(L"Paused: diagnostics window is open", L"Pausiert: Diagnosefenster ist offen");
  const bool both = r_[0].p.Connected() && r_[1].p.Connected();
  std::wstring t;
  for (const Remote& r : r_) {
    if (!r.p.Connected()) continue;
    if (!t.empty()) t += L" · ";
    t += r.model == SPOTLIGHT_1 ? L"Spotlight 1" : r.p.DeviceName();
    if (!both) t += r.p.Transport() == 2 ? L" · Bluetooth" : Tr(L" · USB receiver", L" · USB-Empfänger");
    const int b = r.p.Battery();
    if (b < 0) {  // the Spotlight 1 does not know its level while it charges
      if (r.p.Charging()) t += both ? Tr(L" (charging)", L" (lädt)") : Tr(L" · charging", L" · lädt");
      continue;
    }
    t += both ? L" (" : L" · ";
    t += Tr(L"battery ", L"Akku ") + std::to_wstring(b) + Tr(L"%", L" %");
    if (r.p.Charging()) t += Tr(L", charging", L", lädt");
    if (both) t += L")";
  }
  if (t.empty())
    return Tr(L"Looking for your Spotlight… press a button on it",
              L"Suche deinen Spotlight … drück eine Taste daran");
  if (otherApp_) t += std::wstring(L" · ") + otherApp_ + Tr(L" is running", L" stört");
  if (s_.paused) t += Tr(L" · effects paused", L" · Effekte pausiert");
  return t;
}

int App::StatusLevel() {
  if (!r_[0].p.Connected() && !r_[1].p.Connected()) return 0;
  return otherApp_ || s_.paused ? 2 : 1;
}

Presenter::Config App::PresenterConfig(Model m) const {
  const KeyPrefs& k = s_.keys[m];
  Presenter::Config c;
  c.divertSoft = !s_.paused;
  c.divertHard = !s_.paused;
  if (!s_.paused) {
    const auto set = [&k](Gesture g) { return k.act[g] != KeyAction::Default; };
    c.divertAction = set(G_ACTION2);
    c.divertTap = set(G_TAP) || set(G_TAP2) || s_.freeze;  // a tap ends a frozen effect
    if (set(G_BACK) || set(G_BACK2)) c.divertKeys.insert(hidpp::CID_BACK);
    if (set(G_BACK_HOLD)) c.divertKeys.insert(hidpp::CID_BACK_HOLD);
    if (set(G_NEXT) || set(G_NEXT2)) c.divertKeys.insert(hidpp::CID_NEXT);
    if (set(G_NEXT_HOLD)) c.divertKeys.insert(hidpp::CID_NEXT_HOLD);
    // By itself the remote sends nothing at all for a short press of the action button.
    if (m == SPOTLIGHT_2) c.divertKeys.insert(hidpp::CID_LASER_SHORT);
    if (IsMove(k.act[G_BACK_HOLD])) c.moveKeys.insert(hidpp::CID_BACK_HOLD);
    if (IsMove(k.act[G_NEXT_HOLD])) c.moveKeys.insert(hidpp::CID_NEXT_HOLD);
  }
  if (m == SPOTLIGHT_2) {
    c.laserOn = s_.physicalLaser && s_.laserKnown;
    c.laserSrc = uint16_t(s_.laserSrcCid);
    c.laserDst = uint16_t(s_.laserDstCid);
    c.hardCid = uint16_t(s_.hardCid);
  } else {
    c.holdFromMotion = oneFromMotion_;
  }
  // "Never" is about presses: the timer and the breathing exercise need the vibration.
  c.hapticEnabled = s_.haptics != HapticMode::Off || s_.timerOn || talk_.Running() || breathStart_ >= 0 ||
                    NowMs() < buzzUntil_;
  c.hapticLevel = m == SPOTLIGHT_2 ? 100 : s_.hapticStrength;  // that one is weak enough as it is
  c.pointerSpeed = s_.pointerSpeed;
  c.pressure = s_.pressure;
  c.lightFromMotion = s_.lightFromMotion;
  return c;
}

void App::ApplySettings() {
  s_.Sanitize();
  overlay_.SetParams(OverlayParams::From(s_));
  if (s_.paused) {  // pausing ends an effect that was switched on
    latched_ = Effect::None;
    for (Remote& r : r_) EndMove(r);
  }
  if (s_.paused || !s_.freeze) frozen_ = Effect::None;
  if (s_.alarmAt != alarmSet_) {
    alarmSet_ = s_.alarmAt;
    SYSTEMTIME t;
    GetLocalTime(&t);
    lastClock_ = t.wHour * 60 + t.wMinute;
    if (alarmSet_ >= 0) SetTimer(hwnd_, TIMER_CLOCK, 5000, nullptr);
    else KillTimer(hwnd_, TIMER_CLOCK);
  }
  if (s_.ownScreen == 2) SetTimer(hwnd_, TIMER_SCREEN, 1000, nullptr);
  else KillTimer(hwnd_, TIMER_SCREEN);
  UpdateTimerWindow();
  for (Remote& r : r_) CheckBattery(r);
  // Another hold effect stays only while a button still leads there and back.
  for (Remote& r : r_) {
    bool reachable = false;
    for (KeyAction a : s_.keys[r.model].act) reachable |= HoldEffect(a) == r.holdFx;
    const Effect light = s_.keys[r.model].light;
    if (s_.paused || !reachable || light != r.usual) r.holdFx = Effect::None;
    r.usual = light;
  }
  talk_.Set(s_.talkMinutes, s_.remind1, s_.remind2, NowMs());
  if (!s_.timerOn) talk_.Forget();
  if (s_.hapticStrength != feltStrength_) SetTimer(hwnd_, TIMER_FEEL, 400, nullptr);  // let it be felt
  for (Remote& r : r_) r.p.Configure(PresenterConfig(r.model));
  UpdateEffect();
  UpdateTray();
}

void App::PrefsChanged() {
  ApplySettings();
  SetTimer(hwnd_, TIMER_SAVE, 400, nullptr);
}

void App::TryEffect(Effect e) {
  if (e == Effect::None) return;
  Latch(e);
}

void App::OpenDiagnostics() {
  if (diagProcess_) return;
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --diagnostics";
  STARTUPINFOW si{sizeof si};
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr,
                     nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    diagProcess_ = pi.hProcess;
    SetTimer(hwnd_, TIMER_DIAG, 1000, nullptr);
  }
}

// -------------------------------------------------------------------------- effects
Effect App::Desired() const {
  if (s_.paused) return Effect::None;
  const double now = NowMs();
  bool held = false;
  for (const Remote& r : r_) {
    Effect e;
    if (r.buttons & BTN_HARD) {
      e = HardEffect(r);
    } else if ((r.buttons & BTN_SOFT) || r.MotionLight()) {
      e = r.StillHard(now) ? HardEffect(r) : LightEffect(r);
    } else if (now < r.motionUntil) {
      e = LightEffect(r);  // HID++ not working: motion means pressed
    } else {
      continue;
    }
    held = true;
    if (e != Effect::None) return e;
  }
  if (held) return Effect::None;
  if (previewEffect_ != Effect::None) return previewEffect_;
  if (frozen_ != Effect::None) return frozen_;
  return latched_;
}

void App::Recenter() {
  // Prefer the PowerPoint slide show window, else the foreground window's monitor.
  HWND target = SlideShow();
  if (!target) target = GetForegroundWindow();
  HMONITOR mon = target ? MonitorFromWindow(target, MONITOR_DEFAULTTONEAREST)
                        : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO mi{sizeof mi};
  if (GetMonitorInfoW(mon, &mi))
    SetCursorPos((mi.rcMonitor.left + mi.rcMonitor.right) / 2,
                 (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2);
}

// Slide transitions can take a while: look again 0.3, 1 and 2.5 s after the last change.
void App::ArmLens() {
  if (shown_ != Effect::Magnifier) return;
  const double since = NowMs() - screenChanged_;
  for (double at : {300., 1000., 2500.})
    if (since < at - 5) {
      SetTimer(hwnd_, TIMER_LENS, UINT(at - since) + 5, nullptr);
      return;
    }
}

// What holding the highlight button shows once this action was run, if that is what it changes.
Effect App::HoldAfter(const Remote& r, KeyAction a) const {
  const Effect light = s_.keys[r.model].light, fx = HoldEffect(a);
  if (fx != Effect::None) return r.holdFx == fx || light == fx ? light : fx;
  if (a != KeyAction::NextEffect) return Effect::None;
  static const Effect order[] = {Effect::Spotlight, Effect::Squarelight, Effect::Magnifier, Effect::Laser, Effect::Draw};
  int i = 0;
  for (int k = 0; k < 5; ++k)
    if (order[k] == (r.holdFx != Effect::None ? r.holdFx : light)) i = k;
  return order[(i + 1) % 5];
}

// Settings shows what this press does. To be called before it is done: some actions change what the next one does.
void App::Tell(const Remote& r, Gesture g, KeyAction a) {
  if (s_.paused) return;
  demo::What w;
  w.model = r.model;
  w.press = g;
  w.action = a;
  if (a == KeyAction::Custom) w.chord = s_.keys[r.model].chord[g];
  w.after = HoldEffect(a) != Effect::None || a == KeyAction::NextEffect;
  if (w.after) w.effect = HoldAfter(r, a);
  SettingsWindowPressed(w);
}

// The same for the highlight button while it is held, also when a hard press eases into a light one.
void App::TellHolds() {
  const double now = NowMs();
  for (Remote& r : r_) {
    int is = -1;
    if (r.buttons & BTN_HARD) is = demo::kHard;
    else if (r.Held()) is = r.StillHard(now) ? r.holdTold : demo::kLight;
    if (is == r.holdTold) continue;
    r.holdTold = is;
    if (is < 0 || s_.paused) continue;
    demo::What w;
    w.model = r.model;
    w.press = is;
    w.effect = is == demo::kHard ? HardEffect(r) : LightEffect(r);
    SettingsWindowPressed(w);
  }
}

void App::UpdateEffect() {
  MotionEnded();
  TellHolds();
  if (AnyHeld() && !s_.paused) pointerspeed::Hold(s_.pointerSpeed);
  else pointerspeed::Release();
  const Effect e = Desired();
  if (e == shown_) return;
  const bool previewing = previewEffect_ != Effect::None && e == previewEffect_ && !AnyHeld();
  const bool fromRemote = !previewing && (latched_ == Effect::None || AnyHeld());
  if (shown_ == Effect::None && e != Effect::None && fromRemote && s_.recenter &&
      NowMs() - lastEffectEnd_ > 3000 && e != Effect::Draw)
    Recenter();
  shown_ = e;
  ArmLens();  // switched on in the middle of a slide transition?
  shownFromRemote_ = fromRemote;
  overlay_.SetEffect(e);
  if (e == Effect::None) {
    syscursor::Restore();
    lastEffectEnd_ = NowMs();
  } else if (s_.hideCursor && !previewing) {
    syscursor::Hide();
  } else {
    syscursor::Restore();
  }
}

// Ends an effect that stayed after letting go. False if there was none.
bool App::Unfreeze() {
  if (!s_.freeze) return false;
  const bool was = frozen_ != Effect::None;
  frozen_ = Effect::None;
  // A hold that is only seen as motion counts for another moment after it has ended. (If it
  // really goes on, the next few reports bring it back.)
  for (Remote& r : r_)
    if (!(r.buttons & (BTN_SOFT | BTN_HARD))) r.motionUntil = 0, r.motionBurst = 0;
  UpdateEffect();
  return was;
}

// The highlight button was let go: this effect stays, if that is wanted.
void App::Freeze(Remote&, Effect e) {
  if (!s_.freeze || s_.paused || e == Effect::None) return;
  frozen_ = e == Effect::Draw ? Effect::None : e;
}

// A hold seen only as motion is over once the motion has stopped for a moment.
void App::MotionEnded() {
  for (Remote& r : r_) {
    if (r.motionUntil == 0 || NowMs() < r.motionUntil) continue;
    const double last = r.motionUntil - 250;
    if (last - r.heldSince >= 300)
      Log("app: Spotlight %d moved the pointer by %d in %.0f ms", r.model == SPOTLIGHT_1 ? 1 : 2, r.heldPath, last - r.heldSince);
    r.motionUntil = 0;
    // Not after a short tap, and not after a hard press: that left its own effect.
    // And only a hold that was really seen, not the guess for a remote that is not set up yet.
    if (r.p.Connected() && r.p.LightFromMotion() && last - r.heldSince >= 300 && last >= r.hardUp + kLettingGo)
      Freeze(r, LightEffect(r));
  }
}

void App::Latch(Effect e) {
  frozen_ = Effect::None;
  latched_ = (latched_ == e) ? Effect::None : e;
  if (latched_ != Effect::None)
    overlay_.Toast(std::wstring(EffectName(latched_)) + Tr(L"  —  Esc to stop", L"  –  Esc beendet"));
  UpdateEffect();
}

// The highlight button starts being held (reported by the remote, or seen as motion).
void App::OnHold(Remote& r) {
  r.heldSince = NowMs();
  r.heldMotion = r.heldPath = 0;
  StopBreath();
  if (r.batteryBuzz) {
    r.batteryBuzz = false;
    Buzz(3, kWaveSharp, &r);
  }
  latched_ = Effect::None;  // the remote takes over from Settings
  r.holdTold = -1;
  if (s_.haptics == HapticMode::EveryPress) Haptic(r, kWaveSubtle);
}

void App::OnHoldEnd(Remote& r) {
  if (r.model != SPOTLIGHT_1 || r.p.LightFromMotion()) return;
  Log("app: Spotlight 1 moved the pointer by %d in %.0f ms", r.heldPath, NowMs() - r.heldSince);
  // Taking the hold over is only fine while the remote still moves the pointer. If it does
  // not, leave the hold to the remote from now on and see it as pointer motion.
  if (NowMs() - r.heldSince > 700) {
    Log("app: Spotlight 1 held for %.0f ms, %d pointer reports", NowMs() - r.heldSince, r.heldMotion);
    if (r.heldMotion > 0) {
      r.movedInHold = true;
    } else if (!r.movedInHold && ++r.stillHolds >= 3 && !oneFromMotion_) {
      Log("app: it does not move the pointer that way; leaving the hold to the remote");
      oneFromMotion_ = true;
      ApplySettings();
    }
  }
}

void App::OnButtons(Remote& r, LPARAM mask) {
  const LPARAM old = r.buttons, down = mask & ~old, up = old & ~mask;
  r.buttons = mask;
  RepaintSettingsWindow();
  r.lastButtonChange = NowMs();
  const bool motionMode = r.p.LightFromMotion();
  if (!motionMode) r.motionUntil = 0;  // HID++ reports the light press: motion means nothing
  const LPARAM highlight = BTN_SOFT | BTN_HARD;
  // Letting go of a hard press passes through the light press for a moment;
  // keep the hard-press effect briefly so that does not flash the other effect.
  if ((up & BTN_HARD) && (mask & BTN_SOFT)) {
    r.holdHardUntil = NowMs() + 170;
    SetTimer(hwnd_, TIMER_HOLD, 180, nullptr);
  } else if ((up & BTN_HARD) && motionMode) {
    // Whether the button is still held lightly only shows in the pointer motion that
    // follows, so keep the hard-press effect a little longer.
    r.holdHardUntil = NowMs() + 300;
    SetTimer(hwnd_, TIMER_HOLD, 310, nullptr);
  }
  if (up & BTN_HARD) {
    r.hardUp = NowMs();
    Freeze(r, HardEffect(r));
  } else if ((up & BTN_SOFT) && !(mask & highlight) && NowMs() - r.heldSince >= 300 && NowMs() - r.hardUp > kLettingGo) {
    Freeze(r, LightEffect(r));
  }
  if (down & BTN_HARD) {
    r.holdHardUntil = 0;
    latched_ = Effect::None;
    r.holdTold = -1;
    Haptic(r, kWaveSharp);
  } else if ((down & BTN_SOFT) && !(old & highlight)) {
    OnHold(r);
  }
  if ((up & BTN_SOFT) && !(mask & highlight)) OnHoldEnd(r);
  OnPresses(r, mask, old);
  UpdateEffect();
}

void App::OnPresses(Remote& r, LPARAM mask, LPARAM old) {
  const KeyPrefs& k = s_.keys[r.model];
  const LPARAM down = mask & ~old, holds = BTN_BACK_HOLD | BTN_NEXT_HOLD;
  if (old & ~mask & holds) EndMove(r);
  if (s_.paused) {  // the remote is just being told to do everything by itself again
    r.presses.Drop();
    return;
  }
  if (down & (BTN_TAP | BTN_DOUBLETAP | BTN_BACK | BTN_NEXT)) r.lastPress = NowMs();
  if (down & ~LPARAM(BTN_SOFT | BTN_HARD)) ShowNav(r, down & ~LPARAM(BTN_SOFT | BTN_HARD));
  double wait = 0;
  auto press = [&](PressLogic::Button b, Gesture one, Gesture two, KeyAction slide) {
    const bool pages = b != PressLogic::Highlight && (k.act[one] == KeyAction::Default || k.act[one] == slide);
    const KeyAction t = k.act[two];
    const bool absolute = t == KeyAction::FirstSlide || t == KeyAction::LastSlide ||
                          t == KeyAction::StartShow || t == KeyAction::EndShow;
    wait = std::max(wait, r.presses.Press(b, t != KeyAction::Default, pages && absolute, NowMs()));
  };
  if ((down & (BTN_TAP | BTN_DOUBLETAP)) && Unfreeze()) {  // this press was only for that
    r.presses.Drop();
    r.swallowTaps = NowMs() + PressLogic::Window(PressLogic::Highlight);
  }
  if ((down & BTN_TAP) && s_.freeze && r.p.LightFromMotion()) r.motionUntil = 0, r.motionBurst = 0;  // it was no hold
  const bool taps = NowMs() >= r.swallowTaps;
  if (taps && (down & BTN_TAP)) press(PressLogic::Highlight, G_TAP, G_TAP2, KeyAction::Default);
  if (down & BTN_BACK) press(PressLogic::Back, G_BACK, G_BACK2, KeyAction::PreviousSlide);
  if (down & BTN_NEXT) press(PressLogic::Next, G_NEXT, G_NEXT2, KeyAction::NextSlide);
  if (wait > 0) SetTimer(hwnd_, TIMER_NAV, 20, nullptr);  // both remotes share it: look often
  if (taps && (down & BTN_DOUBLETAP)) r.presses.Twice(PressLogic::Highlight, k.act[G_TAP2] != KeyAction::Default);
  // Holding, or another button: no second press will follow the last one.
  if (down & (BTN_ACTION | BTN_ACTION_SHORT | holds | BTN_SOFT | BTN_HARD)) r.presses.Flush();
  if (down & BTN_ACTION_SHORT) {
    const KeyAction a = k.act[G_ACTION];
    Tell(r, G_ACTION, a);
    // Whatever fills the screen is ended, too: in a browser F5 would load the slides anew.
    Do(r, a != KeyAction::Default ? a : PresentationRunning() ? KeyAction::EndShow : KeyAction::StartShow, G_ACTION);
  }
  if (down & BTN_ACTION) {
    Tell(r, G_ACTION2, k.act[G_ACTION2]);
    Do(r, k.act[G_ACTION2], G_ACTION2);
  }
  if (down & holds) {
    const Gesture g = (down & BTN_BACK_HOLD) ? G_BACK_HOLD : G_NEXT_HOLD;
    const KeyAction a = k.act[g];
    Tell(r, g, a);
    const bool pages = a == KeyAction::PageBack || a == KeyAction::PageForward;
    r.repeat = pages || a == KeyAction::VolumeUp || a == KeyAction::VolumeDown ? a : KeyAction::Default;
    r.repeats = 0;
    if (r.repeat != KeyAction::Default) SetTimer(hwnd_, TIMER_REPEAT, 160, nullptr);  // while held
    if (IsMove(a)) {
      EndMove(r);
      r.move = a;
      Haptic(r, kWaveSubtle);
    } else {
      Do(r, a, g);
    }
  }
}

// Back or next is held and the remote moves (up and left are negative, as for a mouse).
void App::OnMove(Remote& r, int dx, int dy) {
  if (r.move == KeyAction::Default || s_.paused) return;
  ++r.moves;
  r.movedX += dx;
  r.movedY += dy;
  r.moveX += dx;
  r.moveY += dy;
  if (r.move == KeyAction::MovePan) {
    if (!r.dragging) {
      if (std::abs(r.moveX) + std::abs(r.moveY) < kPanStart) return;  // a steady hand is no pan
      if (CanPan()) {
        r.dragging = true;
        SendMouse(MOUSEEVENTF_LEFTDOWN);
      }
    }
    SendMouse(MOUSEEVENTF_MOVE, r.moveX, r.moveY);
    r.moveX = r.moveY = 0;
    // Should the end of the hold ever get lost, the mouse button must not stay down.
    SetTimer(hwnd_, TIMER_MOVE, 3000, nullptr);
    return;
  }
  const int step = r.move == KeyAction::MoveScroll ? kScrollStep : kVolumeStep;
  for (; std::abs(r.moveY) >= step; r.moveY -= r.moveY > 0 ? step : -step) {
    const bool up = r.moveY < 0;
    if (r.move == KeyAction::MoveScroll) SendMouse(MOUSEEVENTF_WHEEL, 0, 0, DWORD(up ? WHEEL_DELTA : -WHEEL_DELTA));
    else SendKeyTap(up ? VK_VOLUME_UP : VK_VOLUME_DOWN);
  }
}

void App::EndMove(Remote& r) {
  if (r.dragging) SendMouse(MOUSEEVENTF_LEFTUP);
  if (r.move != KeyAction::Default)
    Log("app: held and moved by %d, %d in %d reports", r.movedX, r.movedY, r.moves);
  r.dragging = false;
  r.move = KeyAction::Default;
  r.moveX = r.moveY = r.movedX = r.movedY = r.moves = 0;
}

// The remote has turned the slide.
void App::SlideTurned() {
  Unfreeze();
  if (s_.centerOnSlide && !AnyHeld() && PresentationRunning()) Recenter();
}

// Every press of a slide button, taken over or not: the talk goes on.
void App::OnSlideButton(bool next) {
  StopBreath();
  if (next && s_.timerOn && talk_.Next(NowMs(), PresentationRunning())) TimerStarted();
}

// ... and it lights up in Settings for a moment (a short press is over in 45 ms).
void App::ShowNav(Remote& r, LPARAM bits) {
  OnSlideButton((bits & BTN_NEXT) != 0);
  if (r.batteryBuzz) {  // after the timer has started: more important than its short pulse
    r.batteryBuzz = false;
    Buzz(3, kWaveSharp, &r);
  }
  r.navLit = bits;
  r.navUntil = NowMs() + 250;
  RepaintSettingsWindow();
  SetTimer(hwnd_, TIMER_NAV_LIT, 260, nullptr);
}

// ------------------------------------------------------------- timer, breathing
void App::StartTimer() {
  talk_.Start(NowMs(), PresentationRunning());
  TimerStarted();
}

void App::TimerStarted() {
  Log("app: timer started, %d min", s_.talkMinutes);
  SetTimer(hwnd_, TIMER_TALK, 500, nullptr);
  ApplySettings();
  Buzz(1, kWaveSubtle);
}

void App::StopTimer() {
  talk_.Stop();
  ApplySettings();
}

std::wstring App::TimerLine() {
  if (!talk_.Running())
    return s_.timerOn ? Tr(L"Waiting for the first Next", L"Wartet auf das erste „Weiter“")
                      : Tr(L"Not running", L"Läuft gerade nicht");
  const double left = talk_.Left(NowMs());
  const int sec = left >= 0 ? int((left + 999) / 1000) : int(-left / 1000);
  wchar_t t[16];
  swprintf(t, 16, L"%d:%02d", sec / 60, sec % 60);
  return left >= 0 ? Tr(L"", L"Noch ") + std::wstring(t) + Tr(L" left", L"")
                   : std::wstring(t) + Tr(L" over time", L" über der Zeit");
}

void App::OnTalkTick() {
  const TalkTimer::Alert a = talk_.Tick(NowMs(), PresentationRunning());
  UpdateTimerWindow();
  if (!talk_.Busy()) KillTimer(hwnd_, TIMER_TALK);
  if (a == TalkTimer::Gone) {
    Log("app: timer stopped, the presentation is over");
    ApplySettings();
  }
  if (!talk_.Running()) return;
  if (a != TalkTimer::None) {
    Log("app: timer %s", a == TalkTimer::End ? "is over" : "reminder");
    StopBreath();
    Buzz(a == TalkTimer::End ? 4 : 2);
    if (a == TalkTimer::End) FlashClock(10000, L"0:00");
    else FlashClock(4000);
  }
  RepaintSettingsWindow();
  const int minute = int(talk_.Left(NowMs()) / 60000);
  if (minute != talkShown_) {
    talkShown_ = minute;
    UpdateTray();
  }
}

void App::ToggleBreath() {
  if (breathStart_ >= 0) {
    StopBreath();
    return;
  }
  breathStart_ = NowMs();
  breathPhase_ = Breath::Ready;
  SetTimer(hwnd_, TIMER_BREATH, 33, nullptr);
  ApplySettings();
}

void App::StopBreath() {
  if (breathStart_ < 0) return;
  breathStart_ = -1;
  breathEnd_ = NowMs();
  for (Remote& r : r_) r.p.StopAlarm();
  KillTimer(hwnd_, TIMER_BREATH);
  ApplySettings();
}

void App::OnBreathTick() {
  if (breathStart_ < 0) return;
  const Breath::Phase p = Breath::At(NowMs() - breathStart_).phase;
  if (p != breathPhase_) {
    breathPhase_ = p;
    if (p == Breath::In) Buzz(2);
    if (p == Breath::Out) Buzz(1);
    if (p == Breath::Done) {
      Buzz(1, kWaveSubtle);
      breathStart_ = -1;
      KillTimer(hwnd_, TIMER_BREATH);
      ApplySettings();
      return;
    }
  }
  RepaintSettingsWindow();
}

// Once per charge: a message now, and three pulses when the remote is next in the hand.
void App::CheckBattery(Remote& r) {
  const int b = r.p.Battery();
  if (!r.p.Connected()) return;
  if (r.p.Charging() || b > 25) {
    r.batteryLow = r.batteryBuzz = false;
  } else if (b >= 0 && b < 15 && s_.batteryAlarm && !r.batteryLow) {
    r.batteryLow = r.batteryBuzz = true;
    const std::wstring name = r.model == SPOTLIGHT_1 ? L"Spotlight 1" : L"Spotlight 2";
    Log("app: battery of the %s is low (%d%%)", Narrow(name).c_str(), b);
    Balloon((name + Tr(L": battery low", L": Akku fast leer")).c_str(),
            (Tr(L"Only ", L"Noch ") + std::to_wstring(b) +
             Tr(L"% left. Please charge it soon.", L" %. Bitte bald aufladen.")).c_str());
  }
  if (!s_.batteryAlarm) r.batteryBuzz = false;
}

void App::OnClock() {
  SYSTEMTIME t;
  GetLocalTime(&t);
  const int now = t.wHour * 60 + t.wMinute;
  const bool due = ClockReached(lastClock_, now, s_.alarmAt);
  lastClock_ = now;
  if (!due) return;
  Log("app: alarm at %02d:%02d", s_.alarmAt / 60, s_.alarmAt % 60);
  wchar_t at[16];
  swprintf(at, 16, L"%d:%02d", s_.alarmAt / 60, s_.alarmAt % 60);
  FlashClock(10000, at);
  if (!PresentationRunning())
    Balloon((std::wstring(Tr(L"It is ", L"Es ist ")) + at + Tr(L"", L" Uhr")).c_str(),
            Tr(L"The alarm you set in Freelight.", L"Dein Alarm aus Freelight."));
  s_.alarmAt = -1;  // once
  StopBreath();
  Buzz(4);
  PrefsChanged();
}

// The Spotlight 2 only vibrates softly, so what matters is also hard to miss on the presenter's
// own screen: the clock is twice as large for a while and blinks once a second.
void App::FlashClock(int ms, const std::wstring& text) {
  flashUntil_ = NowMs() + ms;
  flashText_ = text;
  SetTimer(hwnd_, TIMER_FLASH, 500, nullptr);
  UpdateTimerWindow();
}

// Only with a second screen, and never on one the audience sees. PowerPoint tells which that
// is. Otherwise the show is where a program fills the screen, and the clock is only shown on
// the main screen; if both are full, it is not clear who sees what, so there is none.
void App::UpdateTimerWindow() {
  timerWindow_.Place(s_.clockX, s_.clockY);
  std::wstring text;
  TimerWindow::Look look = TimerWindow::Plain;
  if (s_.ownScreen == 1 && talk_.Running()) {
    const double left = talk_.Left(NowMs());
    const int sec = left >= 0 ? int((left + 999) / 1000) : int(-left / 1000);
    wchar_t t[24];
    swprintf(t, 24, L"%ls%d:%02d", left < 0 ? L"+" : L"", sec / 60, sec % 60);
    text = t;
    const int soon = std::max(s_.remind1, s_.remind2);
    look = left < 0 ? TimerWindow::Over : left <= soon * 60000. ? TimerWindow::Soon : TimerWindow::Plain;
  } else if (s_.ownScreen == 2) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t t[16];
    swprintf(t, 16, L"%d:%02d", int(now.wHour), int(now.wMinute));
    text = t;
  }
  const bool flash = NowMs() < flashUntil_ && s_.ownScreen != 0;
  if (flash) {
    if (!flashText_.empty() && !(s_.ownScreen == 1 && talk_.Running())) {
      text = flashText_;
      look = TimerWindow::Over;
    }
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    if (animations && int((flashUntil_ - NowMs()) / 500) % 2)
      look = look == TimerWindow::Over ? TimerWindow::Flash : TimerWindow::Plain;
  }
  if (text.empty()) return timerWindow_.Hide();
  const HMONITOR main = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
  HMONITOR show = nullptr, mine = main;
  if (HWND w = SlideShow()) {
    show = MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST);
    HWND presenterView = FindWindowW(L"PodiumParent", nullptr);
    if (presenterView && IsWindowVisible(presenterView))
      mine = MonitorFromWindow(presenterView, MONITOR_DEFAULTTONEAREST);
  } else {
    const std::set<HMONITOR> covered = CoveredMonitors();
    if (covered.size() == 1) show = *covered.begin();
  }
  if (show && mine != show) timerWindow_.Show(mine, text, look, flash);
  else timerWindow_.Hide();
}

// Vibrates in every connected remote, whichever is in the hand, or only in one.
void App::Buzz(int pulses, uint8_t wave, Remote* only) {
  if (s_.haptics == HapticMode::Off) {
    const int ms = pulses * 1000 + 4000;  // resting remotes take a moment
    buzzUntil_ = NowMs() + ms;
    for (Remote& r : r_) r.p.Configure(PresenterConfig(r.model));
    SetTimer(hwnd_, TIMER_BUZZ_END, UINT(ms) + 50, nullptr);
  }
  for (Remote& r : r_) {
    if (!r.p.Connected() || (only && only != &r)) continue;
    if (wave == kWaveSubtle) r.p.PlayHaptic(wave);
    else r.p.PlayAlarm(pulses, pulses >= 4);  // four pulses: time is up
  }
}

void App::ResetSettings(HWND owner) {
  TASKDIALOGCONFIG c{};
  c.cbSize = sizeof c;
  c.hwndParent = owner;
  c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
  c.pszWindowTitle = APP_NAME;
  c.pszMainIcon = TD_WARNING_ICON;
  c.pszMainInstruction = Tr(L"Go back to the factory settings?", L"Auf Werkseinstellungen zurücksetzen?");
  c.pszContent = Tr(L"Your buttons, effects, colours, timer and vibration are lost. This cannot be undone.",
                    L"Deine Tasten, Effekte, Farben, der Timer und die Vibration gehen verloren. "
                    L"Das lässt sich nicht rückgängig machen.");
  const TASKDIALOG_BUTTON b[] = {{IDYES, Tr(L"Reset", L"Zurücksetzen")}, {IDCANCEL, Tr(L"Cancel", L"Abbrechen")}};
  c.cButtons = 2;
  c.pButtons = b;
  c.nDefaultButton = IDCANCEL;
  int pressed = 0;
  if (FAILED(TaskDialogIndirect(&c, &pressed, nullptr, nullptr)) || pressed != IDYES) return;
  Settings d;
  d.welcomed = true;  // not settings: what the window showed last
  d.pane = s_.pane;
  d.model = s_.model;
  s_ = d;
  for (Remote& r : r_) r.holdFx = Effect::None;
  if (talk_.Running()) StopTimer();
  Log("app: factory settings restored");
  PrefsChanged();
}

void App::Do(Remote& r, KeyAction a, Gesture g) {
  const bool everyday = a == KeyAction::Default || a == KeyAction::Nothing || a == KeyAction::MouseClick ||
                        a == KeyAction::PreviousSlide || a == KeyAction::NextSlide ||
                        a == KeyAction::VolumeUp || a == KeyAction::VolumeDown ||
                        a == KeyAction::PageBack || a == KeyAction::PageForward;
  if (!everyday) Haptic(r, kWaveSubtle);
  // The remote only moves the pointer while the highlight button is held, so an effect that
  // stays on by itself would just stand still. Instead, choose what holding shows.
  const Effect fx = HoldEffect(a);
  if (fx != Effect::None) {
    const Effect light = s_.keys[r.model].light, next = HoldAfter(r, a);
    r.holdFx = next == light ? Effect::None : next;
    overlay_.Toast(EffectName(next));
    UpdateEffect();
    return;
  }
  switch (a) {
    case KeyAction::MouseClick: SendLeftClick(); break;
    case KeyAction::PageBack:
    case KeyAction::PreviousSlide: SendKeyTap(VK_LEFT); SlideTurned(); break;
    case KeyAction::PageForward:
    case KeyAction::NextSlide: SendKeyTap(VK_RIGHT); SlideTurned(); break;
    case KeyAction::FirstSlide: SendKeyTap(VK_HOME); SlideTurned(); break;
    case KeyAction::LastSlide: SendKeyTap(VK_END); SlideTurned(); break;
    case KeyAction::Custom: {
      const uint16_t chord = s_.keys[r.model].chord[g];
      SendChord(chord);
      if ((chord >= VK_PRIOR && chord <= VK_DOWN) || chord == VK_SPACE || chord == VK_RETURN) SlideTurned();
      break;
    }
    case KeyAction::StartShow: SendKeyTap(VK_F5); break;
    case KeyAction::ContinueShow: SendChord(CHORD_SHIFT | VK_F5); break;
    case KeyAction::EndShow: SendKeyTap(VK_ESCAPE); break;
    case KeyAction::BlackScreen: SendKeyTap('B'); break;
    case KeyAction::WhiteScreen: SendKeyTap('W'); break;
    case KeyAction::VolumeUp: SendKeyTap(VK_VOLUME_UP); break;
    case KeyAction::VolumeDown: SendKeyTap(VK_VOLUME_DOWN); break;
    case KeyAction::Mute: SendKeyTap(VK_VOLUME_MUTE); break;
    case KeyAction::PlayPause: SendKeyTap(VK_MEDIA_PLAY_PAUSE); break;
    case KeyAction::ClearDrawing: overlay_.ClearInk(); break;
    case KeyAction::RestartTimer: StartTimer(); break;
    case KeyAction::Breathe:
      if (NowMs() - breathEnd_ > 900) ToggleBreath();  // else this very press has just ended it
      break;
    case KeyAction::NextEffect: {
      Effect& light = s_.keys[r.model].light;
      light = HoldAfter(r, a);
      r.holdFx = Effect::None;
      overlay_.Toast(EffectName(light));
      PrefsChanged();
      break;
    }
    default: break;
  }
}

// 0 = not a Spotlight, 1 = Spotlight 2 over Bluetooth, 2 = a receiver that may also carry
// other devices, 3 = Spotlight 1 (Bluetooth or its own receiver)
int App::Classify(HANDLE dev) {
  auto it = rawKinds_.find(dev);
  if (it != rawKinds_.end()) return it->second;
  int kind = 0;
  UINT len = 0;
  GetRawInputDeviceInfoW(dev, RIDI_DEVICENAME, nullptr, &len);
  if (len) {
    std::wstring name(len + 1, L'\0');
    if (GetRawInputDeviceInfoW(dev, RIDI_DEVICENAME, name.data(), &len) != UINT(-1)) {
      for (auto& c : name) c = wchar_t(towlower(c));
      auto has = [&](const wchar_t* part) { return name.find(part) != std::wstring::npos; };
      if (has(L"pid&b506") || has(L"pid_b506")) kind = 1;
      else if (has(L"vid_046d&pid_c548")) kind = 2;
      else if (has(L"pid&b503") || has(L"pid_b503") || has(L"vid_046d&pid_c53e")) kind = 3;
    }
  }
  rawKinds_[dev] = kind;
  return kind;
}

void App::OnRemoteMotion(Remote& r) {
  const double now = NowMs();
  if (now - r.motionBurstStart > 200) {
    r.motionBurstStart = now;
    r.motionBurst = 0;
  }
  ++r.motionBurst;
  ++r.heldMotion;
  if (r.p.LightFromMotion()) {
    // The light press is left to the remote (taking it over stops the hard press from
    // being reported), so the remote moving the pointer is how we know it is held.
    const bool wasHeld = now < r.motionUntil;
    if (!wasHeld && r.motionBurst < 3) return;  // ignore stray packets
    r.motionUntil = now + 250;
    SetTimer(hwnd_, TIMER_MOTION, 40, nullptr);
    if (!wasHeld) {
      if (!(r.buttons & BTN_HARD)) OnHold(r);
      r.p.Activity();  // the remote is awake: a good moment to check its setup
      RepaintSettingsWindow();
    }
    if (r.presses.Waiting() && now - r.heldSince > 250) r.presses.Flush();  // a hold, not a second tap
    UpdateEffect();
    return;
  }
  if (r.buttons & (BTN_SOFT | BTN_HARD)) return;  // HID++ is doing its job
  if (now - r.lastButtonChange < 400) return;     // trailing motion after a release
  if (r.motionBurst < 4) return;                  // ignore stray packets
  // The remote moves the pointer but we got no button event: it is not
  // configured (asleep, just reconnected, or HID++ unavailable). Fall back to
  // "motion means pressed" and ask the presenter to set the device up again.
  r.motionUntil = now + 250;
  SetTimer(hwnd_, TIMER_MOTION, 60, nullptr);
  if (r.p.Connected() && now - r.lastNudge > 2000) {
    r.lastNudge = now;
    r.p.Reconfigure();
  } else if (!r.p.Connected() && now - r.lastNudge > 4000) {
    r.lastNudge = now;
    r.p.Rescan();
  }
  UpdateEffect();
}

void App::OnRawInput(HRAWINPUT h) {
  alignas(8) BYTE buf[512];
  UINT size = sizeof buf;
  if (GetRawInputData(h, RID_INPUT, buf, &size, sizeof(RAWINPUTHEADER)) == UINT(-1)) return;
  const RAWINPUT* ri = reinterpret_cast<const RAWINPUT*>(buf);
  const int kind = ri->header.hDevice ? Classify(ri->header.hDevice) : 0;
  Remote* r = kind == 0 ? nullptr : &r_[kind == 3 ? SPOTLIGHT_1 : SPOTLIGHT_2];
  // Not connected, but something came from the remote or its receiver: the remote may just
  // have woken up, so look for it now instead of at the next (much later) retry.
  // A mouse on a shared receiver is no such sign, so look less often then.
  const double patience = kind == 2 && ri->header.dwType == RIM_TYPEMOUSE ? 15000 : 2000;
  if (r && !r->p.Connected() && !r->p.Paused() && NowMs() - r->lastNudge > patience) {
    r->lastNudge = NowMs();
    r->p.Rescan();
  }
  // Behind a shared receiver keys and clicks could come from another device.
  const bool sure = r && (kind != 2 || (r->p.Connected() && !r->p.ReceiverShared()));
  // The magnifier shows a still picture: take new ones once the screen has changed.
  auto screenChanges = [this] {
    screenChanged_ = NowMs();
    ArmLens();
  };
  // Slides also move on with a click, Enter or the up and down keys. Elsewhere those mean
  // something else, so drawings only go away for them while a show is in front.
  auto maybeNextSlide = [this] {
    wchar_t cls[32] = {};
    GetClassNameW(GetForegroundWindow(), cls, 32);
    if (s_.clearInkOnSlide && overlay_.HasInk() && wcscmp(cls, L"screenClass") == 0) overlay_.ClearInk();
  };
  if (ri->header.dwType == RIM_TYPEMOUSE) {
    const RAWMOUSE& m = ri->data.mouse;
    if (m.usButtonFlags & (RI_MOUSE_LEFT_BUTTON_UP | RI_MOUSE_WHEEL)) screenChanges();
    if (m.usButtonFlags & RI_MOUSE_LEFT_BUTTON_UP) maybeNextSlide();
    if (!r) return;
    if ((m.usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN) && sure)
      ShowNav(*r, BTN_TAP), Tell(*r, G_TAP, KeyAction::Default);  // its own click
    const bool moved = m.lLastX || m.lLastY;
    // With the light press left to the remote, every motion report counts (even one that
    // did not move: the gyro is on, so the button is held), and so does motion through a
    // receiver that only the presenter uses.
    const bool motionMode = r->p.LightFromMotion();
    if (moved || (motionMode && m.usButtonFlags == 0)) {
      r->heldPath += std::abs(int(m.lLastX)) + std::abs(int(m.lLastY));
      if (kind != 2 || (motionMode && !r->p.ReceiverShared())) OnRemoteMotion(*r);
    }
  } else if (ri->header.dwType == RIM_TYPEKEYBOARD) {
    const RAWKEYBOARD& kb = ri->data.keyboard;
    if (kb.Message != WM_KEYDOWN && kb.Message != WM_SYSKEYDOWN) return;
    if (r) {  // from the remote itself
      if (keyLogs_ < 12) {
        ++keyLogs_;
        Log("app: Spotlight %d sent key %02X", r->model == SPOTLIGHT_1 ? 1 : 2, kb.VKey);
      }
      const bool turns = kb.VKey == VK_LEFT || kb.VKey == VK_PRIOR || kb.VKey == VK_RIGHT || kb.VKey == VK_NEXT;
      if (sure && (kb.VKey == VK_LEFT || kb.VKey == VK_PRIOR)) ShowNav(*r, BTN_BACK), Tell(*r, G_BACK, KeyAction::Default);
      if (sure && (kb.VKey == VK_RIGHT || kb.VKey == VK_NEXT)) ShowNav(*r, BTN_NEXT), Tell(*r, G_NEXT, KeyAction::Default);
      // Whoever sent it: the slides move on, and that is what the timer waits for.
      if (!sure && (kb.VKey == VK_RIGHT || kb.VKey == VK_NEXT) && PresentationRunning()) OnSlideButton(true);
      if (turns && (sure || SlideShow())) SlideTurned();
    }
    switch (kb.VKey) {
      case VK_ESCAPE:
        Unfreeze();
        if (latched_ != Effect::None) {
          latched_ = Effect::None;
          UpdateEffect();
        }
        if (overlay_.HasInk()) overlay_.ClearInk();
        break;
      case VK_LEFT:
      case VK_RIGHT:
      case VK_PRIOR:
      case VK_NEXT:
      case VK_SPACE:
      case VK_HOME:
      case VK_END:
      case VK_F5:
        screenChanges();
        if (s_.clearInkOnSlide && overlay_.HasInk()) overlay_.ClearInk();
        break;
      case VK_RETURN:
      case VK_UP:
      case VK_DOWN:
        maybeNextSlide();
        [[fallthrough]];
      case 'B':
      case 'W':
        screenChanges();
        break;
    }
  }
}

// -------------------------------------------------------------------------- tray menu
void App::ShowMenu() {
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING | MF_GRAYED, ID_STATUS, StatusLine().c_str());
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  auto effectMenu = [&](UINT base, Effect current) {
    HMENU sub = CreatePopupMenu();
    const Effect list[] = {Effect::Spotlight, Effect::Squarelight, Effect::Magnifier,
                           Effect::Laser, Effect::Draw, Effect::None};
    for (Effect e : list)
      AppendMenuW(sub, MF_STRING | (e == current ? MF_CHECKED : 0), base + UINT(e), EffectName(e));
    return sub;
  };
  const bool one = r_[SPOTLIGHT_1].p.Connected(), two = r_[SPOTLIGHT_2].p.Connected() || !one;
  const std::wstring p1 = one && two ? L"Spotlight 1: " : L"", p2 = one && two ? L"Spotlight 2: " : L"";
  if (two) {
    AppendMenuW(m, MF_POPUP, UINT_PTR(effectMenu(ID_SOFT_BASE, s_.keys[SPOTLIGHT_2].light)),
                (p2 + Tr(L"Hold lightly", L"Leicht halten")).c_str());
    AppendMenuW(m, MF_POPUP, UINT_PTR(effectMenu(ID_HARD_BASE, s_.keys[SPOTLIGHT_2].second)),
                (p2 + Tr(L"Press hard", L"Fest drücken")).c_str());
  }
  if (one)
    AppendMenuW(m, MF_POPUP, UINT_PTR(effectMenu(ID_SOFT1_BASE, s_.keys[SPOTLIGHT_1].light)),
                (p1 + Tr(L"Hold", L"Halten")).c_str());
  if (s_.laserKnown)
    AppendMenuW(m, MF_STRING | (s_.physicalLaser ? MF_CHECKED : 0), ID_REAL_LASER,
                Tr(L"Real laser", L"Echter Laser"));
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING | (overlay_.HasInk() ? 0 : MF_GRAYED), ID_CLEAR_INK,
              Tr(L"Clear drawing", L"Zeichnung löschen"));
  AppendMenuW(m, MF_STRING, ID_TIMER,
              talk_.Running() ? (Tr(L"Stop the timer (", L"Timer stoppen (") + TimerLine() + L")").c_str()
                              : Tr(L"Start the timer", L"Timer starten"));
  AppendMenuW(m, MF_STRING | (breathStart_ >= 0 ? MF_CHECKED : 0), ID_BREATHE,
              Tr(L"Breathing exercise", L"Durchatmen"));
  AppendMenuW(m, MF_STRING | (s_.paused ? MF_CHECKED : 0), ID_PAUSE,
              Tr(L"Pause effects", L"Effekte pausieren"));
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING | MF_DEFAULT, ID_SETTINGS, Tr(L"Settings…", L"Einstellungen …"));
  AppendMenuW(m, MF_STRING, ID_DIAGNOSTICS, Tr(L"Diagnostics…", L"Diagnose …"));
  AppendMenuW(m, MF_STRING | (AutostartEnabled() ? MF_CHECKED : 0), ID_AUTOSTART,
              Tr(L"Start with Windows", L"Mit Windows starten"));
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, ID_QUIT, Tr(L"Quit Freelight", L"Freelight beenden"));
  POINT pt;
  GetCursorPos(&pt);
  SetForegroundWindow(hwnd_);
  const UINT cmd = UINT(TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                         pt.x, pt.y, hwnd_, nullptr));
  DestroyMenu(m);
  PostMessageW(hwnd_, WM_NULL, 0, 0);
  if (cmd) OnCommand(cmd);
}

void App::OnCommand(UINT id) {
  const struct {
    UINT base;
    Effect* field;
  } menus[] = {{ID_SOFT_BASE, &s_.keys[SPOTLIGHT_2].light},
               {ID_HARD_BASE, &s_.keys[SPOTLIGHT_2].second},
               {ID_SOFT1_BASE, &s_.keys[SPOTLIGHT_1].light}};
  for (auto& e : menus)
    if (id >= e.base && id < e.base + UINT(Effect::Count)) {
      *e.field = Effect(id - e.base);
      PrefsChanged();
      return;
    }
  switch (id) {
    case ID_REAL_LASER:
      if (s_.laserKnown) {
        s_.physicalLaser = !s_.physicalLaser;
        PrefsChanged();
      }
      break;
    case ID_CLEAR_INK:
      overlay_.ClearInk();
      break;
    case ID_TIMER:
      ToggleTimer();
      break;
    case ID_BREATHE:
      ToggleBreath();
      break;
    case ID_PAUSE:
      s_.paused = !s_.paused;
      latched_ = Effect::None;
      PrefsChanged();
      break;
    case ID_SETTINGS:
      ShowSettingsWindow(inst_, this);
      break;
    case ID_DIAGNOSTICS:
      OpenDiagnostics();
      break;
    case ID_AUTOSTART:
      SetAutostart(!AutostartEnabled());
      RefreshSettingsWindow();
      break;
    case ID_QUIT:
      DestroyWindow(hwnd_);
      break;
  }
}

// -------------------------------------------------------------------------- messages
LRESULT App::Handle(UINT msg, WPARAM w, LPARAM l) {
  if (msg == wmTaskbarCreated_ && wmTaskbarCreated_) {
    AddTrayIcon();
    return 0;
  }
  switch (msg) {
    case WM_APP_TRAY:
      switch (LOWORD(l)) {
        case WM_CONTEXTMENU:
        case WM_RBUTTONUP:
          ShowMenu();
          break;
        case NIN_SELECT:
        case NIN_KEYSELECT:
        case WM_LBUTTONUP:
          ShowSettingsWindow(inst_, this);
          break;
      }
      return 0;

    case WM_APP_PRESENTER: {
      Remote& r = r_[Clamp(int(w >> 8), 0, MODEL_COUNT - 1)];
      switch (w & 0xFF) {
        case PE_BUTTONS:
          OnButtons(r, l);
          break;
        case PE_DISCONNECTED:
          r.buttons = 0;
          r.repeat = KeyAction::Default;
          r.presses.Drop();
          EndMove(r);
          frozen_ = Effect::None;  // nothing might be left to end it with
          r.motionUntil = r.holdHardUntil = 0;
          r.motionBurst = 0;
          [[fallthrough]];
        case PE_CONNECTED:
          UpdateEffect();
          UpdateTray();
          CheckBattery(r);
          break;
        case PE_MOVE:
          OnMove(r, GET_X_LPARAM(l), GET_Y_LPARAM(l));
          break;
        default:
          UpdateTray();
          CheckBattery(r);
          break;
      }
      return 0;
    }

    case WM_INPUT:
      OnRawInput(reinterpret_cast<HRAWINPUT>(l));
      return DefWindowProcW(hwnd_, msg, w, l);

    case WM_INPUT_DEVICE_CHANGE:
      rawKinds_.erase(reinterpret_cast<HANDLE>(l));
      return 0;

    case WM_TIMER:
      switch (w) {
        case TIMER_HOLD:
          KillTimer(hwnd_, TIMER_HOLD);
          UpdateEffect();
          break;
        case TIMER_NAV:
          KillTimer(hwnd_, TIMER_NAV);
          for (Remote& r : r_) {
            r.presses.Tick(NowMs());
            if (r.presses.Waiting()) SetTimer(hwnd_, TIMER_NAV, 20, nullptr);
          }
          break;
        case TIMER_LENS:
          KillTimer(hwnd_, TIMER_LENS);
          if (shown_ == Effect::Magnifier) overlay_.RefreshLens();
          ArmLens();
          break;
        case TIMER_TALK:
          OnTalkTick();
          break;
        case TIMER_BREATH:
          OnBreathTick();
          break;
        case TIMER_MOVE:
          KillTimer(hwnd_, TIMER_MOVE);
          for (Remote& r : r_)
            if (r.dragging) {  // moving on starts a new drag, should the hold still last
              SendMouse(MOUSEEVENTF_LEFTUP);
              r.dragging = false;
              r.moveX = r.moveY = 0;
            }
          break;
        case TIMER_CLOCK:
          OnClock();
          break;
        case TIMER_FLASH:
          if (NowMs() >= flashUntil_) KillTimer(hwnd_, TIMER_FLASH);
          UpdateTimerWindow();
          break;
        case TIMER_SCREEN:
          UpdateTimerWindow();
          break;
        case TIMER_BUZZ_END:
          KillTimer(hwnd_, TIMER_BUZZ_END);
          for (Remote& r : r_) r.p.Configure(PresenterConfig(r.model));
          break;
        case TIMER_FEEL:
          KillTimer(hwnd_, TIMER_FEEL);
          feltStrength_ = s_.hapticStrength;
          if (breathStart_ < 0) Buzz(1, kWaveSharp, &r_[SPOTLIGHT_1]);
          break;
        case TIMER_NAV_LIT:
          KillTimer(hwnd_, TIMER_NAV_LIT);
          RepaintSettingsWindow();
          break;
        case TIMER_REPEAT: {
          bool more = false;
          for (Remote& r : r_)
            if (r.repeat != KeyAction::Default && (r.buttons & (BTN_BACK_HOLD | BTN_NEXT_HOLD)) &&
                !s_.paused && ++r.repeats < 150) {  // the end of a lost connection
              // Volume about six times a second, slides half as fast and after a short pause.
              const bool volume = r.repeat == KeyAction::VolumeUp || r.repeat == KeyAction::VolumeDown;
              if (volume || (r.repeats > 2 && r.repeats % 2)) Do(r, r.repeat, G_COUNT);
              more = true;
            }
          if (!more) KillTimer(hwnd_, TIMER_REPEAT);
          break;
        }
        case TIMER_DEMO:
          KillTimer(hwnd_, TIMER_DEMO);
          if (latched_ == demo_) Latch(demo_);
          break;
        case TIMER_MOTION:
          if (NowMs() >= r_[0].motionUntil && NowMs() >= r_[1].motionUntil) KillTimer(hwnd_, TIMER_MOTION);
          RepaintSettingsWindow();  // the live test shows the light press let go
          UpdateEffect();
          break;
        case TIMER_OTHER_APPS: {
          const wchar_t* running = OtherRemoteApp();
          if (running != otherApp_) {
            otherApp_ = running;
            Log("app: other programs for the remote: %s", running ? Narrow(running).c_str() : "none");
            UpdateTray();
            if (running && !otherAppWarned_) WarnOtherApp();
            if (!running)
              for (Remote& r : r_) r.p.Reconfigure();
          }
          break;
        }
        case TIMER_RESCAN:
          KillTimer(hwnd_, TIMER_RESCAN);
          for (Remote& r : r_) r.p.Rescan();
          break;
        case TIMER_SAVE:
          KillTimer(hwnd_, TIMER_SAVE);
          s_.Save();
          break;
        case TIMER_DIAG:
          if (!diagProcess_ || WaitForSingleObject(diagProcess_, 0) == WAIT_OBJECT_0) {
            KillTimer(hwnd_, TIMER_DIAG);
            if (diagProcess_) CloseHandle(diagProcess_);
            diagProcess_ = nullptr;
            for (Remote& r : r_)
              if (r.p.Paused()) r.p.Pause(false);
            s_.Load();
            ApplySettings();
          }
          break;
      }
      return 0;

    case WM_APP_PAUSE_DEVICE: {
      // The diagnostics tool wants the remote. wParam = its process id.
      for (Remote& r : r_) r.p.Pause(true, false);  // both at once, then wait
      for (Remote& r : r_) r.p.WaitPaused();
      if (!diagProcess_ && w) {
        diagProcess_ = OpenProcess(SYNCHRONIZE, FALSE, DWORD(w));
        SetTimer(hwnd_, TIMER_DIAG, 1000, nullptr);
      }
      UpdateTray();
      return 1;
    }
    case WM_APP_RESUME_DEVICE:
      for (Remote& r : r_) r.p.Pause(false);
      UpdateTray();
      return 1;
    case WM_APP_RELOAD_SETTINGS:
      s_.Load();
      ApplySettings();
      return 1;
    case WM_APP_SHOW_SETTINGS:
      ShowSettingsWindow(inst_, this);
      return 0;
    case WM_APP_QUIT:
      DestroyWindow(hwnd_);
      return 0;

    case WM_DEVICECHANGE:
      if (w == DBT_DEVICEARRIVAL || w == DBT_DEVICEREMOVECOMPLETE)
        SetTimer(hwnd_, TIMER_RESCAN, 700, nullptr);
      return TRUE;

    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
      overlay_.DisplayChanged();
      timerWindow_.Hide();  // its screen may have moved, or belong to the audience now
      UpdateTimerWindow();
      return 0;

    case WM_POWERBROADCAST:
      if (w == PBT_APMRESUMEAUTOMATIC) SetTimer(hwnd_, TIMER_RESCAN, 1500, nullptr);
      return TRUE;

    case WM_SETTINGCHANGE:
      RefreshSettingsWindow();
      return 0;

    case WM_ENDSESSION:
      if (w) {
        syscursor::Restore();
        s_.Save();
      }
      return 0;

    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd_, msg, w, l);
}

int QuitRunningInstance() {
  HWND h = FindWindowW(APP_MAIN_CLASS, nullptr);
  if (!h) return 0;
  DWORD pid = 0;
  GetWindowThreadProcessId(h, &pid);
  HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
  PostMessageW(h, WM_APP_QUIT, 0, 0);
  if (p) {
    WaitForSingleObject(p, 5000);
    CloseHandle(p);
  }
  return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
  const std::wstring cmd = cmdLine ? cmdLine : L"";
  auto has = [&](const wchar_t* flag) { return cmd.find(flag) != std::wstring::npos; };

  if (!has(L"--quit")) AdoptLimelightSettings();
  if (has(L"--diagnostics")) return RunDiagnostics();
  if (has(L"--quit")) return QuitRunningInstance();

  LogInit();
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\FreelightSingleInstance");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    if (HWND h = FindWindowW(APP_MAIN_CLASS, nullptr))
      if (!has(L"--background")) {
        AllowSetForegroundWindow(ASFW_ANY);
        PostMessageW(h, WM_APP_SHOW_SETTINGS, 0, 0);
      }
    return 0;
  }

  Log("Freelight %s starting", Narrow(APP_VERSION).c_str());
  SetUnhandledExceptionFilter(CrashFilter);
  syscursor::RepairAfterCrash();
  pointerspeed::RepairAfterCrash();
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  Gdiplus::GdiplusStartupInput gsi;
  ULONG_PTR gdipToken = 0;
  Gdiplus::GdiplusStartup(&gdipToken, &gsi, nullptr);

  App app;
  g_app = &app;
  Effect demo = Effect::None;
  const size_t dpos = cmd.find(L"--demo=");
  if (dpos != std::wstring::npos) {
    std::wstring v = cmd.substr(dpos + 7);
    v = v.substr(0, v.find(L' '));
    demo = EffectFromKey(Narrow(v), Effect::None);
  }
  const int rc = app.Run(inst, has(L"--background"), demo);
  g_app = nullptr;

  Gdiplus::GdiplusShutdown(gdipToken);
  CoUninitialize();
  if (mutex) CloseHandle(mutex);
  Log("Freelight exiting");
  return rc;
}
