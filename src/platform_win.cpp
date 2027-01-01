// SPDX-License-Identifier: MIT
#include "platform_win.h"

#include <set>

#include "cursor.h"

namespace {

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

}  // namespace

int WinPlatform::LocalMinutes() const {
  SYSTEMTIME t;
  GetLocalTime(&t);
  return t.wHour * 60 + t.wMinute;
}

// -------------------------------------------------------------------------- input
// Presses a key with CHORD_* modifiers.
void WinPlatform::SendChord(uint16_t chord) {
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

void WinPlatform::MouseClick() {
  INPUT in[2] = {};
  in[0].type = in[1].type = INPUT_MOUSE;
  in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
  in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
  SendInput(2, in, sizeof(INPUT));
}

void WinPlatform::MouseButton(bool down) { SendMouse(down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP); }
void WinPlatform::MouseMove(int dx, int dy) { SendMouse(MOUSEEVENTF_MOVE, dx, dy); }
void WinPlatform::MouseWheel(int steps) { SendMouse(MOUSEEVENTF_WHEEL, 0, 0, DWORD(steps * WHEEL_DELTA)); }

// -------------------------------------------------------------------------- presentation, pointer
// A slide show or anything else that fills a screen (PDF, Google Slides, ...). With two screens
// PowerPoint keeps the presenter view in front, so look for the show itself, too.
bool WinPlatform::PresentationRunning() {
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

bool WinPlatform::ShowOpen() { return SlideShow() != nullptr; }

bool WinPlatform::ShowInFront() {
  wchar_t cls[32] = {};
  GetClassNameW(GetForegroundWindow(), cls, 32);
  return wcscmp(cls, L"screenClass") == 0;
}

// Would dragging pan here? A PowerPoint show takes the end of a drag for a click and turns the
// slide, except while it is zoomed in: then the pointer is a hand of its own. (The system's
// hand means a link, and that should not be clicked either.)
bool WinPlatform::CanPan() {
  // What counts is the window under the pointer: with two screens the presenter view is in front.
  POINT at{};
  GetCursorPos(&at);
  const HWND show = SlideShow();
  if (!show || GetAncestor(WindowFromPoint(at), GA_ROOT) != show) return true;
  CURSORINFO c{sizeof c};
  return GetCursorInfo(&c) && (c.flags & CURSOR_SHOWING) && c.hCursor && c.hCursor != LoadCursorW(nullptr, IDC_ARROW) &&
         c.hCursor != LoadCursorW(nullptr, IDC_HAND);
}

void WinPlatform::Recenter() {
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

// An effect that starts where the pointer is, but that is in the presenter view: the audience would not see it.
void WinPlatform::IntoShow() {
  POINT p;
  if (GetCursorPos(&p) && overlay_.View().IntoShow(p)) SetCursorPos(p.x, p.y);
}

// Windows forgets this whenever another window comes to the front, so it is done again as long as it is wanted.
void WinPlatform::KeepInShow(bool on) {
  if (on && !boxed_) {
    boxed_ = true;
    box_ = RECT{};
    const HWND show = GetSystemMetrics(SM_CMONITORS) > 1 ? SlideShow() : nullptr;
    MONITORINFO mi{sizeof mi};
    if (!show || !GetMonitorInfoW(MonitorFromWindow(show, MONITOR_DEFAULTTONEAREST), &mi)) return;
    box_ = mi.rcMonitor;
    POINT p;
    if (GetCursorPos(&p) && !PtInRect(&box_, p)) Recenter();
  }
  const bool any = !IsRectEmpty(&box_);
  if (on && any) {
    RECT is;
    if (!GetClipCursor(&is) || !EqualRect(&is, &box_)) ClipCursor(&box_);
  } else if (!on) {
    boxed_ = false;
    if (any) ClipCursor(nullptr);
    box_ = RECT{};
  }
}

void WinPlatform::HideCursor(bool hide) { hide ? syscursor::Hide() : syscursor::Restore(); }
void WinPlatform::HoldPointerSpeed(int level) { pointerspeed::Hold(level); }
void WinPlatform::ReleasePointerSpeed() { pointerspeed::Release(); }

// -------------------------------------------------------------------------- screen
bool WinPlatform::AnimationsOn() {
  BOOL animations = TRUE;
  SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
  return animations != FALSE;
}

static_assert(int(ClockLook::Flash) == TimerWindow::Flash && int(ClockLook::Over) == TimerWindow::Over &&
              int(ClockLook::Soon) == TimerWindow::Soon, "");

// Only with a second screen, and never on one the audience sees. PowerPoint tells which that
// is. Otherwise the show is where a program fills the screen, and the clock is only shown on
// the main screen; if both are full, it is not clear who sees what, so there is none.
void WinPlatform::ShowClock(const ClockView& v) {
  timerWindow_.Place(v.x, v.y);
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
  if (show && mine != show) timerWindow_.Show(mine, v.text, TimerWindow::Look(v.look), v.big);
  else timerWindow_.Hide();
}
