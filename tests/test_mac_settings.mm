// SPDX-License-Identifier: MIT
// The settings window and the menu of the macOS app, without putting either on the screen: uses every
// control and looks at what arrives in settings.ini. Works in a home folder of its own.
//   test_mac_settings [folder]     also writes pictures of all pages there
#import <AppKit/AppKit.h>
#import <objc/runtime.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <map>
#include <set>

#include "../mac/keys_mac.h"
#include "../mac/layout_mac.h"
#include "../mac/login_mac.h"
#include "../mac/menu_mac.h"
#include "../mac/settings_chord.h"
#import "../mac/settings_views.h"
#include "../mac/settings_window.h"
#include "../src/options.h"

static int g_bad = 0;
#define CHECK(...) \
  do { \
    if (!(__VA_ARGS__)) printf("FAILED line %d: %s\n", __LINE__, #__VA_ARGS__), ++g_bad; \
  } while (0)

struct FakeHost : MacUiHost {
  Settings s;
  LPARAM now = 0;
  bool there[MODEL_COUNT] = {true, true};
  bool speed = true, pressure = true, pointer = true, again = false, ink = false, timer = false, start = false, wanted = false;
  bool allowed[3] = {true, true, true};
  double breath = -1;
  bool keys = true;
  int escapes = 0, changes = 0, resets = 0, restarts = 0, quits = 0, cleared = 0, opened = -1;
  std::wstring message, note;
  Effect tried = Effect::None, shown = Effect::None;
  Settings& Prefs() override { return s; }
  void PrefsChanged() override {
    ++changes;
    RefreshSettingsWindow();  // like the real app
  }
  std::wstring StatusLine() override {
    if (there[0] && there[1])
      return Tr(L"Spotlight 2 (battery 85%) · Spotlight 1 (battery 40%, charging)", L"Spotlight 2 (Akku 85 %) · Spotlight 1 (Akku 40 %, lädt)");
    if (there[0]) return Tr(L"Spotlight 2 · Bluetooth · battery 85%", L"Spotlight 2 · Bluetooth · Akku 85 %");
    if (there[1]) return Tr(L"Spotlight 1 · USB receiver · battery 40%", L"Spotlight 1 · USB-Empfänger · Akku 40 %");
    return Tr(L"Looking for your Spotlight… press a button on it", L"Suche deinen Spotlight … drück eine Taste daran");
  }
  int StatusLevel() override { return !there[0] && !there[1] ? 0 : s.paused ? 2 : 1; }
  void TryEffect(Effect e) override { tried = e; }
  void Escape() override { ++escapes, tried = Effect::None; }
  bool HearsKeys() override { return keys; }
  void Preview(Effect e) override { shown = e; }
  bool HasActionButton(Model m) override { return there[0] && m == SPOTLIGHT_2; }
  bool HasPointerSpeed() override { return there[0] && speed; }
  bool HasPressure(Model m) override { return there[0] && m == SPOTLIGHT_2 && pressure; }
  LPARAM RemoteButtons(Model) override { return now; }
  bool RemoteConnected(Model m) override { return there[m]; }
  std::wstring TimerLine() override { return timer ? Tr(L"12:34 left", L"Noch 12:34") : Tr(L"Not running", L"Läuft gerade nicht"); }
  bool TimerRunning() override { return timer; }
  void ToggleTimer() override { timer = !timer; }
  double BreathMs() override { return breath; }
  void ToggleBreath() override { breath = breath < 0 ? 6200 : -1; }
  void ResetSettings() override {
    ++resets;
    s = Settings();
  }
  void ReplaceSettings(const Settings& n) override {
    ++replaced;
    s = n;
  }
  int replaced = 0;
  bool Autostart() override { return start; }
  void SetAutostartPref(bool on) override { start = on; }
  std::wstring AutostartNote() override { return note; }
  bool Allowed(MacPermission p) override { return allowed[int(p)]; }
  void OpenPermission(MacPermission p) override { opened = int(p); }
  bool MagnifierMissing() override { return wanted; }
  bool NeedsRestart() override { return again; }
  void Restart() override { ++restarts; }
  bool CanHidePointer() override { return pointer; }
  std::wstring Message() override { return message; }
  bool HasInk() override { return ink; }
  void ClearInk() override { ++cleared; }
  void TogglePause() override { s.paused = !s.paused; }
  void Quit() override { ++quits; }
};

static FakeHost host;
static NSWindow* win;

static void Spin() { @autoreleasepool { [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.001]]; } }

static void Walk(NSView* v, const std::function<void(NSView*)>& f) {
  f(v);
  for (NSView* s in v.subviews) Walk(s, f);
}
static NSView* Page() {
  NSView* p = nil;
  Walk(win.contentView, [&](NSView* v) {
    if ([v isKindOfClass:NSScrollView.class] && !p) p = ((NSScrollView*)v).documentView;
  });
  return p;
}
static NSView* Get(const char* id) {
  NSView* found = nil;
  Walk(win.contentView, [&](NSView* v) {
    if ([v.identifier isEqual:@(id)]) found = v;
  });
  return found;
}
static bool Has(const wchar_t* text) {
  bool found = false;
  Walk(win.contentView, [&](NSView* v) {
    if ([v isKindOfClass:NSTextField.class] && [((NSTextField*)v).stringValue containsString:Ns(text)]) found = true;
  });
  return found;
}
// Uses a control the way the mouse does: gives it the value, then sends its action.
#define Use(...) UseAt(__LINE__, __VA_ARGS__)
static void UseAt(int line, NSView* v, int value = 0) {
  NSControl* c = (NSControl*)v;
  if (!v || !c.enabled) {
    printf("FAILED line %d: the control %s\n", line, v ? "cannot be used" : "is missing");
    ++g_bad;
    return;
  }
  if ([v isKindOfClass:NSSlider.class]) ((NSSlider*)v).doubleValue = value;
  else if ([v isKindOfClass:NSSegmentedControl.class]) ((NSSegmentedControl*)v).selectedSegment = value;
  else if ([v isKindOfClass:NSPopUpButton.class]) [(NSPopUpButton*)v selectItemWithTag:value];
  else if ([v isKindOfClass:NSSwitch.class]) ((NSSwitch*)v).state = value;
  else if ([v isKindOfClass:NSButton.class]) ((NSButton*)v).state = !((NSButton*)v).state;
  [NSApp sendAction:c.action to:c.target from:c];
  Spin();
}
static void Pane(int p) {
  NSToolbarItem* i = win.toolbar.items[NSUInteger(p)];
  [NSApp sendAction:i.action to:i.target from:i];
  Spin();
}
static NSEvent* Key(uint16_t code, NSString* chars, NSEventModifierFlags flags = 0, bool repeat = false, NSEventType type = NSEventTypeKeyDown) {
  return [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:flags timestamp:0 windowNumber:0 context:nil characters:chars
       charactersIgnoringModifiers:chars isARepeat:repeat keyCode:code];
}
static void Type(NSEvent* e) {
  if (e.type != NSEventTypeKeyDown || !(e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) || ![win performKeyEquivalent:e]) [win sendEvent:e];
  Spin();
}

// settings.ini as "Section/Key" -> value.
static std::map<std::string, std::string> Ini() {
  host.s.Save();
  std::map<std::string, std::string> out;
  std::string sec;
  NSString* all = [NSString stringWithContentsOfFile:Ns(Settings::Path()) encoding:NSUTF8StringEncoding error:nil];
  for (NSString* raw in [all componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet]) {
    const std::string l = raw.UTF8String;
    const size_t eq = l.find('=');
    if (l.size() > 2 && l.front() == '[' && l.back() == ']') sec = l.substr(1, l.size() - 2);
    else if (eq != std::string::npos) out[sec + "/" + l.substr(0, eq)] = l.substr(eq + 1);
  }
  return out;
}

// Every control of every page: all of its values, one after the other. Notes which keys of settings.ini
// it changes, and whether the app was told.
static void AllControls() {
  std::map<std::string, std::set<std::string>> by;  // ini key -> controls
  host = FakeHost();
  host.s.alarmAt = 600;
  const std::map<std::string, std::string> all = Ini();
  CHECK(all.size() > 75);
  auto page = [&] {
    std::vector<std::string> ids;
    Walk(Page(), [&](NSView* v) {
      if (v.identifier.length && [v isKindOfClass:NSControl.class]) ids.push_back(v.identifier.UTF8String);
    });
    for (const std::string& id : ids) {
      if (id == "key" || id == "model" || id.rfind("fx.", 0) == 0 || id.rfind("permission", 0) == 0 || id == "savefile" || id == "loadfile") continue;  // where we are, not a setting
      std::vector<int> values = {0};
      NSView* v = Get(id.c_str());
      CHECK(v && v.accessibilityLabel.length);
      if (!v) continue;
      if ([v isKindOfClass:NSSlider.class]) {
        NSSlider* c = (NSSlider*)v;
        values = {int(c.minValue), int(c.maxValue), int(c.minValue + c.maxValue) / 2};
      } else if ([v isKindOfClass:NSSegmentedControl.class]) {
        values.clear();
        for (int i = 0; i < int(((NSSegmentedControl*)v).segmentCount); ++i) values.push_back(i);
      } else if ([v isKindOfClass:NSPopUpButton.class]) {
        values.clear();
        for (NSMenuItem* i in ((NSPopUpButton*)v).itemArray)
          if (!i.separatorItem && i.tag != int(KeyAction::Custom)) values.push_back(int(i.tag));
        CHECK(values.size() > 20);
      } else if ([v isKindOfClass:NSSwitch.class]) {
        values = {!((NSSwitch*)v).state, ((NSSwitch*)v).state != 0};
      }
      for (const int value : values) @autoreleasepool {
        const Settings kept = host.s;
        const auto before = Ini();
        host.changes = 0;
        NSView* c = Get(id.c_str());
        Use(c, value);
        const auto after = Ini();
        for (const auto& e : after)
          if (before.at(e.first) != e.second) {
            by[e.first].insert(id);
            CHECK(host.changes == 1);
          }
        // What was chosen is what the control shows afterwards, and what Sanitize leaves alone.
        Settings clean = host.s;
        clean.Sanitize();
        const Settings raw = host.s;
        host.s = clean;
        CHECK(Ini() == after);
        host.s = raw;
        if ([c isKindOfClass:NSSlider.class]) CHECK(((NSSlider*)Get(id.c_str())).intValue == value);
        if ([c isKindOfClass:NSPopUpButton.class]) CHECK(int(((NSPopUpButton*)Get(id.c_str())).selectedTag) == value);
        if (id == "reseteffect" || id.rfind("act.", 0) == 0) host.s = kept, RefreshSettingsWindow();
      }
    }
  };
  for (Model m : {SPOTLIGHT_2, SPOTLIGHT_1}) {
    Pane(PANE_BUTTONS);
    Use(Get("model"), m == SPOTLIGHT_1 ? 0 : 1);
    by["Behaviour/SettingsRemote"].insert("model");
    for (int k = 0; k < (m == SPOTLIGHT_1 ? 2 : 3); ++k) {
      Use(Get("key"), k);
      page();
    }
    RefreshSettingsWindow();
  }
  Pane(PANE_EFFECTS);
  for (Effect e : EffectChoices(false)) {
    Use(Get((std::string("fx.") + EffectKey(e)).c_str()));
    page();
    if (HasRatio(host.s, e)) page();  // angular now: its slider has come
  }
  for (int p : {PANE_POINTER, PANE_TALK, PANE_GENERAL, PANE_HELP}) {
    const auto before = Ini();
    Pane(p);
    CHECK(host.s.pane == p && win.title.length);
    if (Ini() != before) by["Behaviour/SettingsTab"].insert("toolbar");
    page();
  }
  // The keys of settings.ini that no control changes, and why.
  std::set<std::string> left;
  for (const auto& e : all)
    if (!by.count(e.first)) left.insert(e.first);
  std::set<std::string> known = {
      "Buttons/HardPressCid", "Buttons/LightPressFromMotion",                           // not on Windows either
      "Behaviour/Welcomed", "Talk/ClockX", "Talk/ClockY",                               // the first start; dragging the clock
      "Spotlight1/HardPress", "Spotlight1/Action", "Spotlight1/ActionDouble"};          // it has no such buttons
  for (const auto& e : all)  // the own keys: only a key press sets them, see OwnKey
    if (e.first.size() > 3 && e.first.substr(e.first.size() - 3) == "Key") known.insert(e.first);
  CHECK(left == known);
  for (const auto& l : left)
    if (!known.count(l)) printf("  no control changes %s\n", l.c_str());
  for (const auto& k : known)
    if (!left.count(k)) printf("  not expected to change: %s\n", k.c_str());
  printf("%d keys in settings.ini, %d changed by controls, %d known to be left out\n", int(all.size()), int(by.size()), int(left.size()));
}

static void Buttons() {
  host = FakeHost();
  Pane(PANE_TALK);
  Use(Get("timer"));
  CHECK(host.timer && Has(L"Noch 12:34") && [((NSButton*)Get("timer")).title isEqual:@"Stoppen"]);
  Use(Get("breath"));
  CHECK(host.breath > 0 && Has(L"Einatmen"));
  host.breath = 14000;
  RepaintSettingsWindow();
  CHECK(Has(L"Ausatmen"));
  Use(Get("breath"));
  CHECK(host.breath < 0 && Has(L"Vor dem Vortrag zur Ruhe kommen"));
  Pane(PANE_EFFECTS);
  Use(Get("fx.laser"));
  Use(Get("try"));
  CHECK(host.tried == Effect::Laser);
  Pane(PANE_GENERAL);
  Use(Get("autostart"), 1);
  CHECK(host.start && ((NSSwitch*)Get("autostart")).state);
  host.note = L"Warum nicht";
  RefreshSettingsWindow();
  CHECK(Has(L"Warum nicht"));
  host.note = L"";
  Pane(PANE_HELP);
  CHECK(!Get("log"));
  CHECK(Has(L"Feierabend Software (naturian)") && Has(L"Limelight von raganapa, github.com/raganapa/limelight"));
  int links = 0;
  Walk(win.contentView, [&](NSView* v) {
    if (![v isKindOfClass:NSTextField.class]) return;
    NSAttributedString* s = ((NSTextField*)v).attributedStringValue;
    if (s.length == 0) return;
    NSURL* to = [s attribute:NSLinkAttributeName atIndex:s.length - 1 effectiveRange:nil];
    if (to) links += [s.string hasSuffix:[to.absoluteString substringFromIndex:8]] ? 1 : 100;
  });
  CHECK(links == 2);
  // The factory reset asks first, Return does not do it, Esc cancels.
  NSAlert* a = SettingsResetQuestion();
  CHECK(a.buttons.count == 2 && a.buttons[0].keyEquivalent.length == 0 && [a.buttons[1].keyEquivalent isEqual:@"\033"]);
  CHECK(!a.window.preventsApplicationTerminationWhenModal);  // else neither Quit nor a shutdown would work meanwhile
  CHECK([a.buttons[0].title isEqual:@"Zurücksetzen"] && [a.buttons[1].title isEqual:@"Abbrechen"]);
  SettingsResetAnswer(NSAlertSecondButtonReturn);
  CHECK(host.resets == 0);
  SettingsResetAnswer(NSAlertFirstButtonReturn);
  CHECK(host.resets == 1);
}

// To another computer and back. The panels are not opened: they would be on the screen.
static void SettingsFile() {
  host = FakeHost();
  Pane(PANE_GENERAL);
  CHECK(Get("savefile") && Get("loadfile"));
  CHECK([SettingsFilePanel(true).nameFieldStringValue hasPrefix:@"Freelight-Einstellungen"]);
  CHECK([SettingsFilePanel(false) isKindOfClass:NSOpenPanel.class]);
  NSURL* dir = [NSURL fileURLWithPath:NSTemporaryDirectory()];
  NSURL* file = [dir URLByAppendingPathComponent:@"Für Köln.ini"];
  host.s.spotRadius = 333;
  CHECK(!SettingsFileChosen(true, file));
  host.s = Settings();
  host.s.paused = true;
  host.s.pane = PANE_GENERAL;
  NSAlert* a = SettingsFileChosen(false, file);
  CHECK(a && [a.messageText isEqual:@"Einstellungen geladen"]);
  CHECK(host.replaced == 1 && host.s.spotRadius == 333 && host.s.paused && host.s.pane == PANE_GENERAL);
  [@"[Something]\nElse=1\n" writeToURL:file atomically:YES encoding:NSUTF8StringEncoding error:nil];
  a = SettingsFileChosen(false, file);
  CHECK(a.alertStyle == NSAlertStyleWarning && host.replaced == 1 && host.s.spotRadius == 333);
  CHECK(SettingsFileChosen(true, [NSURL fileURLWithPath:@"/nonexistent/x.ini"]));
  [NSFileManager.defaultManager removeItemAtURL:file error:nil];
}

static void Rows() {
  host = FakeHost();
  host.there[1] = false;  // only the Spotlight 2
  Pane(PANE_GENERAL);
  CHECK(!Get("strength") && Get("step"));
  Pane(PANE_BUTTONS);
  Use(Get("key"), 0);
  CHECK(!Get("model") && Get("light.spotlight") && Get("second.laser") && Get("pressure"));
  CHECK(((NSSegmentedControl*)Get("key")).segmentCount == 3);
  host.pressure = false;
  RefreshSettingsWindow();
  CHECK(!Get("pressure"));
  Use(Get("key"), 2);
  CHECK(Get("act.8") && Get("act.9") && Has(L"Echter Laser"));
  host.there[0] = false, host.there[1] = true;  // it goes, a Spotlight 1 comes
  RefreshSettingsWindow();
  CHECK(!Get("model") && !Get("second.laser") && !Get("pressure") && ((NSSegmentedControl*)Get("key")).segmentCount == 2);
  CHECK(((NSButton*)Get("light.spotlight")).state && Has(L"Wechselt, was Halten zeigt"));
  Pane(PANE_GENERAL);
  CHECK(Get("strength") && !Get("step") && !Has(L"Nur Spotlight 1"));
  Pane(PANE_POINTER);
  CHECK(!Get("speed") && Get("steady"));  // no way to set it
  host.there[1] = false;  // none
  RefreshSettingsWindow();
  CHECK(Get("speed") && !((NSControl*)Get("speed")).enabled && ((NSControl*)Get("steady")).enabled);
  const auto top = [](const char* id) { return NSMinY([Get(id) convertRect:Get(id).bounds toView:Page()]); };
  CHECK(top("speed") < top("steady") && top("steady") < top("movement.0") && Has(L"Beruhigt eine zittrige Hand"));
  Pane(PANE_BUTTONS);
  CHECK(Get("model") && !((NSControl*)Get("act.0")).enabled && ((NSControl*)Get("light.draw")).enabled);
  host.there[0] = host.there[1] = true;  // both: a list to choose from
  RefreshSettingsWindow();
  CHECK([((NSPopUpButton*)Get("model")).itemTitles isEqual:(@[@"Spotlight 1", @"Spotlight 2"])]);
  for (const int i : {1, 0, 1}) {
    Use(Get("model"), i);
    CHECK(((NSPopUpButton*)Get("model")).indexOfSelectedItem == i && host.s.model == (i ? SPOTLIGHT_2 : SPOTLIGHT_1) && !Get("second.laser") == !i);
  }
  FLPopUp* list = (FLPopUp*)Get("model");  // one goes while the list is open: the list stays until it is closed
  [list menuWillOpen:list.menu];
  host.there[1] = false;
  RefreshSettingsWindow();
  CHECK(Get("model") == list);
  [list menuDidClose:list.menu];
  // The page is made anew a little later, by way of the main queue: one short turn is not always enough on a busy Mac.
  for (const double until = NowMs() + 2000; Get("model") && NowMs() < until;) Spin();
  CHECK(!Get("model") && host.s.model == SPOTLIGHT_2);
  host.there[0] = false;
  RefreshSettingsWindow();
  host.pointer = false;
  Pane(PANE_POINTER);
  CHECK(!((NSControl*)Get("running.0")).enabled && Has(L"Dieses macOS lässt es nicht zu"));

  // Permissions: at once on every page, and always under General.
  host = FakeHost();
  Pane(PANE_BUTTONS);
  CHECK(!Get("permission.0") && !Get("restart"));
  host.allowed[0] = false;
  RefreshSettingsWindow();
  CHECK(Get("permission.0") && !Get("permission.1") && Get("restart") && Has(L"Freelight braucht noch deine Erlaubnis"));
  Use(Get("permission.0"));
  CHECK(host.opened == 0);
  Use(Get("restart"));
  CHECK(host.restarts == 1);
  Pane(PANE_GENERAL);
  CHECK(Get("permission.0") && Get("permission.1") && Get("permission.2"));
  Use(Get("permission.2"));
  CHECK(host.opened == 2);
  host = FakeHost();
  host.allowed[2] = false;  // only needed for the magnifier, which the Spotlight 1 has on a double press
  Pane(PANE_BUTTONS);
  CHECK(Get("permission.2"));
  host.there[1] = false;
  RefreshSettingsWindow();
  CHECK(!Get("permission.2"));
  host.s.keys[0].second = Effect::Magnifier;
  RefreshSettingsWindow();
  CHECK(Get("permission.2"));
  host.s.keys[0].second = Effect::Laser;
  Pane(PANE_EFFECTS);
  CHECK(!Get("permission.2"));
  Use(Get("fx.magnifier"));  // no button has it, but here it is wanted
  CHECK(Get("permission.2"));
  Use(Get("fx.spotlight"));
}

static bool Tip(const char* id, const wchar_t* text) { return [Get(id).toolTip ?: @"" isEqual:Ns(text)]; }
static void Tooltips() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  CHECK(Tip("light.spotlight", L"") && Tip("second.none", L"") && Tip("remote", RemoteTip()));
  CHECK(Tip("pressure", TipOf(&Settings::pressure)) && Tip("act.0", L""));
  Pane(PANE_EFFECTS);
  Use(Get("fx.laser"));
  CHECK(Tip("fx.laser", TipOf(Effect::Laser)));
  CHECK(Tip("color.FF2E2E", ColorName(0xFF2E2E)) && Tip("try", TryTip()) && Tip("reseteffect", ResetEffectTip()) && Tip("slider.0", L""));
  Use(Get("fx.draw"));
  CHECK(Tip("toggle", TipOf(&Settings::clearInkOnSlide)));
  Pane(PANE_POINTER);
  CHECK(Tip("speed", TipOf(&Settings::pointerSpeed)) && Tip("steady", TipOf(&Settings::steady)) && Tip("movement.0", L""));
  Pane(PANE_TALK);
  CHECK(Tip("timer.0", L"") && Tip("timer.1", TipOf(&Settings::remind1)) && Tip("timer", TimerTip(false)));
  Pane(PANE_GENERAL);
  CHECK(Tip("haptics", VibrateTip()) && Tip("savefile", FileSaveTip()) && Tip("loadfile", FileLoadTip()) && Tip("reset", FactoryTip()));
}

static void Dragging() {
  host = FakeHost();
  host.there[1] = false;
  Pane(PANE_EFFECTS);
  Use(Get("fx.laser"));
  CHECK(!Get("form"));
  Use(Get("fx.magnifier"));
  CHECK(!Get("ratio"));
  Use(Get("form"), 1);
  Spin();
  CHECK(host.s.lensForm == int(Form::Angular) && Get("ratio") && Has(L"2:1") && host.s.spotForm == int(Form::Round));
  Use(Get("reseteffect"));
  Spin();
  CHECK(host.s.lensForm == int(Form::Round) && !Get("ratio"));
  Use(Get("fx.spotlight"));
  FLSlider* s = (FLSlider*)Get("slider.0");
  s.held(YES);
  CHECK(host.shown == Effect::Spotlight);
  host.allowed[0] = false;  // something else changes meanwhile: the slider must stay
  Use(s, 333);
  CHECK(host.s.spotRadius == 333 && Get("slider.0") == s && Has(L"333 px") && !Get("permission.0"));
  s.held(NO);
  CHECK(host.shown == Effect::None);
  Spin();
  CHECK(Get("permission.0") && Get("slider.0") != s);
  // Should the end of the drag get lost, the preview ends by itself: no button of the mouse is down.
  if (!(NSEvent.pressedMouseButtons & 1)) {
    s = (FLSlider*)Get("slider.0");
    s.held(YES);
    CHECK(host.shown == Effect::Spotlight);
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.5]];
    CHECK(host.shown == Effect::None);
    s.held(NO);
  }
  // The arrow keys move it in the steps of the Windows app.
  s = (FLSlider*)Get("slider.0");
  [s keyDown:Key(0x7C, @"\uF703")];
  CHECK(host.s.spotRadius == 343);
  [s keyDown:Key(0x7B, @"\uF702")];
  CHECK(host.s.spotRadius == 333);
  // ... and so does VoiceOver, which reads the value out as it is written there.
  NSCell* heard = NSAccessibilityUnignoredDescendant(s);
  CHECK([heard.accessibilityValueDescription isEqual:@"333 px"]);
  [heard accessibilityPerformIncrement];
  Spin();
  CHECK(host.s.spotRadius == 343 && [heard.accessibilityValueDescription isEqual:@"343 px"]);
  [heard accessibilityPerformDecrement];
  host.allowed[0] = true;
}

static void OpenMenu() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  Use(Get("key"), 1);
  FLPopUp* c = (FLPopUp*)Get("act.2");
  CHECK(c.menu.delegate == c);
  [c menuWillOpen:c.menu];
  host.allowed[0] = false;  // meanwhile the page would look different
  RefreshSettingsWindow();
  CHECK(Get("act.2") == c && !Get("permission.0"));
  [c menuDidClose:c.menu];
  Use(c, int(KeyAction::Mute));
  CHECK(host.s.keys[SPOTLIGHT_2].act[G_BACK] == KeyAction::Mute || host.s.keys[SPOTLIGHT_1].act[G_BACK] == KeyAction::Mute);
  CHECK(Get("permission.0") && ((FLPopUp*)Get("act.2")).selectedTag == int(KeyAction::Mute));
}

// ---- the demo of a press
static bool g_still = false;  // the user wants no animations
static void Wait(double ms) {
  for (const double until = NowMs() + ms; NowMs() < until;) Spin();
}
static FLRemote* Remote() { return (FLRemote*)Get("remote"); }
static demo::What Shown() { return Remote().show.what; }
static bool Shows(int press, KeyAction a) { return Shown().press == press && Shown().action == a; }
static bool Shows(int press, Effect e) { return Shown().press == press && Shown().effect == e; }
static NSEvent* Mouse(NSEventType type, NSView* v, NSPoint p) {
  return [NSEvent mouseEventWithType:type location:[v convertPoint:p toView:nil] modifierFlags:0 timestamp:0 windowNumber:win.windowNumber
                             context:nil eventNumber:0 clickCount:1 pressure:0];
}
static void PointTo(NSView* v, NSPoint p) {
  CHECK(v);
  [Page() mouseMoved:Mouse(NSEventTypeMouseMoved, v, p)];
}
static void PointTo(NSView* v) { PointTo(v, NSMakePoint(NSMidX(v.bounds), NSMidY(v.bounds))); }
static void Leave() {
  [Page() mouseExited:Mouse(NSEventTypeMouseMoved, Page(), NSMakePoint(-50, -50))];
  Wait(400);
  CHECK(!Shown());
}
static demo::What Made(Model m, int press, KeyAction a, Effect e = Effect::None) {
  demo::What w;
  w.model = m;
  w.press = press;
  w.action = a;
  w.effect = e;
  return w;
}
static const wchar_t kHint[] = L"zeig auf eine Aktion";

static void Hover() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 0);
  CHECK(!Shown() && Has(kHint));
  PointTo(Get("second.magnifier"));
  CHECK(!Shown());  // not at once
  Wait(200);
  CHECK(Shows(demo::kHard, Effect::Magnifier) && Has(L"Highlight fest drücken") && Has(L"Vergrößert, worauf du zeigst") && !Has(kHint));
  CHECK([Remote().accessibilityValue isEqual:@"Highlight fest drücken: Vergrößert, worauf du zeigst."]);
  const double then = NowMs();
  PointTo(Get("second.spotlight"), NSMakePoint(5, -10));  // its heading: what is set now
  CHECK(Shows(demo::kHard, Effect::Magnifier) || NowMs() - then > 100);
  Wait(200);
  CHECK(Shows(demo::kHard, host.s.keys[0].second));
  PointTo(Get("pressure"));
  PointTo(Get("act.1"), NSMakePoint(-200, 10));  // the name of the row
  Wait(200);
  CHECK(Shows(G_TAP2, KeyAction::Default));
  host.now = BTN_NEXT;  // the real button comes first
  RepaintSettingsWindow();
  CHECK(!Shown() && Has(L"Weiter") && !Has(kHint));
  host.now = 0;
  RepaintSettingsWindow();
  Wait(200);
  CHECK(Shows(G_TAP2, KeyAction::Default));
  Leave();
  CHECK(Has(kHint));
  // Clicked: from now on it is what is set.
  PointTo(Get("light.draw"));
  Use(Get("light.draw"));
  Wait(200);
  CHECK(host.s.keys[0].light == Effect::Draw && Shows(demo::kLight, Effect::Draw));
  Use(Get("key"), 2);
  PointTo(Get("act.9"));
  Wait(200);
  CHECK(Shows(G_ACTION2, KeyAction::Breathe));
  PointTo(Get("act.9"), NSMakePoint(20, -50));  // the row above is the other one, below is the real laser
  Wait(200);
  CHECK(Shows(G_ACTION, KeyAction::Default));
  PointTo(Get("act.9"), NSMakePoint(20, 60));
  Wait(200);
  CHECK(Shown().press == demo::kLaserHold);
  Pane(PANE_POINTER);
  CHECK(!Remote());
  Pane(PANE_BUTTONS);
  Leave();

  // The buttons of both remotes.
  for (Model m : {SPOTLIGHT_2, SPOTLIGHT_1}) {
    Use(Get("model"), m == SPOTLIGHT_1 ? 0 : 1);
    std::map<int, NSPoint> at;
    for (int y = 0; y < 300; ++y)
      for (int x = 0; x < 180; ++x)
        if (const int p = [Remote() pressAt:NSMakePoint(x, y)]; p >= 0) at[p] = NSMakePoint(x, y);
    CHECK(at.size() == (m == SPOTLIGHT_1 ? 3 : 4));
    for (const auto& p : at) {
      PointTo(Remote(), p.second);
      Wait(200);
      CHECK(Shown().press == p.first && Shown().model == m && Shown().action == (p.first < G_COUNT ? host.s.keys[m].act[p.first] : KeyAction::Default));
    }
    Leave();
  }

  // Another page makes the window taller. The pointer stays where it is on the screen, which is no longer the same
  // distance from the bottom.
  Use(Get("model"), 1);
  Use(Get("key"), 0);
  const NSPoint tile = [Get("light.laser") convertPoint:NSMakePoint(9, 9) toView:Page()];
  const NSPoint tab = NSMakePoint(tile.x, -37);  // in the toolbar, above the page
  const CGFloat tall = win.frame.size.height;
  for (const bool still : {false, true}) {
    g_still = still;
    Pane(PANE_POINTER);
    CHECK(win.frame.size.height < tall - 20);
    PointTo(Page(), tab);
    Pane(PANE_BUTTONS);
    Wait(400);
    CHECK(!Shown() && win.frame.size.height == tall);
    Pane(PANE_POINTER);
    PointTo(Page(), tile);
    Pane(PANE_BUTTONS);
    Wait(200);
    CHECK(Shows(demo::kLight, Effect::Laser));
    Leave();
  }
  g_still = false;

  // The keyboard: while it leads, a pointer that rests does not count.
  Use(Get("model"), 1);
  Use(Get("key"), 0);
  PointTo(Get("act.0"));
  Type(Key(0x30, @"\t"));
  [win makeFirstResponder:Get("second.magnifier")];
  RepaintSettingsWindow();
  Wait(200);
  CHECK(win.firstResponder == Get("second.magnifier") && Shows(demo::kHard, Effect::Magnifier));
  PointTo(Get("act.0"), NSMakePoint(9, 9));
  Wait(200);
  CHECK(Shows(G_TAP, KeyAction::Default));
  [Page() mouseExited:Mouse(NSEventTypeMouseMoved, Page(), NSMakePoint(-50, -50))];
  Wait(400);
  CHECK(Shows(demo::kHard, Effect::Magnifier));
  [win.delegate windowDidResignKey:[NSNotification notificationWithName:NSWindowDidResignKeyNotification object:win]];
  Wait(400);
  CHECK(!Shown());

  // Three times, then it rests.
  Use(Get("light.none"));
  PointTo(Get("light.none"));
  Wait(200);
  const demo::What w = Shown();
  const double length = demo::Length(w, host.s);
  CHECK(w.press == demo::kLight && length < 3000);
  bool pressed = false, free = false;
  for (const double until = NowMs() + length; NowMs() < until; Spin()) (Remote().show.frame.buttons ? pressed : free) = true;
  CHECK(pressed && free);
  Wait(2 * length + 50);
  const LPARAM still = demo::Still(w, host.s).buttons;
  for (const double until = NowMs() + 600; NowMs() < until; Spin()) CHECK(Remote().show.frame.buttons == still);
  Leave();

  g_still = true;  // no animations: at once, and only the still picture
  PointTo(Get("light.laser"));
  CHECK(Shows(demo::kLight, Effect::Laser));
  const size_t shapes = demo::Still(Shown(), host.s).shapes.size();
  for (const double until = NowMs() + 300; NowMs() < until; Spin()) CHECK(Remote().show.frame.buttons == BTN_SOFT && Remote().show.frame.shapes.size() == shapes);
  [Page() mouseExited:Mouse(NSEventTypeMouseMoved, Page(), NSZeroPoint)];
  CHECK(!Shown());
  g_still = false;
}

static void MenuHover() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 1);
  FLPopUp* c = (FLPopUp*)Get("act.5");
  FLPicture* picture = nil;
  for (NSView* v in c.superview.subviews)
    if ([v isKindOfClass:FLPicture.class]) picture = (FLPicture*)v;
  CHECK(picture && picture.what.press == G_NEXT && NSMaxX(picture.frame) < c.frame.origin.x);
  for (NSMenuItem* i in c.itemArray) CHECK(i.separatorItem ? !i.image : i.image.size.width > 20 && i.title.length);
  const auto track = [](double ms) {  // the mode in which a menu runs
    for (const double until = NowMs() + ms; NowMs() < until;) CFRunLoopRunInMode((__bridge CFStringRef)NSEventTrackingRunLoopMode, 0.005, false);
  };
  const auto item = [&](KeyAction a) { return [c.menu itemAtIndex:[c indexOfItemWithTag:int(a)]]; };
  PointTo(Get("act.2"));
  Wait(200);
  CHECK(Shown().press == G_BACK);
  [c menuWillOpen:c.menu];
  track(200);
  CHECK(Shows(G_NEXT, KeyAction::Default));
  CHECK(item(KeyAction::Default).state == NSControlStateValueOn && item(KeyAction::VolumeUp).state == NSControlStateValueOff);
  [c menu:c.menu willHighlightItem:item(KeyAction::VolumeUp)];
  CHECK(picture.what.action == KeyAction::VolumeUp);
  track(200);
  CHECK(Shows(G_NEXT, KeyAction::VolumeUp) && Has(L"Ein Stück lauter."));
  const size_t before = Remote().show.frame.shapes.size();
  track(900);
  CHECK(Remote().show.frame.shapes.size() != before);  // it plays
  [c menu:c.menu willHighlightItem:item(KeyAction::Custom)];
  track(200);
  CHECK(Shows(G_NEXT, KeyAction::Custom) && Has(L"Drückt eine Taste deiner Wahl."));
  host.now = BTN_HARD;  // the real one comes first here as well
  RepaintSettingsWindow();
  CHECK(!Shown());
  host.now = 0;
  [c menu:c.menu willHighlightItem:nil];
  track(200);
  CHECK(Shows(G_NEXT, KeyAction::Default) && picture.what.action == KeyAction::Default);
  [c menuDidClose:c.menu];
  Wait(200);
  CHECK(Shown().press == G_BACK && host.s.keys[0].act[G_NEXT] == KeyAction::Default);
  Use(c, int(KeyAction::BlackScreen));
  CHECK(picture.what.action == KeyAction::BlackScreen);
  NSMenuItem* face = ((NSPopUpButtonCell*)c.cell).menuItem;  // what the button itself shows
  CHECK([face.title isEqual:@"Schwarzbild"] && !face.image && [c.titleOfSelectedItem isEqual:face.title]);
  const id<NSAccessibility> heard = NSAccessibilityUnignoredDescendant(c);
  CHECK([heard.accessibilityValue isEqual:@"Schwarzbild"]);
  Leave();
  // An own key: that one, and the way to another. With the signs of a Mac.
  host.s.keys[0].act[G_NEXT] = KeyAction::Custom;
  host.s.keys[0].chord[G_NEXT] = CHORD_CTRL | CHORD_SHIFT | VK_RETURN;
  RefreshSettingsWindow();
  c = (FLPopUp*)Get("act.5");
  [c menuWillOpen:c.menu];
  [c menu:c.menu willHighlightItem:item(KeyAction::Count)];
  track(200);
  CHECK(Shown().chord == (CHORD_CTRL | CHORD_SHIFT | VK_RETURN) && Has(L"Drückt ⇧⌘↩."));
  [c menu:c.menu willHighlightItem:item(KeyAction::Custom)];
  track(200);
  CHECK(Shown().chord == 0);
  [c menuDidClose:c.menu];
  Wait(400);
  CHECK(!Shown());
}

// A real press shows what is set for it, for three seconds.
static void RealPress() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 0);
  SettingsWindowPressed(Made(SPOTLIGHT_1, G_NEXT, KeyAction::Default));  // the other remote
  CHECK(!Shown());
  Use(Get("model"), 0);
  Wait(50);
  CHECK(!Shown());
  Use(Get("model"), 1);
  Pane(PANE_EFFECTS);  // nothing there, and nothing that turns up when the other page is opened
  SettingsWindowPressed(Made(SPOTLIGHT_2, G_TAP, KeyAction::Default));
  Pane(PANE_BUTTONS);
  Wait(50);
  CHECK(!Shown());

  host.now = BTN_NEXT;
  SettingsWindowPressed(Made(SPOTLIGHT_2, G_NEXT, KeyAction::Default));
  const double from = NowMs();
  CHECK(Shows(G_NEXT, KeyAction::Default) && Remote().show.told && Has(L"Eine Folie weiter."));
  host.now = 0;
  RepaintSettingsWindow();
  PointTo(Get("light.laser"));  // does not take it away
  Wait(300);
  const demo::Frame f = Remote().show.frame;
  CHECK(Shows(G_NEXT, KeyAction::Default) && !f.buttons && f.ring < 0 && f.swayX == 0 && !f.shapes.empty());
  Wait(2600 - (NowMs() - from));
  CHECK(Shows(G_NEXT, KeyAction::Default));
  // It is gone after 3000 ms, and what the pointer is on waits another 120 and two ticks: not much was left of 200 on a busy Mac.
  Wait(3600 - (NowMs() - from));
  CHECK(Shows(demo::kLight, Effect::Laser) && !Remote().show.told);  // where the pointer is
  Leave();

  SettingsWindowPressed(Made(SPOTLIGHT_2, G_BACK, KeyAction::Default));
  Wait(100);
  host.now = BTN_HARD;
  SettingsWindowPressed(Made(SPOTLIGHT_2, demo::kHard, KeyAction::Default, Effect::Magnifier));  // the next one takes over at once
  CHECK(Shows(demo::kHard, Effect::Magnifier));
  Wait(3300);
  CHECK(Shows(demo::kHard, Effect::Magnifier));  // still held
  host.now = 0;
  RepaintSettingsWindow();
  Wait(800);
  CHECK(Shows(demo::kHard, Effect::Magnifier));  // until a moment after
  Wait(400);
  CHECK(!Shown() && Has(kHint));

  SettingsWindowPressed(Made(SPOTLIGHT_2, G_TAP, KeyAction::Default));
  Use(Get("model"), 0);  // the other one is shown: not there, and not when it comes back
  CHECK(!Shown());
  Use(Get("model"), 1);
  Wait(50);
  CHECK(!Shown());
  g_still = true;
  SettingsWindowPressed(Made(SPOTLIGHT_2, G_TAP, KeyAction::Default));
  CHECK(Remote().show.frame.shapes.size() == demo::Still(Shown(), host.s).shapes.size());
  Wait(3100);
  CHECK(!Shown());
  g_still = false;
  CloseSettingsWindow();
  SettingsWindowPressed(Made(SPOTLIGHT_2, G_TAP, KeyAction::Default));  // nobody there
  win = MakeSettingsWindow(&host);
  CHECK(!Shown());
}

// Every action on both remotes: nothing is painted outside the small screen, and what is said about it fits.
static void Painted() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  int n = 0;
  const NSInteger pw = NSInteger(Remote().bounds.size.width), ph = NSInteger(Remote().bounds.size.height);
  std::vector<uint32_t> bits(size_t(pw * ph)), empty;
  const CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  const CGContextRef into = CGBitmapContextCreate(bits.data(), size_t(pw), size_t(ph), 8, size_t(pw) * 4, rgb, uint32_t(kCGImageAlphaPremultipliedLast));
  CGColorSpaceRelease(rgb);
  CGContextTranslateCTM(into, 0, ph);
  CGContextScaleCTM(into, 1, -1);
  const auto paint = [&](FLRemote* r) {
    CGContextClearRect(into, CGRectMake(0, 0, pw, ph));
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:into flipped:YES];
    [r drawRect:r.bounds];
    NSGraphicsContext.currentContext = nil;
  };
  for (const int de : {1, 0})
    for (Model m : {SPOTLIGHT_2, SPOTLIGHT_1}) {
      g_german = de;
      Use(Get("model"), m == SPOTLIGHT_1 ? 0 : 1);
      FLRemote* r = Remote();
      CHECK(r.model == m && r.bounds.size.height == ph);
      const NSRect screen = r.screen;
      DemoShow d;
      d.what = Made(m, G_TAP, KeyAction::Default);
      d.told = true;
      r.show = d;
      paint(r);
      empty = bits;
      for (int press = 0; press <= demo::kLaserHold; ++press)
        for (int a = 0; a < (press < G_COUNT ? int(KeyAction::Count) : int(Effect::Count)); ++a) @autoreleasepool {
          d.what = press < G_COUNT ? Made(m, press, KeyAction(a)) : Made(m, press, KeyAction::Default, Effect(a));
          if (d.what.action == KeyAction::Custom) d.what.chord = CHORD_CTRL | CHORD_ALT | CHORD_SHIFT | VK_PRIOR;
          const demo::Take t = demo::Once(d.what, host.s);
          for (int part = 0; part < 4; ++part) {
            if (part && de == 0) continue;  // the same pictures
            d.frame = part == 3 ? demo::Still(d.what, host.s) : demo::At(d.what, host.s, t.from + (t.to - t.from) * (0.05 + 0.4 * part));
            d.frame.buttons = 0;
            d.frame.ring = -1;
            d.frame.swayX = d.frame.swayY = d.frame.buzz = 0;
            d.frame.upDown = d.frame.around = d.frame.laser = false;
            r.show = d;
            paint(r);
            int outside = 0, inside = 0;
            for (NSInteger i = 0; i < pw * ph; ++i)
              if (bits[size_t(i)] != empty[size_t(i)]) ++(NSPointInRect(NSMakePoint(i % pw + 0.5, i / pw + 0.5), screen) ? inside : outside);
            if (outside || inside < 9000) printf("  %d %d at %d: %d outside, %d inside\n", press, a, part, outside, inside);
            CHECK(!outside && inside >= 9000);
            ++n;
          }
          CGFloat low = 0;
          int texts = 0;
          for (NSView* v in r.subviews)
            if (NSTextField* l = (NSTextField*)v; [v isKindOfClass:NSTextField.class] && l.stringValue.length) {
              const NSSize need = [l.cell cellSizeForBounds:NSMakeRect(0, 0, l.bounds.size.width, 1000)];
              const bool fits = need.height <= l.bounds.size.height + 1 && need.width <= l.bounds.size.width + 1 && !NSIntersectsRect(l.frame, screen);
              if (!fits) printf("  \"%s\" does not fit\n", l.stringValue.UTF8String);
              CHECK(fits);
              low = std::max(low, NSMaxY(l.frame));
              ++texts;
            }
          if (low > ph - 6) printf("  %d %d: \"%s\" ends at %.0f of %d\n", press, a, Narrow(DemoSays(d.what, host.s)).c_str(), low, int(ph));
          CHECK(texts == 2 && low <= ph - 6);
          // The small picture as well.
          FLPicture* p = [[FLPicture alloc] initWithFrame:NSMakeRect(0, 0, 48, 27)];
          p.host = &host;
          p.what = d.what;
          CGContextClearRect(into, CGRectMake(0, 0, pw, ph));
          NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:into flipped:YES];
          [p drawRect:p.bounds];
          NSGraphicsContext.currentContext = nil;
          int outside = 0, inside = 0;
          for (NSInteger i = 0; i < pw * ph; ++i)
            if (bits[size_t(i)]) ++(i % pw < 48 && i / pw < 27 ? inside : outside);
          CHECK(!outside && inside > 100);
        }
      Use(Get("key"), 1);
    }
  g_german = 1;
  CGContextRelease(into);
  if (getenv("ZEITEN")) {
    const double t = NowMs();
    NSBitmapImageRep* i = [Remote() bitmapImageRepForCachingDisplayInRect:Remote().bounds];
    for (int k = 0; k < 100; ++k) [Remote() cacheDisplayInRect:Remote().bounds toBitmapImageRep:i];
    printf("one frame of the demo: %.2f ms\n", (NowMs() - t) / 100);
  }
  CHECK(n > 2000);
}

static void OwnKey() {
  // What is chosen is what is sent, for every key that can be sent.
  int n = 0;
  for (int vk = 1; vk < 0xFF; ++vk)
    for (int mods = 0; mods < 0x800; mods += 0x100) {
      const uint16_t chord = uint16_t(vk | mods);
      const MacKey k = TranslateChord(chord, ShowApp::Other);
      uint16_t code = k.code;
      if (k.kind == MacKey::Letter) {
        const LetterKey l = FindLetter(char(k.code));
        if (!l.found) continue;
        code = l.code;
      } else if (k.kind != MacKey::Code) {
        continue;
      }
      const NSEventModifierFlags f = (k.command ? NSEventModifierFlagCommand : 0) | (k.option ? NSEventModifierFlagOption : 0) |
                                     (k.shift ? NSEventModifierFlagShift : 0);
      uint16_t back = 0;
      if (chord == VK_ESCAPE) {
        CHECK(ChordFromKey(code, f, &back) == ChordResult::Cancel);
        continue;
      }
      CHECK(ChordFromKey(code, f, &back) == ChordResult::Ok);
      // A key without a name of its own in Windows may carry a sign that has one, such as the German +.
      const uint16_t sign = back & 0xFF;
      CHECK(back == chord || (vk >= VK_OEM_1 && sign >= VK_OEM_PLUS && sign <= VK_OEM_PERIOD));
      const std::wstring name = MacChordName(chord);
      CHECK(name.find(L"Taste") == std::wstring::npos);
      CHECK((name.find(L"⌘") != std::wstring::npos) == k.command && (name.find(L"⌥") != std::wstring::npos) == k.option &&
            (name.find(L"⇧") != std::wstring::npos) == k.shift && name.find(L"Strg") == std::wstring::npos);
      ++n;
    }
  CHECK(n > 8 * 60);
  CHECK(MacChordName(CHORD_CTRL | CHORD_SHIFT | VK_F5) == L"⇧⌘F5" && MacChordName(CHORD_ALT | CHORD_CTRL | 'P') == L"⌥⌘P");
  CHECK(MacChordName(CHORD_CTRL | VK_OEM_PLUS) == L"⌘+" && MacChordName(CHORD_CTRL | VK_ADD) == L"⌘ Ziffernblock +");
  CHECK(MacChordName(CHORD_CTRL | VK_PRIOR) == L"⌘ Bild auf" && MacChordName(VK_LEFT) == L"←" && MacChordName(CHORD_SHIFT | VK_LEFT) == L"⇧←");

  // The same on the keys of the small screen and of the small picture.
  const auto caps = [](uint16_t chord, bool picture) {
    demo::What w = Made(SPOTLIGHT_2, G_NEXT, KeyAction::Custom);
    w.chord = chord;
    std::vector<demo::Shape> shapes = picture ? demo::Picture(w, host.s, false) : demo::Still(w, host.s).shapes;
    MacKeys(shapes, chord);
    std::wstring t;
    for (const demo::Shape& s : shapes)
      if (s.kind == demo::Shape::Text && s.bold) t += (t.empty() ? L"" : L"|") + s.text;
    return t;
  };
  n = 0;
  for (const int de : {0, 1}) {
    g_german = de;
    for (int vk = 1; vk < 0xFF; ++vk) {
      const MacKey k = TranslateChord(uint16_t(vk), ShowApp::Other);
      if (k.kind != MacKey::Code && (k.kind != MacKey::Letter || !FindLetter(char(k.code)).found)) continue;
      for (const bool picture : {false, true}) {
        const std::wstring t = caps(uint16_t(vk), picture);
        const bool good = !t.empty() && t.find(L"Taste ") == std::wstring::npos && t.find(L"Key ") == std::wstring::npos;
        if (!good) printf("  key %d: \"%s\"\n", vk, Narrow(t).c_str());
        CHECK(good);
        ++n;
      }
    }
    for (const auto& [vk, sign] : {std::pair(VK_ADD, L"+"), {VK_MULTIPLY, L"*"}, {VK_DIVIDE, L"/"}, {VK_INSERT, Tr(L"Help", L"Hilfe")}, {VK_RETURN, L"↩"}})
      CHECK(caps(uint16_t(CHORD_CTRL | vk), false) == std::wstring(L"⌘|") + sign && caps(uint16_t(CHORD_CTRL | vk), true) == sign);
    CHECK(caps(VK_SUBTRACT, false) == L"-" && caps(VK_SUBTRACT, true) == L"\u2212" && caps(VK_DECIMAL, false).size() == 1);
  }
  CHECK(n > 4 * 60 && caps(CHORD_SHIFT | VK_PRIOR, false) == L"⇧|Bild auf" && caps(VK_PRIOR, true) == L"Bild↑" && caps(VK_F5, false) == L"F5");

  host = FakeHost();
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 1);
  KeyPrefs& k = host.s.keys[SPOTLIGHT_2];
  Use(Get("act.5"), int(KeyAction::Custom));  // next, short
  CHECK(!Get("act.5") && Get("act.5.key") && win.firstResponder == Get("act.5.key") && k.act[G_NEXT] == KeyAction::Default);
  Type(Key(0x37, @"", NSEventModifierFlagCommand, false, NSEventTypeFlagsChanged));
  Type(Key(0x60, @"\uF708", NSEventModifierFlagShift | NSEventModifierFlagCommand, true));  // still held from before
  CHECK(Get("act.5.key"));
  Type(Key(0x60, @"\uF708", NSEventModifierFlagControl));
  CHECK(Get("act.5.key") && Has(L"⌃ kann Freelight nicht senden"));
  Type(Key(0x60, @"\uF708", NSEventModifierFlagShift | NSEventModifierFlagCommand));
  CHECK(k.act[G_NEXT] == KeyAction::Custom && k.chord[G_NEXT] == (CHORD_CTRL | CHORD_SHIFT | VK_F5));
  CHECK([((NSPopUpButton*)Get("act.5")).titleOfSelectedItem isEqual:@"⇧⌘F5"]);
  // Cmd+W is a key like any other while one is awaited. Afterwards it closes the window.
  Use(Get("act.5"), int(KeyAction::Custom));
  Type(Key(FindLetter('W').code, @"w", NSEventModifierFlagCommand));
  CHECK(k.chord[G_NEXT] == (CHORD_CTRL | 'W') && [((NSPopUpButton*)Get("act.5")).titleOfSelectedItem isEqual:@"⌘W"]);
  Use(Get("act.5"), int(KeyAction::Custom));
  Type(Key(FindLetter('W').code, @"w", NSEventModifierFlagCommand));
  Type(Key(FindLetter('W').code, @"w", NSEventModifierFlagCommand, true));  // held a little longer
  CHECK(MakeSettingsWindow(&host) == win && k.chord[G_NEXT] == (CHORD_CTRL | 'W'));
  Use(Get("act.5"), int(KeyAction::Custom));
  Type(Key(0x35, @"\033"));  // Esc: given up, and the window stays
  Type(Key(0x35, @"\033", 0, true));
  CHECK(k.chord[G_NEXT] == (CHORD_CTRL | 'W') && Get("act.5") && MakeSettingsWindow(&host) == win);
  Use(Get("act.5"), int(KeyAction::Custom));
  Pane(PANE_TALK);  // another page: no longer waiting
  Pane(PANE_BUTTONS);
  CHECK(Get("act.5"));
  Use(Get("act.5"), int(KeyAction::Custom));
  [win.delegate windowDidResignKey:[NSNotification notificationWithName:NSWindowDidResignKeyNotification object:win]];
  CHECK(Get("act.5"));
  Use(Get("act.5"), int(KeyAction::Custom));
  host.there[0] = false;  // its remote has gone
  RefreshSettingsWindow();
  CHECK(!Get("act.5.key") && host.s.keys[1].act[G_NEXT] == KeyAction::Default);
  host.there[0] = true;
  Pane(PANE_HELP);
  RefreshSettingsWindow();
}

static void Keyboard() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Type(Key(0x30, @"\t", NSEventModifierFlagControl));
  CHECK(host.s.pane == PANE_EFFECTS);
  Type(Key(0x30, @"\t", NSEventModifierFlagControl | NSEventModifierFlagShift));
  CHECK(host.s.pane == PANE_BUTTONS);
  // The picture: a click on a button shows its settings.
  FLRemote* r = (FLRemote*)Get("remote");
  int found[3] = {0, 0, 0};
  for (int y = 0; y < 300; ++y)
    for (int x = 0; x < 180; ++x)
      if (const int k = [r keyAt:NSMakePoint(x, y)]; k >= 0) ++found[k];
  CHECK(found[0] > 100 && found[1] > 100 && found[2] > 100);
  r.picked(1);
  CHECK(((NSSegmentedControl*)Get("key")).selectedSegment == 1 && Get("act.2"));
  // The remote's own keys are for the slides, also when a slider has the keyboard.
  Pane(PANE_POINTER);
  FLSlider* s = (FLSlider*)Get("speed");
  [win makeFirstResponder:s];
  host.now = BTN_NEXT;
  Type(Key(0x7C, @"\uF703"));
  CHECK(host.s.pointerSpeed == 4);
  host.now = 0;
  Type(Key(0x7C, @"\uF703"));
  CHECK(host.s.pointerSpeed == 5);
  host.now = BTN_SOFT;
  Pane(PANE_BUTTONS);
  RepaintSettingsWindow();
  CHECK([((NSView*)Get("remote")).accessibilityLabel containsString:@"Leichter Druck: gedrückt"]);
  host.now = 0;
  NSWindow* old = win;
  host.escapes = 0;
  Type(Key(0x35, @"\033"));  // Esc ends an effect that was switched on here, and the window stays
  Spin();
  CHECK(SettingsWindowOpen() && MakeSettingsWindow(&host) == old && host.escapes == 1);
  Type(Key(FindLetter('W').code, @"w", NSEventModifierFlagCommand));
  Spin();
  win = MakeSettingsWindow(&host);
  CHECK(win != old && ![win isVisible] && host.escapes == 1);
  // As long as we may not listen to the keyboard, nothing could end the effect once the window has gone.
  host.keys = host.allowed[0] = false;
  Pane(PANE_EFFECTS);
  Use(Get("try"));
  CHECK(host.tried != Effect::None);
  CloseSettingsWindow();
  Spin();
  CHECK(host.tried == Effect::None && !SettingsWindowOpen());
  win = MakeSettingsWindow(&host);
  Type(Key(FindLetter('Q').code, @"q", NSEventModifierFlagCommand));
  CHECK(host.quits == 1 && SettingsWindowOpen());
}

// The program that had the keyboard last gets it back, not the one from which the window was opened.
static void CameFrom() {
  host = FakeHost();
  const auto front = [](NSRunningApplication* a) {  // only told to this program
    [NSWorkspace.sharedWorkspace.notificationCenter postNotificationName:NSWorkspaceDidActivateApplicationNotification
                                                                  object:NSWorkspace.sharedWorkspace
                                                                userInfo:@{NSWorkspaceApplicationKey : a}];
  };
  int n = 0;
  for (NSRunningApplication* a in NSWorkspace.sharedWorkspace.runningApplications) {
    if ([a isEqual:NSRunningApplication.currentApplication] || n == 3) continue;
    ++n;
    front(a);
    CHECK([SettingsCameFrom() isEqual:a]);
    front(NSRunningApplication.currentApplication);
    CHECK([SettingsCameFrom() isEqual:a]);
  }
  if (!n) printf("no other program here\n");
}

// What VoiceOver gets to know of every control on every page.
static void VoiceOver() {
  host = FakeHost();
  int n = 0;
  for (int p = 0; p < PANE_COUNT; ++p) {
    Pane(p);
    Walk(Page(), [&](NSView* v) {
      if (![v isKindOfClass:NSControl.class] || !v.identifier.length) return;
      const id<NSAccessibility> e = NSAccessibilityUnignoredDescendant(v);
      const bool choice = [v isKindOfClass:FLTile.class] || [v isKindOfClass:FLSwatch.class];
      const bool good = e.accessibilityLabel.length && ![e.accessibilityTitle isEqual:@"Button"] &&
                        (!choice || [e.accessibilityRole isEqual:NSAccessibilityRadioButtonRole]) &&
                        (![v isKindOfClass:NSSlider.class] || e.accessibilityValueDescription.length);
      if (!good) printf("  %s is not explained\n", v.identifier.UTF8String);
      CHECK(good);
      ++n;
    });
  }
  CHECK(n > 40);
}

// A slider that is dragged asks for this with every step, and the remote's status every few seconds: it
// must not hold up the spotlight, which moves on the same thread.
static void Quick() {
  host = FakeHost();
  for (int p = 0; p < PANE_COUNT; ++p) {
    double t = NowMs();
    Pane(p);
    const double built = NowMs() - t;
    t = NowMs();
    for (int i = 0; i < 100; ++i) @autoreleasepool { RefreshSettingsWindow(); }
    const double again = (NowMs() - t) / 100;
    if (getenv("ZEITEN")) printf("page %d: %.1f ms, looked at again: %.2f ms\n", p, built, again);
    CHECK(again < 5);
  }
}

// A page that was replaced is gone, and so is a closed window. AppKit holds on to the last one of each.
static void Leaks() {
  host = FakeHost();
  __weak NSView* page;
  __weak NSView* button;
  __weak NSWindow* window;
  @autoreleasepool {
    Pane(PANE_BUTTONS);
    page = Page();
    button = Get("light.laser");
    CHECK(page && button);
    for (int p : {PANE_TALK, PANE_POINTER, PANE_TALK}) Pane(p);
  }
  Spin();
  CHECK(!page && !button);
  @autoreleasepool {
    for (int i = 0; i < 4; ++i) {
      CloseSettingsWindow();
      Spin();
      win = MakeSettingsWindow(&host);
      Pane(i);
      if (i == 0) window = win;
    }
  }
  Spin();
  CHECK(!window);
}

static NSMenuItem* Item(NSMenu* m, NSString* title) {
  for (NSMenuItem* i in m.itemArray)
    if ([i.title hasPrefix:title]) return i;
  return nil;
}
static NSString* Allow(MacPermission p) { return [Ns(PermissionName(p)) stringByAppendingString:@" erlauben"]; }
static void Choose(NSMenuItem* i) {
  CHECK(i && i.enabled && i.target);
  if (i) [NSApp sendAction:i.action to:i.target from:i];
  Spin();
}
static void Menu() {
  host = FakeHost();
  NSMenu* m = [[NSMenu alloc] init];
  FillMenu(m, &host);
  CHECK([m.itemArray[0].title hasPrefix:@"Spotlight 2"] && !m.itemArray[0].enabled);
  CHECK(!Item(m, @"Fehlt") && !Item(m, @"Freelight neu") && !Item(m, @"Echter Laser") && !Item(m, @"Zeichnung löschen").enabled);
  NSMenu* light = Item(m, @"Spotlight 2: Leicht halten").submenu;
  CHECK(light.itemArray.count == EffectChoices(true).size() && Item(light, @"Spotlight").state);
  Choose(Item(light, @"Lupe"));
  if (host.changes != 1 || host.s.keys[0].light != Effect::Magnifier) printf("  %d changes, light %d\n", host.changes, int(host.s.keys[0].light));
  CHECK(host.s.keys[0].light == Effect::Magnifier && host.changes == 1);
  Choose(Item(Item(m, @"Spotlight 2: Fest drücken").submenu, @"Nichts"));
  CHECK(host.s.keys[0].second == Effect::None);
  Choose(Item(Item(m, @"Spotlight 1: Halten").submenu, @"Stift"));
  CHECK(host.s.keys[1].light == Effect::Draw);
  Choose(Item(m, @"Timer starten"));
  Choose(Item(m, @"Durchatmen"));
  Choose(Item(m, @"Effekte pausieren"));
  Choose(Item(m, @"Beim Anmelden starten"));
  Choose(Item(m, @"Freelight beenden"));
  CHECK(host.timer && host.breath > 0 && host.s.paused && host.start && host.quits == 1);
  CHECK([Item(m, @"Einstellungen …").keyEquivalent isEqual:@","] && Item(m, @"Einstellungen …").enabled);
  host.there[1] = false;
  host.ink = host.again = true;
  host.allowed[0] = host.allowed[1] = false;
  host.message = L"Eine Meldung\nDie Lupe braucht das. Was zu erlauben ist, steht im Menü von Freelight oben am Bildschirm.";
  FillMenu(m, &host);
  CHECK(m.size.width < 500 && Item(m, @"Die Lupe braucht das.") && !Item(m, @"Die Lupe braucht das.").enabled);
  CHECK([m.itemArray[1].title isEqual:@"Eine Meldung"] && Item(m, @"Timer stoppen (Noch 12:34)") && Item(m, @"Durchatmen").state &&
        Item(m, @"Effekte pausieren").state && Item(m, @"Beim Anmelden starten").state && Item(m, @"Leicht halten") && !Item(m, @"Halten"));
  if (getenv("ZEITEN"))
    for (NSMenuItem* i in m.itemArray)
      printf("%s %s%s %s\n", i.state ? "x" : i.enabled ? " " : "-", i.separatorItem ? "--------" : i.title.UTF8String, i.submenu ? "  >" : "", i.keyEquivalent.UTF8String);
  Choose(Item(m, @"Zeichnung löschen"));
  Choose(Item(m, @"Freelight neu starten"));
  CHECK(host.cleared == 1 && host.restarts == 1);
  Choose(Item(m, Allow(MacPermission::InputMonitoring)));
  CHECK(host.opened == 0);
  Choose(Item(m, Allow(MacPermission::Accessibility)));
  CHECK(host.opened == 1);
  // The third permission: only while the magnifier is wanted.
  host = FakeHost();
  host.allowed[2] = false;
  host.there[0] = host.there[1] = false;
  FillMenu(m, &host);
  CHECK(!Item(m, @"Fehlt") && !Item(m, @"Freelight neu starten"));
  host.wanted = true;  // tried, without any button for it
  FillMenu(m, &host);
  CHECK(Item(m, @"Fehlt") && Item(m, @"Freelight neu starten") && m.size.width < 500);
  Choose(Item(m, Allow(MacPermission::ScreenRecording)));
  CHECK(host.opened == 2);
  host.wanted = false;
  host.there[0] = true;
  host.s.keys[0].second = Effect::Magnifier;
  FillMenu(m, &host);
  CHECK(Item(m, Allow(MacPermission::ScreenRecording)));
}

static void Login() {
  mkdir((std::string(getenv("HOME")) + "/Library").c_str(), 0755);
  CHECK(!LoginEnabled() && LoginNote().empty());
  CHECK(SetLogin(true) && LoginEnabled());
  NSString* file = [@(getenv("HOME")) stringByAppendingString:@"/Library/LaunchAgents/io.github.naturian.freelight.plist"];
  NSMutableDictionary* d = [NSMutableDictionary dictionaryWithContentsOfFile:file];
  CHECK([d[@"Label"] isEqual:@"io.github.naturian.freelight"] && [d[@"RunAtLoad"] boolValue]);
  CHECK([d[@"ProgramArguments"][0] isEqual:NSBundle.mainBundle.executablePath.stringByResolvingSymlinksInPath] &&
        [d[@"ProgramArguments"][1] isEqual:@"--background"]);
  CHECK([d[@"AssociatedBundleIdentifiers"] isEqual:@"io.github.naturian.freelight"] && [d[@"ProcessType"] isEqual:@"Interactive"]);
  // Moved: the old place is empty.
  d[@"ProgramArguments"] = @[ @"/nirgends/Freelight.app/Contents/MacOS/Freelight", @"--background" ];
  [d writeToFile:file atomically:YES];
  RefreshLogin();
  d = [NSMutableDictionary dictionaryWithContentsOfFile:file];
  CHECK([d[@"ProgramArguments"][0] isEqual:NSBundle.mainBundle.executablePath.stringByResolvingSymlinksInPath]);
  d[@"ProgramArguments"] = @[ @"/bin/ls", @"--background" ];  // another one that is there: left alone
  [d writeToFile:file atomically:YES];
  RefreshLogin();
  CHECK([[NSDictionary dictionaryWithContentsOfFile:file][@"ProgramArguments"][0] isEqual:@"/bin/ls"]);
  CHECK(SetLogin(false) && !LoginEnabled());
  RefreshLogin();
  CHECK(!LoginEnabled());
}

// Texts that do not fit, and things that lie on top of each other.
static void Fits(const std::string& name) {
  std::vector<std::pair<NSRect, NSString*>> texts;
  Walk(Page(), [&](NSView* v) {
    if (v.hidden) return;
    if (v != Page() && v.superview && !NSContainsRect(NSInsetRect(v.superview.bounds, -5, -5), v.frame) && ![v.superview isKindOfClass:NSControl.class] &&
        [v.superview isKindOfClass:FLFlipped.class])
      printf("FAILED %s: %s sticks out\n", name.c_str(), v.description.UTF8String), ++g_bad;
    if ([v isKindOfClass:NSTextField.class] && v.superview) {
      NSTextField* t = (NSTextField*)v;
      const NSSize need = [t.cell cellSizeForBounds:NSMakeRect(0, 0, t.bounds.size.width, 1000)];
      if (need.height > t.bounds.size.height + 1 || need.width > t.bounds.size.width + 1)
        printf("FAILED %s: \"%s\" is cut off\n", name.c_str(), t.stringValue.UTF8String), ++g_bad;
      texts.push_back({[t convertRect:t.bounds toView:Page()], t.stringValue});
    }
    if ([v isKindOfClass:NSControl.class] && ![v isKindOfClass:NSTextField.class] && ![v isKindOfClass:FLTile.class] && ![v isKindOfClass:FLSwatch.class]) {
      const NSSize need = v.intrinsicContentSize;
      if (need.width > v.bounds.size.width + 1 && ![v isKindOfClass:NSSlider.class])
        printf("FAILED %s: %s needs %.0f, has %.0f\n", name.c_str(), v.identifier.UTF8String, need.width, v.bounds.size.width), ++g_bad;
      texts.push_back({[v convertRect:v.bounds toView:Page()], v.identifier});
    }
  });
  for (size_t i = 0; i < texts.size(); ++i)
    for (size_t j = i + 1; j < texts.size(); ++j) {
      const NSRect r = NSIntersectionRect(texts[i].first, texts[j].first);
      if (r.size.width > 5 && r.size.height > 5)
        printf("FAILED %s: \"%s\" and \"%s\" overlap\n", name.c_str(), texts[i].second.UTF8String, texts[j].second.UTF8String), ++g_bad;
    }
}

static void Shot(const char* dir, const std::string& name) {
  RepaintSettingsWindow();
  NSView* page = Page();
  RefreshSettingsWindow();
  CHECK(Page() == page);  // nothing has changed: it must not be built again
  Fits(name);
  if (!dir) return;
  NSView* v = win.contentView.superview;  // with title and toolbar
  [v layoutSubtreeIfNeeded];
  NSBitmapImageRep* r = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:NSInteger(v.bounds.size.width * 2)
                                                                pixelsHigh:NSInteger(v.bounds.size.height * 2) bitsPerSample:8 samplesPerPixel:4
                                                                  hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
  r.size = v.bounds.size;
  [v cacheDisplayInRect:v.bounds toBitmapImageRep:r];
  CHECK([[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[NSString stringWithFormat:@"%s/%s.png", dir, name.c_str()] atomically:YES]);
}

static void Pictures(const char* dir) {
  // As it looks while it has the keyboard. It never does here.
  class_addMethod(win.class, @selector(isKeyWindow), imp_implementationWithBlock(^(id) { return YES; }), "B@:");
  class_addMethod(win.class, @selector(isMainWindow), imp_implementationWithBlock(^(id) { return YES; }), "B@:");
  const char* panes[] = {"tasten", "effekte", "zeiger", "vortrag", "allgemein", "hilfe"};
  const char* remotes[] = {"s2", "s1", "beide", "keiner"};
  if (dir && getenv("AKTIV"))  // the controls ask the window more than that
    for (const char* name : {"_hasActiveAppearance", "_hasActiveControls", "hasKeyAppearance", "hasMainAppearance", "_hasKeyAppearance", "_hasMainAppearance"})
      class_replaceMethod(win.class, sel_registerName(name), imp_implementationWithBlock(^(id) { return YES; }), "B@:");
  for (int de = 1; de >= 0; --de)
    for (int dark = 0; dark < 2; ++dark)
      for (int r = 0; r < 4; ++r) {
        if (dark && !dir) continue;  // only another look
        g_german = de;
        CloseSettingsWindow();
        Spin();
        host = FakeHost();
        host.there[0] = r == 0 || r == 2;
        host.there[1] = r == 1 || r == 2;
        host.now = r == 0 ? (dark ? BTN_HARD : BTN_SOFT) : r == 1 ? BTN_NEXT : 0;
        host.start = host.s.timerOn = true;
        host.s.alarmAt = 890;
        win = MakeSettingsWindow(&host);
        win.appearance = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
        const std::string end = std::string("-") + remotes[r] + (de ? "-de" : "-en") + (dark ? "-dunkel" : "-hell");
        for (int p = 0; p < PANE_COUNT; ++p) {
          Pane(p);
          if (p == PANE_BUTTONS) {
            for (int k = 0; k < (host.s.model == SPOTLIGHT_1 || r == 1 ? 2 : 3); ++k) {
              Use(Get("key"), k);
              if (k == 1 && host.there[0]) {
                host.s.keys[0].act[G_BACK2] = KeyAction::LastSlide;
                host.s.keys[0].act[G_NEXT_HOLD] = KeyAction::Custom;
                host.s.keys[0].chord[G_NEXT_HOLD] = CHORD_CTRL | CHORD_SHIFT | VK_F5;
                RefreshSettingsWindow();
                if (r == 0) Use(Get("act.6"), int(KeyAction::Custom));
              }
              Shot(dir, std::string("1-tasten") + char('1' + k) + end);
              if (k == 1 && r == 0) Type(Key(0x35, @"\033"));
            }
            Use(Get("key"), 0);
          } else if (p == PANE_EFFECTS) {
            for (Effect e : EffectChoices(false)) {
              Use(Get((std::string("fx.") + EffectKey(e)).c_str()));
              Shot(dir, std::string("2-effekte-") + EffectKey(e) + end);
            }
          } else {
            if (p == PANE_TALK && r == 0) host.breath = 6200, host.timer = true, RefreshSettingsWindow();
            Shot(dir, std::string(1, char('1' + p)) + "-" + panes[p] + end);
            host.breath = -1, host.timer = false;
          }
        }
        if (r) continue;
        host.allowed[0] = host.allowed[1] = host.allowed[2] = false;
        for (int p : {PANE_BUTTONS, PANE_GENERAL}) {
          Pane(p);
          Shot(dir, std::string("7-erlaubnis-") + panes[p] + end);
        }
      }
}

// The demo for the eye: pointed at, really pressed, from one moment to the next, and what stands in a menu.
static void DemoPictures(const char* dir) {
  for (int dark = 0; dark < 2; ++dark) {
    g_german = 1;
    CloseSettingsWindow();
    Spin();
    host = FakeHost();
    win = MakeSettingsWindow(&host);
    win.appearance = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    const std::string end = dark ? "-dunkel" : "-hell";
    Pane(PANE_BUTTONS);
    Use(Get("model"), 1);
    Use(Get("key"), 0);
    PointTo(Get("second.magnifier"));
    Wait(3000);
    Shot(dir, "8-zeigen" + end);
    host.now = BTN_HARD;
    SettingsWindowPressed(Made(SPOTLIGHT_2, demo::kHard, KeyAction::Default, Effect::Spotlight));
    Wait(900);
    Shot(dir, "8-gedrueckt" + end);
    host.now = 0;
    Use(Get("key"), 1);
    host.s.keys[0].act[G_NEXT2] = KeyAction::VolumeUp;
    host.s.keys[0].act[G_NEXT_HOLD] = KeyAction::MoveScroll;
    host.s.keys[0].act[G_BACK2] = KeyAction::Custom;
    host.s.keys[0].chord[G_BACK2] = CHORD_CTRL | CHORD_SHIFT | VK_ADD;
    RefreshSettingsWindow();
    Wait(3000);
    PointTo(Get("act.7"));
    Wait(2600);
    Shot(dir, "8-bewegen" + end);
    // The menu itself cannot be drawn without showing it: its entries one below the other.
    FLPopUp* c = (FLPopUp*)Get("act.7");
    NSImage* menu = [NSImage imageWithSize:NSMakeSize(300, 26 * c.numberOfItems) flipped:YES drawingHandler:^(NSRect r) {
      [win.appearance performAsCurrentDrawingAppearance:^{
        [NSColor.windowBackgroundColor setFill];
        NSRectFill(r);
        for (NSInteger i = 0; i < c.numberOfItems; ++i) {
          NSMenuItem* m = [c itemAtIndex:i];
          [m.image drawInRect:NSMakeRect(24, 26 * i + 4, m.image.size.width, m.image.size.height) fromRect:NSZeroRect
                    operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
          [[(m.state ? @"✓      " : @"          ") stringByAppendingFormat:@"          %@", m.title] drawAtPoint:NSMakePoint(8, 26 * i + 5)
              withAttributes:@{NSFontAttributeName : [NSFont menuFontOfSize:13], NSForegroundColorAttributeName : NSColor.labelColor}];
        }
      }];
      return YES;
    }];
    const auto save = [&](NSSize z, const std::string& name, void (^draw)(void)) {
      NSBitmapImageRep* r = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:NSInteger(z.width * 2) pixelsHigh:NSInteger(z.height * 2)
                                                                 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
                                                                colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
      r.size = z;
      NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:r];
      draw();
      NSGraphicsContext.currentContext = nil;
      CHECK([[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[NSString stringWithFormat:@"%s/%s.png", dir, name.c_str()] atomically:YES]);
    };
    save(menu.size, "8-menue" + end, ^{ [menu drawInRect:NSMakeRect(0, 0, menu.size.width, menu.size.height)]; });

    const demo::What all[] = {Made(SPOTLIGHT_2, demo::kHard, KeyAction::Default, Effect::Laser), Made(SPOTLIGHT_1, demo::kLight, KeyAction::Default, Effect::Draw),
                              Made(SPOTLIGHT_2, demo::kLaserHold, KeyAction::Default), Made(SPOTLIGHT_2, G_ACTION2, KeyAction::Breathe),
                              Made(SPOTLIGHT_1, G_NEXT_HOLD, KeyAction::MovePan), Made(SPOTLIGHT_2, G_BACK2, KeyAction::Custom)};
    host.s.ownScreen = 1;
    const NSSize one = NSMakeSize(186, 440);
    const auto all_ = &all[0];
    save(NSMakeSize(one.width * 7, one.height * 6), "8-ablauf" + end, ^{
      [win.appearance performAsCurrentDrawingAppearance:^{
        [NSColor.windowBackgroundColor setFill];
        NSRectFill(NSMakeRect(0, 0, one.width * 7, one.height * 6));
      }];
      for (int i = 0; i < 6; ++i)
        for (int k = 0; k < 7; ++k) @autoreleasepool {
          DemoShow d;
          d.what = all_[i];
          if (d.what.action == KeyAction::Custom) d.what.chord = host.s.keys[0].chord[G_BACK2];
          d.frame = k == 6 ? demo::Still(d.what, host.s) : demo::At(d.what, host.s, demo::Length(d.what, host.s) * (k + 0.75) / 6.5);
          if (!i && Remote().model != d.what.model) Use(Get("model"), 1);
          FLRemote* r = [[FLRemote alloc] initWithFrame:NSMakeRect(0, 0, one.width, one.height)];
          r.host = &host;
          r.model = d.what.model;
          r.appearance = win.appearance;
          [r look];
          r.show = d;
          NSBitmapImageRep* part = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:NSInteger(one.width * 2) pixelsHigh:NSInteger(one.height * 2)
                                                                        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
                                                                       colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
          part.size = one;
          [r cacheDisplayInRect:r.bounds toBitmapImageRep:part];
          [part drawInRect:NSMakeRect(one.width * k, one.height * (5 - i), one.width, one.height) fromRect:NSZeroRect
                 operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
        }
    });
  }
}

int main(int argc, char** argv) {
  setbuf(stdout, nullptr);
  @autoreleasepool {
    char dir[] = "/tmp/freelight-settings-XXXXXX";
    if (!mkdtemp(dir)) return 1;
    setenv("HOME", dir, 1);
    setenv("CFFIXED_USER_HOME", dir, 1);
    mkdir((std::string(dir) + "/Library").c_str(), 0755);
    [NSApplication sharedApplication];
    NSApp.activationPolicy = NSApplicationActivationPolicyProhibited;
    g_german = 1;
    method_setImplementation(class_getInstanceMethod(NSWorkspace.class, @selector(accessibilityDisplayShouldReduceMotion)),
                             imp_implementationWithBlock(^(id) { return BOOL(g_still); }));
    win = MakeSettingsWindow(&host);
    AllControls();
    Buttons();
    SettingsFile();
    Rows();
    Tooltips();
    Dragging();
    OpenMenu();
    Hover();
    MenuHover();
    RealPress();
    Painted();
    OwnKey();
    Keyboard();
    CameFrom();
    VoiceOver();
    Quick();
    Leaks();
    Menu();
    Login();
    Pictures(argc > 1 ? argv[1] : nullptr);
    if (argc > 1) DemoPictures(argv[1]);
    CHECK(!win.visible);
    CloseSettingsWindow();
    Spin();
    [NSFileManager.defaultManager removeItemAtPath:@(dir) error:nil];
  }
  printf("%s (%d failures)\n", g_bad ? "FAILED" : "PASSED", g_bad);
  return g_bad ? 1 : 0;
}
