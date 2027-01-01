// SPDX-License-Identifier: MIT
// What the settings window offers: names, limits and choices, the same words on every desktop.
// Only data, no drawing and no system calls. How it looks is up to ui.cpp (Windows) and
// mac/settings_mac.mm.
#pragma once
#include "settings.h"

#include <utility>

enum Pane { PANE_BUTTONS = 0, PANE_EFFECTS, PANE_POINTER, PANE_TALK, PANE_GENERAL, PANE_HELP, PANE_COUNT };

inline const wchar_t* PaneName(int p) {
  switch (p) {
    case PANE_BUTTONS: return Tr(L"Buttons", L"Tasten");
    case PANE_EFFECTS: return Tr(L"Effects", L"Effekte");
    case PANE_POINTER: return Tr(L"Pointer", L"Zeiger");
    case PANE_TALK: return Tr(L"Talk", L"Vortrag");
    case PANE_GENERAL: return Tr(L"General", L"Allgemein");
    default: return Tr(L"Help", L"Hilfe");
  }
}

// ---------------------------------------------------------------- values as text
inline std::wstring Pct(int v) { return std::to_wstring(v) + Tr(L"%", L" %"); }
inline std::wstring Pxs(int v) { return std::to_wstring(v) + L" px"; }
inline std::wstring ZoomText(int v) {
  return std::to_wstring(v / 10) + Tr(L".", L",") + std::to_wstring(v % 10) + L"×";
}
inline std::wstring RatioText(int v) {
  return std::to_wstring(v / 10) + (v % 10 ? Tr(L".", L",") + std::to_wstring(v % 10) : L"") + L":1";
}
inline std::wstring SpeedText(int v) { return std::to_wstring(v + 1) + Tr(L" of 10", L" von 10"); }
inline std::wstring MinutesText(int v) { return std::to_wstring(v) + Tr(L" min", L" Min."); }
inline std::wstring ReminderText(int v) { return v ? MinutesText(v) : std::wstring(Tr(L"Off", L"Aus")); }

// The slider of the alarm: 0 = off, then every five minutes of the day.
constexpr int kAlarmSteps = 288;
inline int AlarmStep(int minutes) { return minutes < 0 ? 0 : minutes / 5 + 1; }
inline int AlarmFromStep(int v) { return v ? (v - 1) * 5 : -1; }
inline std::wstring AlarmText(int v) {
  if (!v) return Tr(L"Off", L"Aus");
  wchar_t t[8];
  swprintf(t, 8, L"%d:%02d", AlarmFromStep(v) / 60, AlarmFromStep(v) % 60);
  return t;
}

// ---------------------------------------------------------------- sliders, colours, switches
struct SliderOption {
  const wchar_t* label;
  int min, max;
  int Settings::*field;
  std::wstring (*text)(int);
  Effect preview = Effect::None;  // shown on the screen while the slider is dragged
  int step = 0;                   // one press of an arrow key, 0 = a fortieth
};
struct ColorOption {
  const wchar_t* label = L"";
  std::vector<uint32_t> colors;
  uint32_t Settings::*field = nullptr;
};
struct ChoiceOption {
  const wchar_t* label = L"";
  std::vector<std::wstring> names;
  int Settings::*field = nullptr;
};
struct ToggleOption {
  const wchar_t* label;
  const wchar_t* sub;
  bool Settings::*field;
};

inline std::vector<SliderOption> EffectSliders(Effect fx) {
  const SliderOption dim{Tr(L"Dim the rest", L"Umgebung abdunkeln"), 20, 95, &Settings::dimPercent, Pct, fx};
  const SliderOption soft{Tr(L"Soft edge", L"Weicher Rand"), 0, 100, &Settings::softness, Pct, fx};
  switch (fx) {
    case Effect::Spotlight:
      return {{Tr(L"Size", L"Größe"), 80, 500, &Settings::spotRadius, Pxs, fx}, dim, soft};
    case Effect::Magnifier:
      return {{Tr(L"Magnification", L"Vergrößerung"), 15, 50, &Settings::zoomTenths, ZoomText, fx},
              {Tr(L"Lens size", L"Größe der Lupe"), 80, 400, &Settings::lensRadius, Pxs, fx}};
    case Effect::Laser:
      return {{Tr(L"Size", L"Größe"), 6, 30, &Settings::laserSize, Pxs, fx}};
    case Effect::Draw:
      return {{Tr(L"Thickness", L"Strichstärke"), 2, 24, &Settings::penWidth, Pxs}};
    default:
      return {};
  }
}

inline ColorOption EffectColors(Effect fx) {
  if (fx == Effect::Laser)
    return {Tr(L"Colour", L"Farbe"), {0xFF2E2E, 0x2EE65A, 0x2E9BFF, 0xFFD52E, 0xFF2ED5, 0xFFFFFF}, &Settings::laserColor};
  if (fx == Effect::Draw)
    return {Tr(L"Colour", L"Farbe"), {0xFF3B30, 0xFFCC00, 0x34C759, 0x0A84FF, 0xFFFFFF, 0x111111}, &Settings::penColor};
  return {};
}

inline ChoiceOption EffectForms(Effect fx) {
  if (fx != Effect::Spotlight && fx != Effect::Magnifier) return {};
  return {Tr(L"Shape", L"Form"), {Tr(L"Round", L"Rund"), Tr(L"Angular", L"Eckig")},
          fx == Effect::Spotlight ? &Settings::spotForm : &Settings::lensForm};
}

// Only for the angular shape: how wide it is, from a square on.
inline SliderOption FormRatio(Effect fx) {
  return {Tr(L"Width to height", L"Seitenverhältnis"), 10, 40, fx == Effect::Spotlight ? &Settings::spotRatio : &Settings::lensRatio, RatioText, fx, 1};
}
inline bool HasRatio(const Settings& s, Effect fx) {
  const auto field = EffectForms(fx).field;
  return field && s.*field == int(Form::Angular);
}

inline std::vector<ToggleOption> EffectToggles(Effect fx) {
  if (fx == Effect::Magnifier)
    return {{Tr(L"Live picture", L"Livebild"), Tr(L"Videos go on in the lens. Takes more power", L"Videos laufen in der Lupe weiter. Braucht mehr Leistung"),
             &Settings::liveLens}};
  if (fx == Effect::Spotlight)
    return {{Tr(L"Draw the area", L"Bereich aufziehen"),
             Tr(L"Hold the button and drag. It stays until you press again", L"Taste halten und ziehen. Bleibt bis zum nächsten Druck"),
             &Settings::spotDraw}};
  if (fx != Effect::Draw) return {};
  return {{Tr(L"Clear on slide change", L"Beim Folienwechsel löschen"), L"", &Settings::clearInkOnSlide}};
}

inline const wchar_t* EffectNote(const Settings& s, Effect fx) {
  return fx == Effect::Spotlight && s.spotDraw
             ? Tr(L"If a hard press shows the Spotlight, too, only that one draws the area.",
                  L"Zeigt auch der feste Druck Spotlight, zieht nur er den Bereich auf.")
             : L"";
}

inline void ResetEffect(Settings& s, Effect fx) {
  const Settings d;
  for (const SliderOption& o : EffectSliders(fx)) s.*o.field = d.*o.field;
  if (const auto field = EffectColors(fx).field) s.*field = d.*field;
  if (const auto field = EffectForms(fx).field) s.*field = d.*field, s.*FormRatio(fx).field = d.*FormRatio(fx).field;
  for (const ToggleOption& o : EffectToggles(fx)) s.*o.field = d.*o.field;
}

inline SliderOption SpeedSlider() {
  return {Tr(L"Speed", L"Geschwindigkeit"), 0, 9, &Settings::pointerSpeed, SpeedText};
}
inline const wchar_t* SteadyName() { return Tr(L"Stabilizer", L"Stabilisator"); }
inline const wchar_t* SteadySub() { return Tr(L"Calms a trembling hand", L"Beruhigt eine zittrige Hand"); }
inline std::vector<std::wstring> SteadyNames() {
  return {Tr(L"Off", L"Aus"), Tr(L"Light", L"Leicht"), Tr(L"Medium", L"Mittel"), Tr(L"Strong", L"Stark")};
}
inline std::vector<ToggleOption> MovementToggles() {
  return {{Tr(L"Start in the middle of the screen", L"In der Bildschirmmitte beginnen"),
           Tr(L"After a short pause", L"Nach einer kurzen Pause"), &Settings::recenter},
          {Tr(L"Back to the middle on every slide", L"Bei jeder Folie zurück in die Mitte"),
           Tr(L"When you turn the slide with the remote", L"Wenn du mit dem Spotlight weiterblätterst"),
           &Settings::centerOnSlide},
          {Tr(L"Stay on the presentation", L"Auf der Präsentation bleiben"),
           Tr(L"With two screens, while the button is held", L"Bei zwei Bildschirmen, solange die Taste gehalten ist"),
           &Settings::boxIn}};
}
inline std::vector<ToggleOption> RunningToggles() {
  return {{Tr(L"Hide the pointer", L"Mauszeiger ausblenden"),
           Tr(L"The effect shows where you point", L"Der Effekt zeigt, wohin du zeigst"), &Settings::hideCursor},
          {Tr(L"Leave the effect on after letting go", L"Effekt nach dem Loslassen stehen lassen"),
           Tr(L"A short press or the next slide ends it", L"Kurzer Druck oder die nächste Folie beendet ihn"),
           &Settings::freeze}};
}

inline ToggleOption TimerToggle() {
  return {Tr(L"Start with the first Next", L"Mit dem ersten „Weiter“ starten"),
          Tr(L"As soon as a presentation is running", L"Sobald eine Präsentation läuft"), &Settings::timerOn};
}
inline std::vector<SliderOption> TimerSliders() {
  return {{Tr(L"Length of the talk", L"Länge des Vortrags"), 1, 120, &Settings::talkMinutes, MinutesText, Effect::None, 1},
          {Tr(L"First reminder", L"Erste Erinnerung vorher"), 0, 30, &Settings::remind1, ReminderText},
          {Tr(L"Second reminder", L"Zweite Erinnerung vorher"), 0, 30, &Settings::remind2, ReminderText}};
}

inline SliderOption StrengthSlider() {
  return {Tr(L"Strength", L"Stärke"), 0, 100, &Settings::hapticStrength, Pct};
}
inline ToggleOption BatteryToggle() {
  return {Tr(L"Battery alarm", L"Akku-Alarm"),
          Tr(L"Vibrates three times below 15%", L"Vibriert dreimal, sobald unter 15 % übrig sind"),
          &Settings::batteryAlarm};
}
inline ToggleOption PauseToggle() {
  return {Tr(L"Pause effects", L"Effekte pausieren"),
          Tr(L"The remote then works as if Freelight was not running",
             L"Der Spotlight verhält sich dann wie ohne Freelight"), &Settings::paused};
}

// The settings as a file, for another computer: see Settings::Export.
inline const wchar_t* FileName() { return Tr(L"Settings as a file", L"Einstellungen als Datei"); }
inline const wchar_t* FileSub() {
  return Tr(L"For another computer. Loading replaces yours", L"Für einen anderen Rechner. Laden ersetzt deine jetzigen");
}
inline const wchar_t* FileSave() { return Tr(L"Save…", L"Sichern …"); }
inline const wchar_t* FileLoad() { return Tr(L"Load…", L"Laden …"); }
inline const wchar_t* FileSaveTitle() { return Tr(L"Save the settings", L"Einstellungen sichern"); }
inline const wchar_t* FileLoadTitle() { return Tr(L"Load settings", L"Einstellungen laden"); }
inline const wchar_t* FileKind() { return Tr(L"Settings of Freelight", L"Freelight-Einstellungen"); }
inline const wchar_t* FileProposal() { return Tr(L"Freelight settings.ini", L"Freelight-Einstellungen.ini"); }
// What to say afterwards: a headline and a line below it.
struct FileMessage {
  const wchar_t *title, *text;
  bool good;
};
inline FileMessage FileNotSaved() {
  return {Tr(L"The settings could not be saved", L"Die Einstellungen ließen sich nicht sichern"),
          Tr(L"Choose another folder, or look whether there is room left.", L"Wähle einen anderen Ordner oder sieh nach, ob noch Platz ist."), false};
}
inline FileMessage FileNotLoaded() {
  return {Tr(L"These are no settings of Freelight", L"Das sind keine Einstellungen von Freelight"),
          Tr(L"Choose a file that Freelight has saved. Nothing has changed.", L"Wähle eine Datei, die Freelight gesichert hat. Es hat sich nichts geändert."),
          false};
}
inline FileMessage FileLoaded() {
  return {Tr(L"Settings loaded", L"Einstellungen geladen"),
          Tr(L"Buttons, effects and everything else are now as in the file.", L"Tasten, Effekte und alles andere sind jetzt wie in der Datei."), true};
}

inline std::vector<std::wstring> PressureNames() {
  return {Tr(L"Lightest", L"Sehr leicht"), Tr(L"Soft", L"Leicht"), Tr(L"Medium", L"Mittel"), Tr(L"Firm", L"Fest")};
}
inline std::vector<std::wstring> VibrateNames() {
  return {Tr(L"Never", L"Nie"), Tr(L"On hard press", L"Bei festem Druck"), Tr(L"On every press", L"Bei jedem Druck")};
}
// The Spotlight 2's strength. Reminders and alarms always get all it has, see Presenter::StepAlarm.
inline std::vector<std::wstring> StepNames() {
  return {Tr(L"Low", L"Niedrig"), Tr(L"Medium", L"Mittel"), Tr(L"High", L"Hoch")};
}
inline const wchar_t* StepSub(bool single) {
  return single ? Tr(L"Reminders are always strong", L"Erinnerungen sind immer stark")
                : Tr(L"Spotlight 2, reminders always strong", L"Spotlight 2, Erinnerungen immer stark");
}
inline std::vector<std::wstring> OwnScreenNames() {
  return {Tr(L"Nothing", L"Nichts"), Tr(L"Timer", L"Timer"), Tr(L"Time of day", L"Uhrzeit")};
}

// ---------------------------------------------------------------- tooltips
// Only what is not written beside it anyway, or nothing. At most 75 characters and no full stop, as Apple advises.
inline const wchar_t* TipOf(int Settings::*f) {
  if (f == &Settings::spotRatio || f == &Settings::lensRatio)
    return Tr(L"Makes the shape wider, its area stays the same", L"Macht die Form breiter, die Fläche bleibt gleich");
  if (f == &Settings::pointerSpeed)
    return Tr(L"Only for the remote, not for your mouse", L"Gilt nur für den Spotlight, nicht für deine Maus");
  if (f == &Settings::steady)
    return Tr(L"The stronger, the calmer, but the pointer follows a little later",
              L"Je stärker, desto ruhiger, aber der Zeiger folgt etwas später");
  if (f == &Settings::remind1 || f == &Settings::remind2)
    return Tr(L"Vibrates this long before the end of the talk", L"Vibriert so lange vor dem Ende des Vortrags");
  if (f == &Settings::pressure)
    return Tr(L"The lighter, the sooner a press counts as hard", L"Je leichter, desto eher zählt ein Druck als fest");
  return L"";
}
inline const wchar_t* TipOf(bool Settings::*f) {
  return f == &Settings::clearInkOnSlide
             ? Tr(L"When off, the drawing stays on the next slide, too", L"Ausgeschaltet bleibt die Zeichnung auch auf der nächsten Folie")
             : L"";
}
// On the page of the effects. Where a button gets one, its demo says it.
inline const wchar_t* TipOf(Effect e) {
  switch (e) {
    case Effect::Spotlight: return Tr(L"Highlights one area and dims the rest", L"Hebt eine Stelle hervor und dunkelt den Rest ab");
    case Effect::Magnifier: return Tr(L"Enlarges what you point at", L"Vergrößert, worauf du zeigst");
    case Effect::Laser: return Tr(L"Shows a dot on the screen, not the real laser", L"Zeigt einen Punkt auf dem Bildschirm, nicht den echten Laser");
    case Effect::Draw: return Tr(L"Draws on the screen while you hold the button", L"Zeichnet auf den Bildschirm, solange du die Taste hältst");
    default: return L"";
  }
}
inline const wchar_t* VibrateTip() {
  return Tr(L"Reminders and alarms always vibrate, even with “Never”", L"Erinnerungen und Alarme vibrieren immer, auch bei „Nie“");
}
inline const wchar_t* ModelTip() { return Tr(L"Chooses which remote you set up here", L"Wählt aus, welchen Spotlight du hier einstellst"); }
inline const wchar_t* RemoteTip() { return Tr(L"Click a button to set it up", L"Klick auf eine Taste, um sie einzustellen"); }
// esc: false where Freelight does not hear of it.
inline const wchar_t* TryTip(bool esc = true) {
  return esc ? Tr(L"Press again, or Esc, to end it", L"Nochmal drücken oder Esc beendet es")
             : Tr(L"Press again to end it", L"Nochmal drücken beendet es");
}
inline const wchar_t* ResetEffectTip() { return Tr(L"Puts only this effect back to its defaults", L"Setzt nur diesen Effekt auf die Standardwerte"); }
inline const wchar_t* TimerTip(bool running) {
  return running ? L"" : Tr(L"Counts down the length of the talk from now on", L"Zählt die Länge des Vortrags ab jetzt herunter");
}
inline const wchar_t* FileSaveTip() { return Tr(L"Keeps a copy of your settings in a file", L"Legt eine Kopie deiner Einstellungen als Datei ab"); }
inline const wchar_t* FileLoadTip() { return Tr(L"Takes over the settings from a saved file", L"Übernimmt die Einstellungen aus einer gesicherten Datei"); }
inline const wchar_t* FactoryTip() { return Tr(L"Asks once more before anything is lost", L"Fragt noch einmal nach, bevor etwas verloren geht"); }

inline const wchar_t* ColorName(uint32_t rgb) {
  switch (rgb) {
    case 0xFF2E2E: case 0xFF3B30: return Tr(L"Red", L"Rot");
    case 0x2EE65A: case 0x34C759: return Tr(L"Green", L"Grün");
    case 0x2E9BFF: case 0x0A84FF: return Tr(L"Blue", L"Blau");
    case 0xFFD52E: case 0xFFCC00: return Tr(L"Yellow", L"Gelb");
    case 0xFF2ED5: return L"Pink";
    case 0xFFFFFF: return Tr(L"White", L"Weiß");
    case 0x111111: return Tr(L"Black", L"Schwarz");
    default: return L"";
  }
}

// ---------------------------------------------------------------- buttons
// In the order in which they are offered. "Nothing" is only a choice for a button.
inline const std::vector<Effect>& EffectChoices(bool withNone) {
  static const std::vector<Effect> all = {Effect::Spotlight, Effect::Magnifier, Effect::Laser, Effect::Draw, Effect::None};
  static const std::vector<Effect> some(all.begin(), all.end() - 1);
  return withNone ? all : some;
}

inline std::vector<KeyAction> ActionChoices(Gesture g, KeyAction now) {
  std::vector<KeyAction> out;
  for (int i = 0; i < int(KeyAction::Count); ++i)
    if (ActionOffered(g, KeyAction(i)) || now == KeyAction(i)) out.push_back(KeyAction(i));
  return out;
}
// Related actions stand together in the menu, with a line between the groups.
inline int ActionGroup(KeyAction a) {
  return a <= KeyAction::MouseClick ? 0 : a <= KeyAction::HoldDraw ? 1 : a <= KeyAction::EndShow ? 2
         : a <= KeyAction::Breathe ? 3 : a <= KeyAction::PlayPause ? 4 : a <= KeyAction::MovePan ? 5 : 6;
}

inline const wchar_t* GestureName(Gesture g) {
  switch (g) {
    case G_TAP: return Tr(L"highlight, short", L"Highlight kurz");
    case G_TAP2: return Tr(L"highlight, twice", L"Highlight doppelt");
    case G_BACK: return Tr(L"back, short", L"Zurück kurz");
    case G_BACK2: return Tr(L"back, twice", L"Zurück doppelt");
    case G_BACK_HOLD: return Tr(L"back, held", L"Zurück halten");
    case G_NEXT: return Tr(L"next, short", L"Weiter kurz");
    case G_NEXT2: return Tr(L"next, twice", L"Weiter doppelt");
    case G_NEXT_HOLD: return Tr(L"next, held", L"Weiter halten");
    case G_ACTION: return Tr(L"action, short", L"Action kurz");
    default: return Tr(L"action, twice", L"Action doppelt");
  }
}

// Below the presses of the highlight button, or of back and next: what to know about the choice.
inline const wchar_t* HighlightNote(const KeyPrefs& k, bool one) {
  if (HoldEffect(k.act[G_TAP2]) != Effect::None)
    return Tr(L"Changes what holding shows. Double-press again to go back.",
              L"Wechselt, was Halten zeigt. Nochmal doppelt drücken: zurück.");
  if (one && k.act[G_TAP2] != KeyAction::Default && k.act[G_TAP] != KeyAction::Nothing)
    return Tr(L"A single press then takes effect a little later.", L"Kurzes Drücken wirkt dann einen Moment später.");
  return L"";
}
inline const wchar_t* PagingNote(const KeyPrefs& k) {
  return k.act[G_BACK2] != KeyAction::Default || k.act[G_NEXT2] != KeyAction::Default
             ? Tr(L"Paging quickly also counts as a double press.",
                  L"Auch schnelles Blättern zählt als doppelt gedrückt.")
             : L"";
}

// Which buttons show this effect. only: the one remote that is connected, or -1.
inline std::wstring EffectUse(const Settings& s, Effect fx, int only) {
  std::wstring used;
  for (int m : {int(SPOTLIGHT_2), int(SPOTLIGHT_1)}) {
    const KeyPrefs& k = s.keys[m];
    const bool first = m == SPOTLIGHT_1;
    if (only >= 0 && m != only) continue;
    auto use = [&](const wchar_t* how) {
      used += (used.empty() ? L"" : L", ") + std::wstring(only >= 0 ? L"" : first ? L"Spotlight 1 " : L"Spotlight 2 ") + how;
    };
    if (k.light == fx) use(first ? Tr(L"held", L"halten") : Tr(L"held lightly", L"leicht halten"));
    if (k.second == fx && !first) use(Tr(L"pressed hard", L"fest drücken"));
    for (int g = 0; g < (first ? int(G_ACTION) : int(G_COUNT)); ++g)
      if (HoldEffect(k.act[g]) == fx) {
        use(GestureName(Gesture(g)));
        break;
      }
  }
  if (used.empty()) used = Tr(L"not on a button yet", L"liegt noch auf keiner Taste");
  return used;
}

// Everything the buttons of one remote do, for the Help page. text: how an action is written.
// esc: false where Freelight does not hear of it.
inline std::vector<std::pair<std::wstring, std::wstring>> ButtonList(const KeyPrefs& keys, bool one,
                                                                     std::wstring (*text)(const KeyPrefs&, Gesture), bool esc = true) {
  std::vector<std::pair<std::wstring, std::wstring>> out;
  auto shows = [](Effect e) -> std::wstring { return e == Effect::None ? Tr(L"Nothing", L"Nichts") : EffectName(e); };
  out.push_back({one ? Tr(L"Hold highlight", L"Highlight halten") : Tr(L"Hold highlight lightly", L"Highlight leicht halten"),
                 shows(keys.light)});
  if (!one) out.push_back({Tr(L"Press highlight hard", L"Highlight fest drücken"), shows(keys.second)});
  for (int g = 0; g < (one ? int(G_ACTION) : int(G_COUNT)); ++g) {
    std::wstring name = GestureName(Gesture(g));
    name[0] = wchar_t(towupper(name[0]));
    if (IsShortPress(g) || keys.act[g] != KeyAction::Default) out.push_back({name, text(keys, Gesture(g))});
  }
  if (!one)
    out.push_back({Tr(L"Action, held", L"Action halten"),
                   Tr(L"Real laser. Never point it at eyes.", L"Echter Laser. Nie auf Augen richten.")});
  if (esc)
    out.push_back({Tr(L"Esc on the keyboard", L"Esc auf der Tastatur"),
                   Tr(L"Ends the effect, clears the drawing", L"Beendet den Effekt, löscht die Zeichnung")});
  return out;
}

// What is pressed right now (RemoteButtons), or null.
inline const wchar_t* PressedName(LPARAM now, bool one) {
  if (now & BTN_HARD) return Tr(L"Hard press", L"Fester Druck");
  if (now & BTN_SOFT) return one ? Tr(L"Hold", L"Halten") : Tr(L"Light press", L"Leichter Druck");
  if (now & (BTN_TAP | BTN_DOUBLETAP)) return Tr(L"Short press", L"Kurzer Druck");
  if (now & (BTN_BACK | BTN_BACK_HOLD)) return Tr(L"Back", L"Zurück");
  if (now & (BTN_NEXT | BTN_NEXT_HOLD)) return Tr(L"Next", L"Weiter");
  if (!one && now & (BTN_ACTION | BTN_ACTION_SHORT)) return L"Action";
  return nullptr;
}
