// SPDX-License-Identifier: MIT
#include "menu_mac.h"

#import "settings_views.h"

@interface FLMenuAction : NSObject
@property(nonatomic) std::function<void()> what;
- (void)run:(id)sender;
@end
@implementation FLMenuAction
- (void)run:(id)sender {
  // After the menu has closed: what follows may open a window or end the app.
  const std::function<void()> f = self.what;
  dispatch_async(dispatch_get_main_queue(), ^{
    f();
  });
}
@end

namespace {
NSMenuItem* Add(NSMenu* m, const std::wstring& text, std::function<void()> what, bool checked = false, NSString* key = @"") {
  NSMenuItem* i = [m addItemWithTitle:Ns(text) action:nil keyEquivalent:key];
  i.state = checked ? NSControlStateValueOn : NSControlStateValueOff;
  i.enabled = bool(what);
  if (!what) return i;
  FLMenuAction* a = [[FLMenuAction alloc] init];
  a.what = std::move(what);
  i.target = a;
  i.action = @selector(run:);
  i.representedObject = a;  // an item does not keep its target
  return i;
}
void Line(NSMenu* m) { [m addItem:NSMenuItem.separatorItem]; }

// A menu is as wide as its longest line, so a text goes over several.
void AddText(NSMenu* m, const std::wstring& text) {
  constexpr size_t kMost = 50;
  for (size_t at = 0; at < text.size();) {
    size_t end = std::min(text.find(L'\n', at), text.size());
    if (end - at > kMost)
      if (const size_t gap = text.rfind(L' ', at + kMost); gap != std::wstring::npos && gap > at) end = gap;
    Add(m, text.substr(at, end - at), nullptr);
    at = end + 1;
  }
}

// The same menu as on Windows: what holding or pressing the highlight button shows.
void EffectMenu(NSMenu* m, MacUiHost* h, const std::wstring& title, Effect* field) {
  NSMenu* sub = [[NSMenu alloc] init];
  sub.autoenablesItems = NO;
  for (Effect e : {Effect::Spotlight, Effect::Squarelight, Effect::Magnifier, Effect::Laser, Effect::Draw, Effect::None})
    Add(sub, EffectName(e), [h, field, e] {
      *field = e;
      h->PrefsChanged();
    }, *field == e);
  [m addItemWithTitle:Ns(title) action:nil keyEquivalent:@""].submenu = sub;
}
}  // namespace

void FillMenu(NSMenu* m, MacUiHost* h) {
  [m removeAllItems];
  m.autoenablesItems = NO;
  Settings& s = h->Prefs();
  Add(m, h->StatusLine(), nullptr);
  AddText(m, h->Message());

  const bool input = h->Allowed(MacPermission::InputMonitoring), send = h->Allowed(MacPermission::Accessibility), again = h->NeedsRestart();
  const bool screen = h->Allowed(MacPermission::ScreenRecording) || !WantsMagnifier(h);
  const auto missing = [&](MacPermission p, const wchar_t* why) {
    const std::wstring name = PermissionName(p);
    AddText(m, Tr(L"Missing: ", L"Fehlt: ") + name + L" " + why);
    Add(m, Tr(L"Allow ", L"") + name + Tr(L"…", L" erlauben …"), [h, p] { h->OpenPermission(p); });
  };
  if (!input || !send || !screen || again) {
    Line(m);
    if (!input) missing(MacPermission::InputMonitoring, Tr(L"(sees the remote)", L"(sieht den Spotlight)"));
    if (!send) missing(MacPermission::Accessibility, Tr(L"(presses keys and clicks)", L"(drückt Tasten und klickt)"));
    if (!screen) missing(MacPermission::ScreenRecording, Tr(L"(only for the magnifier)", L"(nur für die Lupe)"));
    // macOS tells some programs only after a new start that they were allowed something. What to do when
    // the switch is on and it still does not work is in the settings window.
    Add(m, again ? Tr(L"Allowed, but Freelight has to be started again", L"Erlaubt, aber Freelight muss neu gestartet werden")
                 : Tr(L"Already allowed? Then start Freelight again", L"Schon erlaubt? Dann Freelight neu starten"), nullptr);
    Add(m, Tr(L"Start Freelight again", L"Freelight neu starten"), [h] { h->Restart(); });
  }

  Line(m);
  const bool one = h->RemoteConnected(SPOTLIGHT_1), two = h->RemoteConnected(SPOTLIGHT_2) || !one;
  const std::wstring p1 = one && two ? L"Spotlight 1: " : L"", p2 = one && two ? L"Spotlight 2: " : L"";
  if (two) {
    EffectMenu(m, h, p2 + Tr(L"Hold lightly", L"Leicht halten"), &s.keys[SPOTLIGHT_2].light);
    EffectMenu(m, h, p2 + Tr(L"Press hard", L"Fest drücken"), &s.keys[SPOTLIGHT_2].second);
  }
  if (one) EffectMenu(m, h, p1 + Tr(L"Hold", L"Halten"), &s.keys[SPOTLIGHT_1].light);
  if (s.laserKnown)
    Add(m, Tr(L"Real laser", L"Echter Laser"), [h] {
      Settings& p = h->Prefs();
      p.physicalLaser = !p.physicalLaser;
      h->PrefsChanged();
    }, s.physicalLaser);

  Line(m);
  Add(m, Tr(L"Clear drawing", L"Zeichnung löschen"), h->HasInk() ? std::function<void()>([h] { h->ClearInk(); }) : nullptr);
  Add(m, h->TimerRunning() ? Tr(L"Stop the timer (", L"Timer stoppen (") + h->TimerLine() + L")" : std::wstring(Tr(L"Start the timer", L"Timer starten")),
      [h] { h->ToggleTimer(); });
  Add(m, Tr(L"Breathing exercise", L"Durchatmen"), [h] { h->ToggleBreath(); }, h->BreathMs() >= 0);
  Add(m, Tr(L"Pause effects", L"Effekte pausieren"), [h] { h->TogglePause(); }, s.paused);

  Line(m);
  Add(m, Tr(L"Settings…", L"Einstellungen …"), [h] { ShowSettingsWindow(h); }, false, @",");
  Add(m, Tr(L"Start at login", L"Beim Anmelden starten"), [h] {
    h->SetAutostartPref(!h->Autostart());
    RefreshSettingsWindow();
  }, h->Autostart());

  Line(m);
  Add(m, Tr(L"Quit Freelight", L"Freelight beenden"), [h] { h->Quit(); }, false, @"q");
}

// The shape of tools/make_icons.py. The arrow is cut out, so that it shows on a light and a dark menu bar.
NSImage* MenuBarIcon() {
  NSImage* icon = [NSImage imageWithSize:NSMakeSize(18, 18) flipped:NO drawingHandler:^BOOL(NSRect r) {
    [NSColor.blackColor setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSInsetRect(r, 1, 1)] fill];
    const CGFloat s = 16, cx = 1 + s * .53, cy = 9, dx = s * .115, dy = s * .2;
    NSBezierPath* arrow = [NSBezierPath bezierPath];
    [arrow moveToPoint:NSMakePoint(cx - dx, cy + dy)];
    [arrow lineToPoint:NSMakePoint(cx + dx, cy)];
    [arrow lineToPoint:NSMakePoint(cx - dx, cy - dy)];
    arrow.lineWidth = s * .14;
    arrow.lineCapStyle = NSLineCapStyleRound;
    arrow.lineJoinStyle = NSLineJoinStyleRound;
    NSGraphicsContext.currentContext.compositingOperation = NSCompositingOperationClear;
    [arrow stroke];
    return YES;
  }];
  icon.accessibilityDescription = @"Freelight";
  return icon;
}
