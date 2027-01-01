// SPDX-License-Identifier: MIT
// Freelight: tray app that turns the Logitech Spotlight 2 highlight button into
// smooth on-screen effects, without Logi Options+.
#include "common.h"
#include "breathwin.h"

#include <commctrl.h>
#include <dbt.h>
#include <tlhelp32.h>

#include <map>

#include "cursor.h"
#include "engine.h"
#include "options.h"
#include "platform_win.h"
#include "presenter.h"
#include "settings.h"
#include "startup_win.h"
#include "ui.h"

namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>

#include "../res/resource.h"

namespace {

// Timers of the hidden window besides those of the engine (TimerId in platform.h).
enum : UINT_PTR {
  TIMER_OTHER_APPS = 3,
  TIMER_RESCAN = 4,
  TIMER_DEMO = 8,
};

enum : UINT {
  ID_STATUS = 100,
  ID_SOFT_BASE = 200,  // + Effect
  ID_HARD_BASE = 300,  // + Effect
  ID_SOFT1_BASE = 500,  // the same for the Spotlight 1
  ID_CLEAR_INK = 400,
  ID_TIMER,
  ID_BREATHE,
  ID_PAUSE,
  ID_SETTINGS,
  ID_AUTOSTART,
  ID_QUIT,
};

const GUID kHidGuid = {0x4D1E55B2, 0xF16F, 0x11CF, {0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30}};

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

class App : public UiHost, public WinPlatform {
 public:
  int Run(HINSTANCE inst, bool background, Effect demo = Effect::None);

  // UiHost
  Settings& Prefs() override { return s_; }
  void PrefsChanged() override { engine_.PrefsChanged(); }
  std::wstring StatusLine() override { return engine_.StatusLine(); }
  int StatusLevel() override { return engine_.StatusLevel(); }
  void TryEffect(Effect e) override;
  void Preview(Effect e) override { engine_.Preview(e); }
  bool HasActionButton(Model m) override { return engine_.HasActionButton(m); }
  bool HasPointerSpeed() override { return engine_.HasPointerSpeed(); }
  bool HasPressure(Model m) override { return engine_.HasPressure(m); }
  LPARAM RemoteButtons(Model m) override { return engine_.RemoteButtons(m); }
  bool RemoteConnected(Model m) override { return engine_.RemoteConnected(m); }
  std::wstring TimerLine() override { return engine_.TimerLine(); }
  bool TimerRunning() override { return engine_.TimerRunning(); }
  void ToggleTimer() override { engine_.ToggleTimer(); }
  double BreathMs() override { return engine_.BreathMs(); }
  void ToggleBreath() override { engine_.ToggleBreath(); }
  void ResetSettings(HWND owner) override;
  void SaveSettingsFile(HWND owner) override;
  void LoadSettingsFile(HWND owner) override;
  bool Autostart() override { return Packaged() ? StartupTaskEnabled() : AutostartEnabled(); }
  void SetAutostartPref(bool on) override;

  // Platform, as far as it is about this window
  void StatusChanged() override { UpdateTray(); }
  void LiveChanged() override {
    RepaintSettingsWindow();
    if (breathBegins_(engine_.BreathMs()) && !PresentationRunning()) breathWindow_.Open();  // never over the slides
  }
  void Pressed(const demo::What& w) override { SettingsWindowPressed(w); }
  void Notify(const wchar_t* title, const wchar_t* text) override { Balloon(title, text); }

  static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM w, LPARAM l);

 private:
  LRESULT Handle(UINT msg, WPARAM w, LPARAM l);
  void AddTrayIcon();
  void UpdateTray();
  void Balloon(const wchar_t* title, const wchar_t* text);
  void WarnOtherApp();
  void ShowMenu();
  void OnCommand(UINT id);
  void OnRawInput(HRAWINPUT h);
  Source Classify(HANDLE dev);

  HINSTANCE inst_ = nullptr;
  NOTIFYICONDATAW nid_{};
  UINT wmTaskbarCreated_ = 0;
  HICON trayIcon_ = nullptr, appIcon_ = nullptr;
  HDEVNOTIFY devNotify_ = nullptr;
  Presenter p_[MODEL_COUNT] = {Presenter(SPOTLIGHT_2), Presenter(SPOTLIGHT_1)};
  Engine engine_{*this, p_[SPOTLIGHT_2], p_[SPOTLIGHT_1]};
  Settings& s_ = engine_.Prefs();
  BreathWindow breathWindow_;
  breath::Start breathBegins_;
  const wchar_t* otherApp_ = nullptr;
  bool otherAppWarned_ = false;
  Effect demo_ = Effect::None;
  std::map<HANDLE, Source> rawKinds_;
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
  ClipCursor(nullptr);
  pointerspeed::Release();
  return EXCEPTION_CONTINUE_SEARCH;
}

int App::Run(HINSTANCE inst, bool background, Effect demo) {
  inst_ = inst;
  s_.Load();
  engine_.Start();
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

  overlay_.Start();
  overlay_.SetParams(OverlayParams::From(s_));
  for (Model m : {SPOTLIGHT_2, SPOTLIGHT_1}) {
    p_[m].Configure(engine_.PresenterConfig(m));
    p_[m].Start(hwnd_);
  }
  breathWindow_.time = [this] { return engine_.BreathMs(); };
  breathWindow_.mayShow = [this] { return !PresentationRunning(); };
  breathWindow_.stop = [this] {
    if (engine_.BreathMs() >= 0) engine_.ToggleBreath();
  };
  timerWindow_.moved = [this](int x, int y) {
    s_.clockX = x;
    s_.clockY = y;
    engine_.SaveSoon();
  };
  AddTrayIcon();
  engine_.ApplySettings();  // also starts what depends on the time: alarm, clock

  otherApp_ = OtherRemoteApp();
  engine_.SetOtherApp(otherApp_);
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
    engine_.Latch(demo);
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
  engine_.Shutdown();
  timerWindow_.Hide();
  breathWindow_.Close();
  syscursor::Restore();
  pointerspeed::Release();
  for (Presenter& p : p_) p.Stop();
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
  std::wstring tip = L"Freelight — " + (TimerRunning() ? TimerLine() + L" · " : L"") + StatusLine();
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

void App::TryEffect(Effect e) {
  if (e == Effect::None) return;
  engine_.Latch(e);
}

void App::SetAutostartPref(bool on) {
  if (!Packaged()) return SetAutostart(on);
  // Switched off in Windows, it can only be switched on there: show the place.
  if (!SetStartupTask(on)) ShellExecuteW(hwnd_, L"open", L"ms-settings:startupapps", nullptr, nullptr, SW_SHOWNORMAL);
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
  engine_.ResetToDefaults();
}

// The dialog of Windows for choosing a file. Empty: cancelled. Messages go on, so the remote keeps working.
static std::wstring ChooseFile(HWND owner, bool save) {
  std::wstring file;
  IFileDialog* d = nullptr;
  if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                              save ? IID_IFileSaveDialog : IID_IFileOpenDialog, reinterpret_cast<void**>(&d))))
    return file;
  const COMDLG_FILTERSPEC kinds[] = {{FileKind(), L"*.ini"}, {Tr(L"All files", L"Alle Dateien"), L"*.*"}};
  d->SetFileTypes(2, kinds);
  d->SetDefaultExtension(L"ini");
  d->SetTitle(save ? FileSaveTitle() : FileLoadTitle());
  if (save) d->SetFileName(FileProposal());
  FILEOPENDIALOGOPTIONS o = 0;
  d->GetOptions(&o);
  d->SetOptions(o | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
  IShellItem* item = nullptr;
  if (SUCCEEDED(d->Show(owner)) && SUCCEEDED(d->GetResult(&item))) {
    PWSTR path = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
      file = path;
      CoTaskMemFree(path);
    }
    item->Release();
  }
  d->Release();
  return file;
}

static void Say(HWND owner, const FileMessage& m) {
  TaskDialog(IsWindow(owner) ? owner : nullptr, nullptr, APP_NAME, m.title, m.text, TDCBF_OK_BUTTON,
             m.good ? TD_INFORMATION_ICON : TD_WARNING_ICON, nullptr);
}

void App::SaveSettingsFile(HWND owner) {
  const std::wstring file = ChooseFile(owner, true);
  if (!file.empty() && !s_.Export(file)) Say(owner, FileNotSaved());
}

void App::LoadSettingsFile(HWND owner) {
  const std::wstring file = ChooseFile(owner, false);
  if (file.empty()) return;
  Settings s = s_;
  const bool ok = s.Import(file);
  if (ok) engine_.Replace(s);
  Say(owner, ok ? FileLoaded() : FileNotLoaded());
}

Source App::Classify(HANDLE dev) {
  auto it = rawKinds_.find(dev);
  if (it != rawKinds_.end()) return it->second;
  Source kind = Source::Other;
  UINT len = 0;
  GetRawInputDeviceInfoW(dev, RIDI_DEVICENAME, nullptr, &len);
  if (len) {
    std::wstring name(len + 1, L'\0');
    if (GetRawInputDeviceInfoW(dev, RIDI_DEVICENAME, name.data(), &len) != UINT(-1)) {
      for (auto& c : name) c = wchar_t(towlower(c));
      auto has = [&](const wchar_t* part) { return name.find(part) != std::wstring::npos; };
      if (has(L"pid&b506") || has(L"pid_b506")) kind = Source::Spotlight2;
      else if (has(L"vid_046d&pid_c548")) kind = Source::SharedReceiver;
      else if (has(L"pid&b503") || has(L"pid_b503") || has(L"vid_046d&pid_c53e")) kind = Source::Spotlight1;
    }
  }
  rawKinds_[dev] = kind;
  return kind;
}

void App::OnRawInput(HRAWINPUT h) {
  alignas(8) BYTE buf[512];
  UINT size = sizeof buf;
  if (GetRawInputData(h, RID_INPUT, buf, &size, sizeof(RAWINPUTHEADER)) == UINT(-1)) return;
  const RAWINPUT* ri = reinterpret_cast<const RAWINPUT*>(buf);
  const Source from = ri->header.hDevice ? Classify(ri->header.hDevice) : Source::Other;
  if (ri->header.dwType == RIM_TYPEMOUSE) {
    const RAWMOUSE& m = ri->data.mouse;
    PointerReport p;
    p.dx = int(m.lLastX);
    p.dy = int(m.lLastY);
    p.leftDown = (m.usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN) != 0;
    p.leftUp = (m.usButtonFlags & RI_MOUSE_LEFT_BUTTON_UP) != 0;
    p.wheel = (m.usButtonFlags & RI_MOUSE_WHEEL) != 0;
    p.noButtonFlags = m.usButtonFlags == 0;
    engine_.OnPointer(from, p);
  } else if (ri->header.dwType == RIM_TYPEKEYBOARD) {
    const RAWKEYBOARD& kb = ri->data.keyboard;
    engine_.OnKey(from, kb.VKey, kb.Message == WM_KEYDOWN || kb.Message == WM_SYSKEYDOWN);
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
  const bool one = p_[SPOTLIGHT_1].Connected(), two = p_[SPOTLIGHT_2].Connected() || !one;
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
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING | (overlay_.HasInk() ? 0 : MF_GRAYED), ID_CLEAR_INK,
              Tr(L"Clear drawing", L"Zeichnung löschen"));
  AppendMenuW(m, MF_STRING, ID_TIMER,
              TimerRunning() ? (Tr(L"Stop the timer (", L"Timer stoppen (") + TimerLine() + L")").c_str()
                             : Tr(L"Start the timer", L"Timer starten"));
  AppendMenuW(m, MF_STRING | (BreathMs() >= 0 ? MF_CHECKED : 0), ID_BREATHE,
              Tr(L"Breathing exercise", L"Durchatmen"));
  AppendMenuW(m, MF_STRING | (s_.paused ? MF_CHECKED : 0), ID_PAUSE,
              Tr(L"Pause effects", L"Effekte pausieren"));
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING | MF_DEFAULT, ID_SETTINGS, Tr(L"Settings…", L"Einstellungen …"));
  AppendMenuW(m, MF_STRING | (Autostart() ? MF_CHECKED : 0), ID_AUTOSTART,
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
      engine_.TogglePause();
      break;
    case ID_SETTINGS:
      ShowSettingsWindow(inst_, this);
      break;
    case ID_AUTOSTART:
      SetAutostartPref(!Autostart());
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

    case WM_APP_PRESENTER:
      engine_.OnRemoteEvent(w, l);
      return 0;

    case WM_INPUT:
      OnRawInput(reinterpret_cast<HRAWINPUT>(l));
      return DefWindowProcW(hwnd_, msg, w, l);

    case WM_INPUT_DEVICE_CHANGE:
      rawKinds_.erase(reinterpret_cast<HANDLE>(l));
      return 0;

    case WM_TIMER:
      switch (w) {
        case TIMER_DEMO:
          KillTimer(hwnd_, TIMER_DEMO);
          if (engine_.Latched() == demo_) engine_.Latch(demo_);
          break;
        case TIMER_OTHER_APPS: {
          const wchar_t* running = OtherRemoteApp();
          if (running != otherApp_) {
            otherApp_ = running;
            engine_.SetOtherApp(running);
            Log("app: other programs for the remote: %s", running ? Narrow(running).c_str() : "none");
            UpdateTray();
            if (running && !otherAppWarned_) WarnOtherApp();
            if (!running)
              for (Presenter& p : p_) p.Reconfigure();
          }
          break;
        }
        case TIMER_RESCAN:
          KillTimer(hwnd_, TIMER_RESCAN);
          for (Presenter& p : p_) p.Rescan();
          break;
        default:
          engine_.OnTimer(TimerId(w));
          break;
      }
      return 0;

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
      engine_.RefreshClock();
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
  if (has(L"--quit")) return QuitRunningInstance();

  RemoveOldLog();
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
