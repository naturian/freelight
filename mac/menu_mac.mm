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
  if (const std::wstring t = h->Message(); !t.empty()) Add(m, t, nullptr);

  const bool input = h->Allowed(MacPermission::InputMonitoring), send = h->Allowed(MacPermission::Accessibility), again = h->NeedsRestart();
  const bool screen = h->Allowed(MacPermission::ScreenRecording) || !WantsMagnifier(h);
  if (!input || !send || !screen || again) {
    Line(m);
    if (!input) {
      Add(m, Tr(L"Missing: Input Monitoring (sees the remote)", L"Fehlt: Eingabeüberwachung (sieht den Spotlight)"), nullptr);
      Add(m, Tr(L"Allow Input Monitoring…", L"Eingabeüberwachung erlauben …"), [h] { h->OpenPermission(MacPermission::InputMonitoring); });
    }
    if (!send) {
      Add(m, Tr(L"Missing: Accessibility (presses keys and clicks)", L"Fehlt: Bedienungshilfen (drückt Tasten und klickt)"), nullptr);
      Add(m, Tr(L"Allow Accessibility…", L"Bedienungshilfen erlauben …"), [h] { h->OpenPermission(MacPermission::Accessibility); });
    }
    if (!screen) {
      Add(m, Tr(L"Missing: Screen Recording (only for the magnifier)", L"Fehlt: Bildschirmaufnahme (nur für die Lupe)"), nullptr);
      Add(m, Tr(L"Allow Screen Recording…", L"Bildschirmaufnahme erlauben …"), [h] { h->OpenPermission(MacPermission::ScreenRecording); });
    }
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
