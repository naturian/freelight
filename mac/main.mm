// SPDX-License-Identifier: MIT
// Freelight for macOS: an app without a window or a Dock icon, only a small item in the menu bar.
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

#include "../src/presenter.h"
#include "input_mac.h"
#include "session_mac.h"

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

// macOS forgets the permissions of an app that is not signed by a known developer with every new
// build, so "asked already" is only true for this very build.
NSString* ThisBuild() {
  struct stat st {};
  stat(NSBundle.mainBundle.executablePath.fileSystemRepresentation, &st);
  return [NSString stringWithFormat:@"%@ %lld", Text(APP_VERSION), (long long)st.st_mtimespec.tv_sec];
}

struct Remotes {  // there before the engine is, and longer
  Presenter p_[MODEL_COUNT] = {Presenter(SPOTLIGHT_2), Presenter(SPOTLIGHT_1)};
};

}  // namespace

class App;
@interface FLDelegate : NSObject <NSApplicationDelegate, NSMenuDelegate>
@property(nonatomic) App* app;
@end

class App : Remotes, public MacSession {
 public:
  App() : MacSession(p_[SPOTLIGHT_2], p_[SPOTLIGHT_1]) {}
  void Start(FLDelegate* delegate, Effect demo);
  void Stop();
  void FillMenu(NSMenu* m);
  void SayHello() { Notify(L"Freelight", StatusLine().c_str()); }

  // Platform, as far as it is about the app
  void StatusChanged() override { UpdateItem(); }
  void LiveChanged() override {}  // no settings window yet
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
  std::wstring StatusLine() { return engine_.StatusLine(); }
  void UpdateItem();
  void Watch();
  void CheckPermissions();
  void CheckOtherApp(bool first);

  MacInput input_;
  PermissionFlow flow_;
  FLDelegate* delegate_ = nil;
  NSStatusItem* item_ = nil;
  id activity_ = nil;
  const wchar_t* otherApp_ = nullptr;
  bool otherAppWarned_ = false;
  int mayInput_ = -1, maySend_ = -1;  // -1 = not looked yet
};

void App::Start(FLDelegate* delegate, Effect demo) {
  delegate_ = delegate;
  // An app without a window is put to sleep by macOS (App Nap), and its timers with it.
  activity_ = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                           reason:@"Follows the Spotlight remote"];
  Begin();

  if (!overlay_.Start()) Log("app: the overlay did not start");
  overlay_.SetLook(s_);
  input_.Start([this](Source from, const PointerReport& p) { engine_.OnPointer(from, p); },
               [this](Source from, uint16_t vk, bool down) { engine_.OnKey(from, vk, down); });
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

  if (!s_.welcomed) {
    s_.welcomed = true;
    SaveSettings(s_);
    Notify(Tr(L"Freelight is running", L"Freelight läuft"),
           MacInput::Allowed() && MaySend()
               ? Tr(L"Hold the highlight button for the spotlight.", L"Highlight-Taste halten für den Spotlight.")
               : Tr(L"macOS now asks for two permissions. Without them the spotlight cannot follow the remote.",
                    L"macOS fragt jetzt nach zwei Erlaubnissen. Ohne sie kann der Lichtkreis der Fernbedienung nicht folgen."));
  }
  Watch();
  CheckPermissions();
  CheckOtherApp(true);
  Every(2, ^(NSTimer*) {
    CheckPermissions();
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
                                                engine_.RefreshClock();
                                              }];
}

// -------------------------------------------------------------------------- permissions
// Input Monitoring first: without it the light press is not seen at all. Then Accessibility, for
// the keys and clicks we send. Both start to work here as soon as macOS lets them.
void App::CheckPermissions() {
  if (!running_) return;
  const bool input = MacInput::Allowed(), send = MaySend();
  input_.Check();
  if (input != (mayInput_ == 1) || send != (maySend_ == 1) || mayInput_ < 0) {
    Log("app: Input Monitoring %s, Accessibility %s", input ? "allowed" : "missing", send ? "allowed" : "missing");
    const bool look = input && mayInput_ == 0;
    mayInput_ = input;
    maySend_ = send;
    UpdateItem();
    engine_.ApplySettings();  // which buttons are ours depends on it
    if (look)  // over Bluetooth a remote cannot be opened without it
      for (Presenter& p : p_) p.Rescan();
  }
  NSUserDefaults* store = NSUserDefaults.standardUserDefaults;
  NSString* const key = @"AskedForAccessibility";
  const bool before = [[store stringForKey:key] isEqual:ThisBuild()];
  switch (flow_.Step(input, MacInput::Answered(), send || before, NowMs(), [this] { return PresentationRunning(); })) {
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
    case PermissionFlow::Nothing: break;
  }
}

void App::CheckOtherApp(bool first) {
  if (!running_) return;
  const wchar_t* running = RunningRemoteApp();
  if (!first && running == otherApp_) return;
  otherApp_ = running;
  engine_.SetOtherApp(running);
  Log("app: other programs for the remote: %s", running ? Narrow(running).c_str() : "none");
  UpdateItem();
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
  const bool missing = !MacInput::Allowed() || !MaySend();
  NSImage* icon = [NSImage imageWithSystemSymbolName:missing ? @"exclamationmark.triangle" : @"flashlight.on.fill"
                            accessibilityDescription:@"Freelight"];
  [icon setTemplate:YES];
  item_.button.image = icon;
  if (!icon) item_.button.title = @"F";
  item_.button.toolTip = Text(L"Freelight – " + StatusLine());
}

void App::FillMenu(NSMenu* m) {
  [m removeAllItems];
  auto add = [&](const std::wstring& text, SEL action) {
    NSMenuItem* i = [m addItemWithTitle:Text(text) action:action keyEquivalent:@""];
    i.target = action ? delegate_ : nil;
    i.enabled = action != nil;
    return i;
  };
  add(StatusLine(), nil);
  if (NowMs() - noticeAt_ < 10 * 60000) add(notice_, nil);
  const bool input = MacInput::Allowed(), send = MaySend(), again = input_.NeedsRestart();
  if (!input || !send || again) {
    [m addItem:NSMenuItem.separatorItem];
    if (!input) {
      add(Tr(L"Missing: Input Monitoring (sees the remote)", L"Fehlt: Eingabeüberwachung (sieht den Spotlight)"), nil);
      add(Tr(L"Allow Input Monitoring…", L"Eingabeüberwachung erlauben …"), @selector(openInput:));
    }
    if (!send) {
      add(Tr(L"Missing: Accessibility (presses keys and clicks)", L"Fehlt: Bedienungshilfen (drückt Tasten und klickt)"), nil);
      add(Tr(L"Allow Accessibility…", L"Bedienungshilfen erlauben …"), @selector(openAccess:));
    }
    // macOS tells some programs only after a new start that they were allowed something.
    add(again ? Tr(L"Allowed, but Freelight has to be started again", L"Erlaubt, aber Freelight muss neu gestartet werden")
              : Tr(L"Already allowed? Then start Freelight again", L"Schon erlaubt? Dann Freelight neu starten"), nil);
    add(Tr(L"Start Freelight again", L"Freelight neu starten"), @selector(restart:));
    // The switch may belong to an older build, see ThisBuild.
    if (!again)
      add(Tr(L"Switched on, but still missing? Remove Freelight there with “–”, then add it with “+”",
             L"Eingeschaltet und fehlt trotzdem? Freelight dort mit „–“ entfernen, dann mit „+“ neu hinzufügen"), nil);
  }
  [m addItem:NSMenuItem.separatorItem];
  add(Tr(L"Pause effects", L"Effekte pausieren"), @selector(pause:)).state =
      s_.paused ? NSControlStateValueOn : NSControlStateValueOff;
  [m addItem:NSMenuItem.separatorItem];
  add(Tr(L"Quit Freelight", L"Freelight beenden"), @selector(quit:));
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
  Effect demo = Effect::None;
  for (NSString* a in NSProcessInfo.processInfo.arguments)
    if ([a hasPrefix:@"--demo="]) demo = EffectFromKey([a substringFromIndex:7].UTF8String, Effect::None);
  self.app->Start(self, demo);
}

- (void)applicationWillTerminate:(NSNotification*)n {
  self.app->Stop();
  Log("Freelight exiting");
}

// Started once more by the user: show that we are there.
- (BOOL)applicationShouldHandleReopen:(NSApplication*)a hasVisibleWindows:(BOOL)visible {
  self.app->SayHello();
  return NO;
}

- (void)menuNeedsUpdate:(NSMenu*)menu {
  self.app->FillMenu(menu);
}

- (void)openPage:(NSString*)page {
  NSString* url = [@"x-apple.systempreferences:com.apple.preference.security?" stringByAppendingString:page];
  [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:url]];
}
- (void)openInput:(id)sender {
  [self openPage:@"Privacy_ListenEvent"];
}
- (void)openAccess:(id)sender {
  [self openPage:@"Privacy_Accessibility"];
}
- (void)pause:(id)sender {
  self.app->TogglePause();
}
- (void)quit:(id)sender {
  [NSApp terminate:nil];
}
- (void)restart:(id)sender {
  // A small helper waits until we are gone: there is only one Freelight at a time. macOS may take a
  // moment longer to notice, and until then it refuses to start us.
  NSString* const helper = @"while kill -0 \"$0\" 2>/dev/null; do sleep 0.2; done; "
                           @"for i in 1 2 3 4 5 6; do sleep 0.3; /usr/bin/open \"$1\" && exit; done";
  NSTask* t = [[NSTask alloc] init];
  t.executableURL = [NSURL fileURLWithPath:@"/bin/sh"];
  t.arguments = @[ @"-c", helper, [NSString stringWithFormat:@"%d", getpid()], NSBundle.mainBundle.bundlePath ];
  if ([t launchAndReturnError:nil]) [NSApp terminate:nil];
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
    [a run];
  }
  return 0;
}
