// SPDX-License-Identifier: MIT
// Freelight for macOS: an app without a Dock icon, only a small item in the menu bar and the settings
// window (settings_mac.*).
// It passes on what the remotes and the other devices do to the engine (src/engine.*), looks
// after the permissions, and gives the remotes back however it ends. What of it can be tested without
// a screen is in session_mac.mm.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <fcntl.h>
#include <libproc.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <utility>

#include "../src/presenter.h"
#include "cursor_mac.h"
#include "guard_mac.h"
#include "input_mac.h"
#include "login_mac.h"
#include "menu_mac.h"
#include "session_mac.h"
#include "settings_mac.h"

namespace {

NSString* Text(const std::wstring& t) { return [NSString stringWithUTF8String:Narrow(t).c_str()] ?: @""; }

// Another program that talks to the remote and would fight with us, or null.
const wchar_t* RunningRemoteApp() {
  const int room = proc_listallpids(nullptr, 0);
  if (room <= 0) return nullptr;
  std::vector<pid_t> pids(size_t(room) + 32);
  const int n = proc_listallpids(pids.data(), int(pids.size() * sizeof(pid_t)));
  for (int i = 0; i < n && i < int(pids.size()); ++i) {
    char name[2 * MAXCOMLEN + 1] = {};
    if (proc_name(pids[size_t(i)], name, sizeof name) > 0)
      if (const wchar_t* found = OtherRemoteApp(name)) return found;
  }
  return nullptr;
}

// What macOS allows. Each of these takes some milliseconds, enough to lose a frame of the circle.
struct Permissions {
  bool input = false, answered = false, send = false, screen = false;
  static Permissions Look() {
    return {MacInput::Allowed(), MacInput::Answered(), MacPlatform::MaySend(), bool(CGPreflightScreenCaptureAccess())};
  }
};

// macOS forgets the permissions of an app that is not signed by a known developer with every new
// build, so "asked already" is only true for this very build.
NSString* ThisBuild() {
  struct stat st {};
  stat(NSBundle.mainBundle.executablePath.fileSystemRepresentation, &st);
  return [NSString stringWithFormat:@"%@ %lld", Text(APP_VERSION), (long long)st.st_mtimespec.tv_sec];
}

// Another copy that was started tells the one that runs already to show its settings.
NSString* const kShowSettings = @"io.github.naturian.freelight.settings";

bool Argument(NSString* a) { return [NSProcessInfo.processInfo.arguments containsObject:a]; }

struct Remotes {  // there before the engine is, and longer
  Presenter p_[MODEL_COUNT] = {Presenter(SPOTLIGHT_2), Presenter(SPOTLIGHT_1)};
};

}  // namespace

class App;
@interface FLDelegate : NSObject <NSApplicationDelegate, NSMenuDelegate>
@property(nonatomic) App* app;
@end

class App : Remotes, public MacSession, public MacUiHost {
 public:
  App() : MacSession(p_[SPOTLIGHT_2], p_[SPOTLIGHT_1]) {}
  void Start(FLDelegate* delegate, bool background, Effect demo);
  void Stop();

  // MacUiHost
  Settings& Prefs() override { return s_; }
  void PrefsChanged() override { engine_.PrefsChanged(); }
  std::wstring StatusLine() override { return engine_.StatusLine(); }
  int StatusLevel() override { return engine_.StatusLevel(); }
  void TryEffect(Effect e) override {
    if (e != Effect::None) engine_.Latch(e);
  }
  void Preview(Effect e) override { engine_.Preview(e); }
  bool HasActionButton(Model m) override { return engine_.HasActionButton(m); }
  bool HasPointerSpeed() override { return engine_.HasPointerSpeed(); }
  bool HasPressure(Model m) override { return engine_.HasPressure(m); }
  LPARAM RemoteButtons(Model m) override { return engine_.RemoteButtons(m); }
  LPARAM RemoteSeen(Model m) override { return engine_.RemoteSeen(m); }
  bool RemoteConnected(Model m) override { return engine_.RemoteConnected(m); }
  std::wstring TimerLine() override { return engine_.TimerLine(); }
  bool TimerRunning() override { return engine_.TimerRunning(); }
  void ToggleTimer() override { engine_.ToggleTimer(); }
  double BreathMs() override { return engine_.BreathMs(); }
  void ToggleBreath() override { engine_.ToggleBreath(); }
  void ResetSettings() override { engine_.ResetToDefaults(); }
  bool Autostart() override { return LoginEnabled(); }
  void SetAutostartPref(bool on) override {
    if (!SetLogin(on)) Log("app: could not change starting at login");
  }
  std::wstring AutostartNote() override { return LoginNote(); }
  bool Allowed(MacPermission p) override;
  void OpenPermission(MacPermission p) override;
  bool MagnifierMissing() override { return magnifierMissing_; }
  bool NeedsRestart() override { return input_.NeedsRestart(); }
  void Restart() override;
  bool CanHidePointer() override { return maccursor::Works(); }
  void OpenLogFolder() override;
  std::wstring Message() override { return NowMs() - noticeAt_ < 10 * 60000 ? notice_ : L""; }
  bool HasInk() override { return MacSession::HasInk(); }
  void ClearInk() override { MacSession::ClearInk(); }  // for the engine as well
  void TogglePause() override { MacSession::TogglePause(); }
  void Quit() override { [NSApp terminate:nil]; }

  // Platform, as far as it is about the app
  void StatusChanged() override {
    UpdateItem();
    RefreshSettingsWindow();
  }
  void LiveChanged() override { RepaintSettingsWindow(); }
  bool SeesMotion(Model m) override {
    if (m == SPOTLIGHT_1) return input_.Hears(Source::Spotlight1);
    return input_.Hears(Source::Spotlight2) || input_.Hears(Source::SharedReceiver);
  }

 private:
  void ForgetButtons() override {
    for (Presenter& p : p_) p.LetGo(~LPARAM(0));
  }
  void StopRemotes() override {
    for (Presenter& p : p_) p.Stop();
  }
  void UpdateItem();
  void Watch();
  void LookAtPermissions();
  void CheckPermissions();
  void LogPermissions();
  void AskForScreen();
  void CheckOtherApp(bool first);

  MacInput input_;
  PermissionFlow flow_;
  NSStatusItem* item_ = nil;
  id activity_ = nil;
  const wchar_t* otherApp_ = nullptr;
  bool otherAppWarned_ = false;
  Permissions may_;  // as last seen
  bool looking_ = false, askedScreen_ = false;
};

void App::Start(FLDelegate* delegate, bool background, Effect demo) {
  // An app without a window is put to sleep by macOS (App Nap), and its timers with it.
  activity_ = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                           reason:@"Follows the Spotlight remote"];
  Begin();

  if (!overlay_.Start()) Log("app: the overlay did not start");
  overlay_.SetLook(s_);
  input_.Start([this](Source from, const PointerReport& p) { engine_.OnPointer(from, p); },
               [this](Source from, uint16_t vk, bool down) { engine_.OnKey(from, vk, down); });
  may_ = Permissions::Look();
  LogPermissions();
  for (Model m : {SPOTLIGHT_2, SPOTLIGHT_1}) {
    p_[m].Configure(engine_.PresenterConfig(m));
    p_[m].Start([this](WPARAM w, LPARAM l) {  // from its own threads
      dispatch_async(dispatch_get_main_queue(), ^{
        if (running_) engine_.OnRemoteEvent(w, l);
      });
    });
  }

  item_ = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
  item_.menu = [[NSMenu alloc] init];
  item_.menu.autoenablesItems = NO;
  item_.menu.delegate = delegate;
  UpdateItem();
  engine_.ApplySettings();  // also starts what depends on the time: alarm, clock

  RefreshLogin();

  // As on Windows: not when it was started at login. And never by itself over a show.
  const bool firstRun = !s_.welcomed;
  if ((firstRun || !background) && !PresentationRunning()) ShowSettingsWindow(this);
  if (firstRun) {
    s_.welcomed = true;
    SaveSettings(s_);
    Notify(Tr(L"Freelight is running", L"Freelight läuft"),
           may_.input && may_.send
               ? Tr(L"Hold the highlight button for the spotlight, press it hard (Spotlight 1: press twice, then hold) "
                    L"for the second one. Settings live in the menu bar icon.",
                    L"Highlight-Taste halten für den ersten Effekt, fest drücken (Spotlight 1: doppelt drücken, dann "
                    L"halten) für den zweiten. Die Einstellungen findest du über das Symbol oben in der Menüleiste.")
               : Tr(L"macOS now asks for two permissions. Without them the spotlight cannot follow the remote.",
                    L"macOS fragt jetzt nach zwei Erlaubnissen. Ohne sie kann der Lichtkreis der Fernbedienung nicht folgen."));
  }
  Watch();
  CheckPermissions();
  CheckOtherApp(true);
  Every(2, ^(NSTimer*) {
    LookAtPermissions();
    LookAtSettings();
  });
  Every(30, ^(NSTimer*) { CheckOtherApp(false); });

  if (demo != Effect::None) {  // developer aid: --demo=<effect> shows it for 5 seconds
    engine_.Latch(demo);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * int64_t(NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
      if (running_ && engine_.Latched() == demo) engine_.Latch(demo);
    });
  }
}

void App::Stop() {
  if (!running_) return;
  CloseSettingsWindow();  // a slider may still show its preview
  input_.Stop();
  End();
  if (activity_) [NSProcessInfo.processInfo endActivity:activity_];
}

// Sleep, and screens that come or go.
void App::Watch() {
  NSNotificationCenter* ws = NSWorkspace.sharedWorkspace.notificationCenter;
  [ws addObserverForName:NSWorkspaceWillSleepNotification object:nil queue:nil usingBlock:^(NSNotification*) {
    FallAsleep();
  }];
  [ws addObserverForName:NSWorkspaceDidWakeNotification object:nil queue:nil usingBlock:^(NSNotification*) {
    FallAsleep();  // what still came in on the way
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1500 * int64_t(NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{
      if (!running_) return;
      Log("app: awake again, looking for the remotes");
      input_.Check();
      for (Presenter& p : p_) p.Rescan(), p.Reconfigure();  // whichever applies
    });
  }];
  [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationDidChangeScreenParametersNotification
                                                  object:nil
                                                   queue:nil
                                              usingBlock:^(NSNotification*) {
                                                if (!running_) return;
                                                overlay_.DisplayChanged();
                                                HideClock();  // its screen may be gone, or belong to the audience now
                                                engine_.RefreshClock();
                                              }];
}

// -------------------------------------------------------------------------- permissions
// Input Monitoring first: without it the light press is not seen at all. Then Accessibility, for
// the keys and clicks we send. Both start to work here as soon as macOS lets them. Screen Recording is
// only for the magnifier, so it is only asked for once somebody wanted to see that.
void App::LogPermissions() {
  Log("app: Input Monitoring %s, Accessibility %s, Screen Recording %s", may_.input ? "allowed" : "missing",
      may_.send ? "allowed" : "missing", may_.screen ? "allowed" : "not allowed");
}

void App::LookAtPermissions() {
  if (looking_) return;
  looking_ = true;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
    const Permissions now = Permissions::Look();
    dispatch_async(dispatch_get_main_queue(), ^{
      looking_ = false;
      if (!running_) return;
      const Permissions before = std::exchange(may_, now);
      if (now.input != before.input || now.send != before.send || now.screen != before.screen) {
        LogPermissions();
        input_.Check();
        engine_.ApplySettings();  // which buttons are ours depends on it; also shows it
        if (now.input && !before.input)  // over Bluetooth a remote cannot be opened without it
          for (Presenter& p : p_) p.Rescan();
      }
      CheckPermissions();
    });
  });
}

void App::CheckPermissions() {
  input_.Check();
  NSUserDefaults* store = NSUserDefaults.standardUserDefaults;
  NSString* const key = @"AskedForAccessibility";
  const bool before = [[store stringForKey:key] isEqual:ThisBuild()];
  const bool screen = magnifierMissing_ && !may_.screen && !askedScreen_;
  switch (flow_.Step(may_.input, may_.answered, may_.send || before, screen, NowMs(),
                     [this] { return PresentationRunning(); })) {
    case PermissionFlow::InputMonitoring:
      Log("app: asking for Input Monitoring");
      // Not here: nobody promises that it returns before the user has answered.
      dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        IOHIDRequestAccess(kIOHIDRequestTypeListenEvent);
      });
      break;
    case PermissionFlow::Accessibility: {
      Log("app: asking for Accessibility");
      [store setObject:ThisBuild() forKey:key];
      NSDictionary* ask = @{(__bridge NSString*)kAXTrustedCheckOptionPrompt : @YES};
      AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)ask);
      break;
    }
    case PermissionFlow::ScreenRecording: AskForScreen(); break;
    case PermissionFlow::Nothing: break;
  }
}

// If the user has refused it before, macOS asks no more, and this does nothing.
void App::AskForScreen() {
  askedScreen_ = true;
  Log("app: asking for Screen Recording");
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{  // see Input Monitoring
    CGRequestScreenCaptureAccess();
  });
}

bool App::Allowed(MacPermission p) {
  return p == MacPermission::InputMonitoring ? may_.input : p == MacPermission::Accessibility ? may_.send : may_.screen;
}

void App::OpenPermission(MacPermission p) {
  // Until an app has asked, it is not in the list of System Settings at all.
  if (p == MacPermission::ScreenRecording && !Allowed(p) && !PresentationRunning()) AskForScreen();
  NSString* page = p == MacPermission::InputMonitoring ? @"Privacy_ListenEvent"
                   : p == MacPermission::Accessibility ? @"Privacy_Accessibility"
                                                       : @"Privacy_ScreenCapture";
  NSString* url = [@"x-apple.systempreferences:com.apple.preference.security?" stringByAppendingString:page];
  [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:url]];
}

void App::CheckOtherApp(bool first) {
  if (!running_) return;
  const wchar_t* running = RunningRemoteApp();
  if (!first && running == otherApp_) return;
  otherApp_ = running;
  engine_.SetOtherApp(running);
  Log("app: other programs for the remote: %s", running ? Narrow(running).c_str() : "none");
  StatusChanged();
  if (running && !otherAppWarned_) {
    otherAppWarned_ = true;
    Notify((std::wstring(running) + Tr(L" is running", L" läuft")).c_str(),
           Tr(L"It also controls the remote and will fight with Freelight. Quit or uninstall it.",
              L"Es steuert den Spotlight ebenfalls und stört Freelight. Beende oder deinstalliere es."));
  }
  if (!running && !first)
    for (Presenter& p : p_) p.Reconfigure();
}

// -------------------------------------------------------------------------- menu bar
void App::UpdateItem() {
  if (!item_) return;
  const bool missing = !may_.input || !may_.send || (WantsMagnifier(this) && !may_.screen);
  NSImage* icon = [NSImage imageWithSystemSymbolName:missing ? @"exclamationmark.triangle" : @"flashlight.on.fill"
                            accessibilityDescription:@"Freelight"];
  [icon setTemplate:YES];
  item_.button.image = icon;
  if (!icon) item_.button.title = @"F";
  item_.button.toolTip = Text(L"Freelight – " + (TimerRunning() ? TimerLine() + L" · " : L"") + StatusLine());
}

// -------------------------------------------------------------------------- what the user asks for
void App::OpenLogFolder() {
  NSString* file = Text(AppDataDir(false) + L"/freelight.log");
  [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ [NSURL fileURLWithPath:file] ]];
}

// A small helper waits until we are gone: there is only one Freelight at a time. macOS may take a
// moment longer to notice, and until then it refuses to start us.
void App::Restart() {
  NSString* const helper = @"while kill -0 \"$0\" 2>/dev/null; do sleep 0.2; done; "
                           @"for i in 1 2 3 4 5 6; do sleep 0.3; /usr/bin/open \"$1\" && exit; done";
  NSTask* t = [[NSTask alloc] init];
  t.executableURL = [NSURL fileURLWithPath:@"/bin/sh"];
  t.arguments = @[ @"-c", helper, [NSString stringWithFormat:@"%d", getpid()], NSBundle.mainBundle.bundlePath ];
  if ([t launchAndReturnError:nil]) [NSApp terminate:nil];
}

@implementation FLDelegate {
  NSMutableArray* signals_;
}

- (void)applicationDidFinishLaunching:(NSNotification*)n {
  // However we are told to go, it is the same way out: the remotes must get their buttons back.
  signals_ = [NSMutableArray array];
  for (const int s : {SIGTERM, SIGINT, SIGHUP}) {
    signal(s, SIG_IGN);
    dispatch_source_t src = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, uintptr_t(s), 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(src, ^{
      [NSApp terminate:nil];
    });
    dispatch_activate(src);
    [signals_ addObject:src];
  }
  // Whether it starts at login is decided by its own switch, not by what ran when the Mac was shut down.
  [NSApp disableRelaunchOnLogin];
  [NSDistributedNotificationCenter.defaultCenter addObserver:self
                                                    selector:@selector(showSettings:)
                                                        name:kShowSettings
                                                      object:nil
                                          suspensionBehavior:NSNotificationSuspensionBehaviorDeliverImmediately];
  Effect demo = Effect::None;
  for (NSString* a in NSProcessInfo.processInfo.arguments)
    if ([a hasPrefix:@"--demo="]) demo = EffectFromKey([a substringFromIndex:7].UTF8String, Effect::None);
  self.app->Start(self, Argument(@"--background"), demo);
}

- (void)showSettings:(NSNotification*)n {
  ShowSettingsWindow(self.app);
}

- (void)applicationWillTerminate:(NSNotification*)n {
  self.app->Stop();
  Log("Freelight exiting");
}

// Started once more by the user.
- (BOOL)applicationShouldHandleReopen:(NSApplication*)a hasVisibleWindows:(BOOL)visible {
  ShowSettingsWindow(self.app);
  return NO;
}

- (void)menuNeedsUpdate:(NSMenu*)menu {
  FillMenu(menu, self.app);
}

@end

int main() {
  @autoreleasepool {
    LogInit();
    // Held until the process ends, in whatever way.
    const std::string file = Narrow(AppDataDir(true)) + "/freelight.lock";
    const int lock = open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) != 0) {
      Log("Freelight is running already");
      if (!Argument(@"--background"))
        [NSDistributedNotificationCenter.defaultCenter postNotificationName:kShowSettings object:nil userInfo:nil
                                                         deliverImmediately:YES];
      return 0;
    }
    Log("Freelight %s starting (macOS %s)", Narrow(APP_VERSION).c_str(),
        NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String);
    NSApplication* a = NSApplication.sharedApplication;
    a.activationPolicy = NSApplicationActivationPolicyAccessory;
    static App app;
    static FLDelegate* delegate = [[FLDelegate alloc] init];  // NSApplication does not hold on to it
    delegate.app = &app;
    a.delegate = delegate;
    guard::Start(8);
    [a run];
  }
  return 0;
}
