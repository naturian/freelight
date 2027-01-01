// SPDX-License-Identifier: MIT
#include "settings.h"

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>

#include <climits>
#include <cstdlib>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

static const char* kEffectKeys[] = {"none", "spotlight", "magnifier", "laser", "draw"};
static const wchar_t* kEffectNames[] = {L"Nothing", L"Spotlight", L"Magnifier",
                                        L"Laser dot", L"Draw"};
static const wchar_t* kEffectNamesDe[] = {L"Nichts", L"Spotlight", L"Lupe",
                                          L"Laserpunkt", L"Stift"};

// Up to 1.1 the rectangle was an effect of its own. Now it is a shape of the spotlight.
static const char* kSquarelight = "squarelight";

const wchar_t* EffectName(Effect e) {
  int i = int(e);
  return (i >= 0 && i < int(Effect::Count)) ? Tr(kEffectNames[i], kEffectNamesDe[i]) : L"?";
}
static const char* kActionKeys[] = {"default", "nothing", "click", "spotlight", "magnifier",
                                    "laser", "draw", "previousslide", "nextslide", "firstslide",
                                    "lastslide", "startshow", "continueshow", "endshow", "black",
                                    "white", "nexteffect", "cleardrawing", "restarttimer", "breathe", "volumeup", "volumedown",
                                    "mute", "playpause", "pageback", "pageforward", "movescroll", "movevolume",
                                    "movepan", "custom"};
static_assert(sizeof kActionKeys / sizeof kActionKeys[0] == size_t(KeyAction::Count), "");
static const wchar_t* kGestureKeys[] = {L"Tap", L"TapDouble", L"Back", L"BackDouble", L"BackHold",
                                        L"Next", L"NextDouble", L"NextHold", L"Action", L"ActionDouble"};
static_assert(sizeof kGestureKeys / sizeof kGestureKeys[0] == size_t(G_COUNT), "");

const wchar_t* ActionLabel(Gesture g, KeyAction a) {
  switch (a) {
    case KeyAction::Default:
      switch (g) {
        case G_TAP: return Tr(L"Mouse click", L"Mausklick");
        case G_BACK: return Tr(L"Previous slide", L"Vorherige Folie");
        case G_NEXT: return Tr(L"Next slide", L"Nächste Folie");
        case G_ACTION: return Tr(L"Start or end the show", L"Präsentation an/aus");
        default: return Tr(L"Nothing", L"Nichts");
      }
    case KeyAction::Nothing: return Tr(L"Nothing", L"Nichts");
    case KeyAction::MouseClick: return Tr(L"Mouse click", L"Mausklick");
    case KeyAction::HoldSpotlight: return Tr(L"Hold effect: Spotlight", L"Halte-Effekt: Spotlight");
    case KeyAction::HoldMagnifier: return Tr(L"Hold effect: Magnifier", L"Halte-Effekt: Lupe");
    case KeyAction::HoldLaser: return Tr(L"Hold effect: Laser dot", L"Halte-Effekt: Laserpunkt");
    case KeyAction::HoldDraw: return Tr(L"Hold effect: Draw", L"Halte-Effekt: Stift");
    case KeyAction::PreviousSlide: return Tr(L"Previous slide", L"Vorherige Folie");
    case KeyAction::NextSlide: return Tr(L"Next slide", L"Nächste Folie");
    case KeyAction::FirstSlide: return Tr(L"First slide", L"Erste Folie");
    case KeyAction::LastSlide: return Tr(L"Last slide", L"Letzte Folie");
    case KeyAction::StartShow: return Tr(L"Start from the beginning", L"Von vorn starten");
    case KeyAction::ContinueShow: return Tr(L"Start from this slide", L"Ab dieser Folie starten");
    case KeyAction::EndShow: return Tr(L"End the presentation", L"Präsentation beenden");
    case KeyAction::BlackScreen: return Tr(L"Black screen", L"Schwarzbild");
    case KeyAction::WhiteScreen: return Tr(L"White screen", L"Weißbild");
    case KeyAction::NextEffect: return Tr(L"Next hold effect", L"Nächster Halte-Effekt");
    case KeyAction::ClearDrawing: return Tr(L"Clear drawing", L"Zeichnung löschen");
    case KeyAction::RestartTimer: return Tr(L"Restart the timer", L"Timer neu starten");
    case KeyAction::Breathe: return Tr(L"Breathing exercise", L"Durchatmen");
    case KeyAction::VolumeUp: return Tr(L"Volume up", L"Lauter");
    case KeyAction::VolumeDown: return Tr(L"Volume down", L"Leiser");
    case KeyAction::Mute: return Tr(L"Mute", L"Ton aus/an");
    case KeyAction::PlayPause: return Tr(L"Play or pause", L"Wiedergabe/Pause");
    case KeyAction::PageBack: return Tr(L"Keep paging back", L"Schnell zurückblättern");
    case KeyAction::PageForward: return Tr(L"Keep paging on", L"Schnell weiterblättern");
    case KeyAction::MoveScroll: return Tr(L"Move to scroll", L"Bewegen: Scrollen");
    case KeyAction::MoveVolume: return Tr(L"Move for volume", L"Bewegen: Lautstärke");
    case KeyAction::MovePan: return Tr(L"Move to pan", L"Bewegen: Schwenken");
    case KeyAction::Custom: return Tr(L"Own key…", L"Eigene Taste …");
    default: return L"?";
  }
}
// The name of a key, in the interface language.
static std::wstring KeyName(UINT vk) {
  switch (vk) {
    case VK_VOLUME_MUTE: return Tr(L"Mute", L"Ton aus");
    case VK_VOLUME_DOWN: return Tr(L"Volume down", L"Leiser");
    case VK_VOLUME_UP: return Tr(L"Volume up", L"Lauter");
  }
#ifdef _WIN32
  LONG scan = LONG(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC)) << 16;
  if (IsExtendedKey(WORD(vk))) scan |= 1 << 24;
  wchar_t name[64] = {};
  if (scan && GetKeyNameTextW(scan, name, 64) > 0) return name;
#else
  switch (vk) {
    case VK_BACK: return Tr(L"Backspace", L"Rücktaste");
    case VK_TAB: return L"Tab";
    case VK_RETURN: return Tr(L"Enter", L"Eingabe");
    case VK_ESCAPE: return L"Esc";
    case VK_SPACE: return Tr(L"Space", L"Leertaste");
    case VK_PRIOR: return Tr(L"Page Up", L"Bild auf");
    case VK_NEXT: return Tr(L"Page Down", L"Bild ab");
    case VK_END: return Tr(L"End", L"Ende");
    case VK_HOME: return Tr(L"Home", L"Pos 1");
    case VK_LEFT: return Tr(L"Left", L"Links");
    case VK_UP: return Tr(L"Up", L"Oben");
    case VK_RIGHT: return Tr(L"Right", L"Rechts");
    case VK_DOWN: return Tr(L"Down", L"Unten");
    case VK_SNAPSHOT: return Tr(L"Print Screen", L"Druck");
    case VK_INSERT: return Tr(L"Insert", L"Einfg");
    case VK_DELETE: return Tr(L"Delete", L"Entf");
  }
  if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return std::wstring(1, wchar_t(vk));
  if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
#endif
  return Tr(L"Key ", L"Taste ") + std::to_wstring(vk);
}

std::wstring ChordName(uint16_t chord) {
  std::wstring t;
  if (chord & CHORD_CTRL) t += Tr(L"Ctrl + ", L"Strg + ");
  if (chord & CHORD_ALT) t += L"Alt + ";
  if (chord & CHORD_SHIFT) t += Tr(L"Shift + ", L"Umschalt + ");
  return t + KeyName(chord & 0xFF);
}

std::wstring ActionText(const KeyPrefs& k, Gesture g) {
  return k.act[g] == KeyAction::Custom ? ChordName(k.chord[g]) : ActionLabel(g, k.act[g]);
}

bool ActionOffered(Gesture g, KeyAction a) {
  switch (a) {
    case KeyAction::Nothing: return IsShortPress(g);  // elsewhere Default already is "nothing"
    case KeyAction::MouseClick: return g != G_TAP;
    case KeyAction::PreviousSlide: return g != G_BACK;
    case KeyAction::NextSlide: return g != G_NEXT;
    case KeyAction::PageBack:
    case KeyAction::PageForward:
    case KeyAction::MoveScroll:
    case KeyAction::MoveVolume:
    case KeyAction::MovePan: return IsHold(g);
    default: return true;
  }
}
const char* EffectKey(Effect e) {
  int i = int(e);
  return (i >= 0 && i < int(Effect::Count)) ? kEffectKeys[i] : "none";
}
Effect EffectFromKey(const std::string& s, Effect fallback) {
  for (int i = 0; i < int(Effect::Count); ++i)
    if (_stricmp(s.c_str(), kEffectKeys[i]) == 0) return Effect(i);
  return _stricmp(s.c_str(), kSquarelight) == 0 ? Effect::Spotlight : fallback;
}

#ifdef _WIN32
std::wstring Settings::Path() { return AppDataDir(true) + L"\\settings.ini"; }
#else
std::wstring Settings::Path() { return AppDataDir(true) + L"/settings.ini"; }
#endif

static int GetInt(const wchar_t* sec, const wchar_t* key, int def, const std::wstring& path) {
  return int(GetPrivateProfileIntW(sec, key, def, path.c_str()));
}
static std::string GetStr(const wchar_t* sec, const wchar_t* key, const char* def,
                          const std::wstring& path) {
  wchar_t buf[256];
  GetPrivateProfileStringW(sec, key, Widen(def).c_str(), buf, 256, path.c_str());
  return Narrow(buf);
}
static uint32_t GetColor(const wchar_t* sec, const wchar_t* key, uint32_t def,
                         const std::wstring& path) {
  char d[16];
  snprintf(d, sizeof d, "%06X", unsigned(def));
  std::string s = GetStr(sec, key, d, path);
  if (!s.empty() && s[0] == '#') s.erase(0, 1);
  char* end = nullptr;
  unsigned long v = strtoul(s.c_str(), &end, 16);
  return (end && *end == 0 && s.size() == 6) ? uint32_t(v) : def;
}
static bool g_allWritten = true;  // since somebody set it
static void Put(const wchar_t* sec, const wchar_t* key, const wchar_t* v, const wchar_t* path) {
  if (!WritePrivateProfileStringW(sec, key, v, path)) g_allWritten = false;
}
static void PutInt(const wchar_t* sec, const wchar_t* key, int v, const std::wstring& path) {
  Put(sec, key, std::to_wstring(v).c_str(), path.c_str());
}
static void PutStr(const wchar_t* sec, const wchar_t* key, const std::string& v,
                   const std::wstring& path) {
  Put(sec, key, Widen(v).c_str(), path.c_str());
}
static void PutColor(const wchar_t* sec, const wchar_t* key, uint32_t v, const std::wstring& path) {
  wchar_t b[16];
  swprintf(b, 16, L"#%06X", unsigned(v & 0xFFFFFF));
  Put(sec, key, b, path.c_str());
}

void Settings::LoadFrom(const std::wstring& p) {
  Settings d;  // defaults
  static const wchar_t* sections[] = {L"Buttons", L"Spotlight1"};
  bool square = false, both = false;  // a remote had the squarelight, or that and the spotlight
  for (int m = 0; m < MODEL_COUNT; ++m) {
    const wchar_t* sec = sections[m];
    KeyPrefs& k = keys[m];
    bool had = false;
    const auto old = [&had](const std::string& v) {
      const bool is = _stricmp(v.c_str(), kSquarelight) == 0;
      had |= is;
      return is;
    };
    bool spot = false;
    const KeyPrefs& dk = d.keys[m];
    auto action = [&](const wchar_t* key, KeyAction fallback) {
      const std::string v = GetStr(sec, key, "", p);
      for (int i = 0; i < int(KeyAction::Count); ++i)
        if (_stricmp(v.c_str(), kActionKeys[i]) == 0) {
          spot |= KeyAction(i) == KeyAction::HoldSpotlight;
          return KeyAction(i);
        }
      return old(v) ? KeyAction::HoldSpotlight : fallback;
    };
    const auto effect = [&](const wchar_t* key, Effect fallback) {
      const std::string v = GetStr(sec, key, EffectKey(fallback), p);
      const Effect e = EffectFromKey(v, fallback);
      spot |= !old(v) && e == Effect::Spotlight;
      return e;
    };
    k.light = effect(L"LightPress", dk.light);
    k.second = effect(L"HardPress", dk.second);
    // Older versions stored the action button as a number.
    static const KeyAction numbered[] = {KeyAction::Default, KeyAction::NextEffect, KeyAction::BlackScreen,
                                    KeyAction::ClearDrawing};
    const int number = GetInt(sec, L"ActionButton", -1, p);
    for (int g = 0; g < G_COUNT; ++g) {
      const KeyAction fallback =
          g == G_ACTION2 && number >= 0 ? numbered[Clamp(number, 0, 3)] : dk.act[g];
      k.act[g] = action(kGestureKeys[g], fallback);
      k.chord[g] = uint16_t(GetInt(sec, (std::wstring(kGestureKeys[g]) + L"Key").c_str(), 0, p));
    }
    square |= had;
    both |= had && spot;
  }
  model = Clamp(GetInt(L"Behaviour", L"SettingsRemote", 0, p), 0, MODEL_COUNT - 1);
  pressure = GetInt(L"Buttons", L"HardPressLevel", d.pressure, p);
  hardCid = GetInt(L"Buttons", L"HardPressCid", 0, p);
  lightFromMotion = GetInt(L"Buttons", L"LightPressFromMotion", 1, p) != 0;

  spotRadius = GetInt(L"Look", L"SpotlightSize", d.spotRadius, p);
  dimPercent = GetInt(L"Look", L"Dim", d.dimPercent, p);
  softness = GetInt(L"Look", L"SoftEdge", d.softness, p);
  spotForm = GetInt(L"Look", L"SpotlightShape", d.spotForm, p);
  spotRatio = GetInt(L"Look", L"SpotlightRatio", d.spotRatio, p);
  spotDraw = GetInt(L"Look", L"SpotlightDraw", d.spotDraw, p) != 0;
  if (square) {
    spotDraw = GetInt(L"Look", L"SquareDraw", 0, p) != 0;
    if (!both) {  // it was 16:9, and as wide as this. (With both on the remote the spotlight stays as it was.)
      spotForm = int(Form::Angular);
      spotRatio = 18;
      spotRadius = int(GetInt(L"Look", L"SquareWidth", 560, p) * 0.375f + 0.5f);
    }
  }
  zoomTenths = GetInt(L"Look", L"ZoomTenths", d.zoomTenths, p);
  lensRadius = GetInt(L"Look", L"LensSize", d.lensRadius, p);
  lensForm = GetInt(L"Look", L"LensShape", d.lensForm, p);
  lensRatio = GetInt(L"Look", L"LensRatio", d.lensRatio, p);
  laserColor = GetColor(L"Look", L"LaserColor", d.laserColor, p);
  laserSize = GetInt(L"Look", L"LaserSize", d.laserSize, p);
  penColor = GetColor(L"Look", L"PenColor", d.penColor, p);
  penWidth = GetInt(L"Look", L"PenWidth", d.penWidth, p);

  hideCursor = GetInt(L"Behaviour", L"HideCursor", d.hideCursor, p) != 0;
  recenter = GetInt(L"Behaviour", L"StartFromCentre", d.recenter, p) != 0;
  centerOnSlide = GetInt(L"Behaviour", L"CentreOnSlideChange", d.centerOnSlide, p) != 0;
  boxIn = GetInt(L"Behaviour", L"StayOnShow", d.boxIn, p) != 0;
  freeze = GetInt(L"Behaviour", L"FreezeEffect", d.freeze, p) != 0;
  pointerSpeed = GetInt(L"Behaviour", L"PointerSpeed", d.pointerSpeed, p);
  steady = GetInt(L"Behaviour", L"Stabilizer", d.steady, p);
  liveLens = GetInt(L"Behaviour", L"LiveMagnifier", d.liveLens, p) != 0;
  batteryAlarm = GetInt(L"Behaviour", L"BatteryAlarm", d.batteryAlarm, p) != 0;
  clearInkOnSlide = GetInt(L"Behaviour", L"ClearDrawingOnSlideChange", d.clearInkOnSlide, p) != 0;
  haptics = HapticMode(GetInt(L"Behaviour", L"Vibration", int(d.haptics), p));
  hapticStrength = GetInt(L"Behaviour", L"VibrationStrength", d.hapticStrength, p);
  hapticStep = GetInt(L"Behaviour", L"VibrationStep", d.hapticStep, p);
  paused = GetInt(L"Behaviour", L"Paused", 0, p) != 0;
  welcomed = GetInt(L"Behaviour", L"Welcomed", 0, p) != 0;
  pane = GetInt(L"Behaviour", L"SettingsTab", -1, p);
  if (pane < 0) {  // before 1.2 there was no Pointer page
    pane = GetInt(L"Behaviour", L"SettingsPage", 0, p);
    if (pane >= 2) ++pane;
  }

  timerOn = GetInt(L"Talk", L"Timer", d.timerOn, p) != 0;
  talkMinutes = GetInt(L"Talk", L"Minutes", d.talkMinutes, p);
  remind1 = GetInt(L"Talk", L"Reminder1", d.remind1, p);
  remind2 = GetInt(L"Talk", L"Reminder2", d.remind2, p);
  alarmAt = GetInt(L"Talk", L"AlarmAt", d.alarmAt, p);
  ownScreen = GetInt(L"Talk", L"OwnScreen", d.ownScreen, p);
  clockX = GetInt(L"Talk", L"ClockX", d.clockX, p);
  clockY = GetInt(L"Talk", L"ClockY", d.clockY, p);

  Sanitize();
}

void Settings::Sanitize() {
  auto validEffect = [](Effect e) { return int(e) >= 0 && int(e) < int(Effect::Count); };
  for (KeyPrefs& k : keys) {
    if (!validEffect(k.light)) k.light = Effect::Spotlight;
    if (!validEffect(k.second)) k.second = Effect::Laser;
    for (int g = 0; g < G_COUNT; ++g) {
      if (k.act[g] == KeyAction::Custom && !(k.chord[g] & 0xFF)) k.act[g] = KeyAction::Default;
      if (!ActionOffered(Gesture(g), k.act[g]) && (IsMove(k.act[g]) || k.act[g] == KeyAction::PageBack || k.act[g] == KeyAction::PageForward))
        k.act[g] = KeyAction::Default;
    }
  }
  pressure = Clamp(pressure, 0, 3);
  if (hardCid < 0 || hardCid > 0xFFFF || hardCid == 0x00D8 || hardCid == 0x01A8) hardCid = 0;
  spotRadius = Clamp(spotRadius, 80, 500);
  dimPercent = Clamp(dimPercent, 20, 95);
  softness = Clamp(softness, 0, 100);
  zoomTenths = Clamp(zoomTenths, 15, 50);
  lensRadius = Clamp(lensRadius, 80, 400);
  for (int* form : {&spotForm, &lensForm})
    if (*form < 0 || *form >= int(Form::Count)) *form = int(Form::Round);
  spotRatio = Clamp(spotRatio, 10, 40);
  lensRatio = Clamp(lensRatio, 10, 40);
  laserSize = Clamp(laserSize, 6, 30);
  penWidth = Clamp(penWidth, 2, 24);
  if (int(haptics) < 0 || int(haptics) > 2) haptics = HapticMode::HardPress;
  hapticStrength = Clamp(hapticStrength, 0, 100);
  hapticStep = Clamp(hapticStep, 0, 2);
  talkMinutes = Clamp(talkMinutes, 1, 120);
  remind1 = Clamp(remind1, 0, 30);
  remind2 = Clamp(remind2, 0, 30);
  if (alarmAt < 0 || alarmAt > 1439) alarmAt = -1;
  ownScreen = Clamp(ownScreen, 0, 2);
  clockX = Clamp(clockX, -500, 500);
  clockY = Clamp(clockY, 0, 1000);
  pointerSpeed = Clamp(pointerSpeed, 0, 9);
  steady = Clamp(steady, 0, 3);
}

void Settings::SaveTo(const std::wstring& p) const {
  static const wchar_t* sections[] = {L"Buttons", L"Spotlight1"};
  for (int m = 0; m < MODEL_COUNT; ++m) {
    const wchar_t* sec = sections[m];
    const KeyPrefs& k = keys[m];
    PutStr(sec, L"LightPress", EffectKey(k.light), p);
    PutStr(sec, L"HardPress", EffectKey(k.second), p);
    for (int g = 0; g < G_COUNT; ++g) PutStr(sec, kGestureKeys[g], kActionKeys[int(k.act[g])], p);
    for (int g = 0; g < G_COUNT; ++g) PutInt(sec, (std::wstring(kGestureKeys[g]) + L"Key").c_str(), k.chord[g], p);
  }
  PutInt(L"Behaviour", L"SettingsRemote", model, p);
  PutInt(L"Buttons", L"HardPressLevel", pressure, p);
  PutInt(L"Buttons", L"HardPressCid", hardCid, p);
  PutInt(L"Buttons", L"LightPressFromMotion", lightFromMotion, p);

  PutInt(L"Look", L"SpotlightSize", spotRadius, p);
  PutInt(L"Look", L"SpotlightShape", spotForm, p);
  PutInt(L"Look", L"SpotlightRatio", spotRatio, p);
  PutInt(L"Look", L"SpotlightDraw", spotDraw, p);
  PutInt(L"Look", L"Dim", dimPercent, p);
  PutInt(L"Look", L"SoftEdge", softness, p);
  PutInt(L"Look", L"ZoomTenths", zoomTenths, p);
  PutInt(L"Look", L"LensSize", lensRadius, p);
  PutInt(L"Look", L"LensShape", lensForm, p);
  PutInt(L"Look", L"LensRatio", lensRatio, p);
  PutColor(L"Look", L"LaserColor", laserColor, p);
  PutInt(L"Look", L"LaserSize", laserSize, p);
  PutColor(L"Look", L"PenColor", penColor, p);
  PutInt(L"Look", L"PenWidth", penWidth, p);

  PutInt(L"Behaviour", L"HideCursor", hideCursor, p);
  PutInt(L"Behaviour", L"StartFromCentre", recenter, p);
  PutInt(L"Behaviour", L"CentreOnSlideChange", centerOnSlide, p);
  PutInt(L"Behaviour", L"StayOnShow", boxIn, p);
  PutInt(L"Behaviour", L"FreezeEffect", freeze, p);
  PutInt(L"Behaviour", L"PointerSpeed", pointerSpeed, p);
  PutInt(L"Behaviour", L"Stabilizer", steady, p);
  PutInt(L"Behaviour", L"LiveMagnifier", liveLens, p);
  PutInt(L"Behaviour", L"BatteryAlarm", batteryAlarm, p);
  PutInt(L"Behaviour", L"ClearDrawingOnSlideChange", clearInkOnSlide, p);
  PutInt(L"Behaviour", L"Vibration", int(haptics), p);
  PutInt(L"Behaviour", L"VibrationStrength", hapticStrength, p);
  PutInt(L"Behaviour", L"VibrationStep", hapticStep, p);
  PutInt(L"Behaviour", L"Paused", paused, p);
  PutInt(L"Behaviour", L"Welcomed", welcomed, p);
  PutInt(L"Behaviour", L"SettingsTab", pane, p);

  PutInt(L"Talk", L"Timer", timerOn, p);
  PutInt(L"Talk", L"Minutes", talkMinutes, p);
  PutInt(L"Talk", L"Reminder1", remind1, p);
  PutInt(L"Talk", L"Reminder2", remind2, p);
  PutInt(L"Talk", L"AlarmAt", alarmAt, p);
  PutInt(L"Talk", L"OwnScreen", ownScreen, p);
  PutInt(L"Talk", L"ClockX", clockX, p);
  PutInt(L"Talk", L"ClockY", clockY, p);

  WritePrivateProfileStringW(L"Laser", nullptr, nullptr, p.c_str());  // of versions up to 1.0
}

// ---------------------------------------------------------------- to another computer
static FILE* OpenFile(const std::wstring& file, bool write) {
#ifdef _WIN32
  return _wfopen(file.c_str(), write ? L"wb" : L"rb");
#else
  return fopen(Narrow(file).c_str(), write ? "wb" : "rb");
#endif
}
static void DropFile(const std::wstring& file) {
#ifdef _WIN32
  DeleteFileW(file.c_str());
#else
  unlink(Narrow(file).c_str());
#endif
}
static bool ReadAll(const std::wstring& file, std::string* all) {
  FILE* f = OpenFile(file, false);
  if (!f) return false;
  char buf[4096];
  for (size_t n; all->size() < 1024 * 1024 && (n = fread(buf, 1, sizeof buf, f)) > 0;) all->append(buf, n);
  const bool ok = !ferror(f) && feof(f);  // ours have a few kilobytes
  fclose(f);
  return ok;
}
static bool WriteAll(const std::wstring& file, const std::string& all) {
  FILE* f = OpenFile(file, true);
  if (!f) return false;
  const bool ok = fwrite(all.data(), 1, all.size(), f) == all.size();
  return fclose(f) == 0 && ok;
}
// By way of a file beside it: if that does not work out, the one that was there stays.
static bool ReplaceBy(std::wstring file, const std::string& all) {
#ifndef _WIN32
  if (char* real = realpath(Narrow(file).c_str(), nullptr)) {  // a link stays one
    file = Widen(real);
    free(real);
  }
#endif
  const std::wstring fresh = file + L".new";
#ifdef _WIN32
  const bool ok = WriteAll(fresh, all) && MoveFileExW(fresh.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
#else
  const bool ok = WriteAll(fresh, all) && rename(Narrow(fresh).c_str(), Narrow(file).c_str()) == 0;
#endif
  if (!ok) DropFile(fresh);
  return ok;
}
// The functions for .ini files read and write the file once per key: they get one of our own, not one on a stick or in a cloud.
static std::wstring CopyPath() { return Settings::Path() + L".copy"; }

bool Settings::Export(const std::wstring& file) const {
  const std::wstring copy = CopyPath();
  Settings s = *this;
  s.paused = false;
  s.alarmAt = -1;
  DropFile(copy);
  g_allWritten = true;
  s.SaveTo(copy);
  std::string all;
  const bool ok = g_allWritten && ReadAll(copy, &all) && !all.empty() && ReplaceBy(file, all);
  DropFile(copy);
  return ok;
}

bool Settings::Import(const std::wstring& file) {
  std::string all;
  if (!ReadAll(file, &all)) return false;
  // Windows does not find the first section behind the mark that some editors put there.
  if (all.compare(0, 3, "\xEF\xBB\xBF") == 0) all.erase(0, 3);
  const std::wstring copy = CopyPath();
  DropFile(copy);
  Settings s;
  bool ok = WriteAll(copy, all);
  if (ok) {
    ok = !GetStr(L"Buttons", L"LightPress", "", copy).empty() && !GetStr(L"Look", L"SpotlightSize", "", copy).empty();
    s.LoadFrom(copy);
  }
  DropFile(copy);
  if (!ok) return false;
  s.paused = paused;
  s.alarmAt = alarmAt;
  s.welcomed = welcomed;
  s.pane = pane;
  s.model = model;
  *this = s;
  return true;
}

#ifdef _WIN32
void AdoptLimelightSettings() {
  const std::wstring to = Settings::Path();
  std::wstring from = to;
  const size_t at = from.rfind(L"\\Freelight\\");
  if (at == std::wstring::npos) return;
  from.replace(at, 11, L"\\Limelight\\");
  if (CopyFileW(from.c_str(), to.c_str(), TRUE)) Log("app: took over the settings of Limelight");
}

static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool AutostartEnabled() {
  HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
  DWORD type = 0, size = 0;
  bool on = RegQueryValueExW(k, APP_NAME, nullptr, &type, nullptr, &size) == ERROR_SUCCESS;
  RegCloseKey(k);
  return on;
}

void SetAutostart(bool on) {
  HKEY k;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) !=
      ERROR_SUCCESS)
    return;
  if (on) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --background";
    RegSetValueExW(k, APP_NAME, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                   DWORD((cmd.size() + 1) * sizeof(wchar_t)));
  } else {
    RegDeleteValueW(k, APP_NAME);
  }
  RegCloseKey(k);
}
#else
void AdoptLimelightSettings() {}  // Limelight only exists for Windows

#ifdef __APPLE__
// Starting with the session: a launch agent of this user.
static std::string AutostartFile() {
  const char* home = getenv("HOME");
  return std::string(home ? home : "/tmp") + "/Library/LaunchAgents/io.github.naturian.freelight.plist";
}

bool AutostartEnabled() { return access(AutostartFile().c_str(), F_OK) == 0; }

void SetAutostart(bool on) {
  const std::string file = AutostartFile();
  if (!on) {
    unlink(file.c_str());
    return;
  }
  char exe[PATH_MAX] = {}, real[PATH_MAX] = {};
  uint32_t size = sizeof exe;
  if (_NSGetExecutablePath(exe, &size) != 0 || !realpath(exe, real)) return;
  std::string path;
  for (const char c : std::string(real)) path += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
  mkdir(file.substr(0, file.rfind('/')).c_str(), 0755);
  FILE* f = fopen(file.c_str(), "wb");
  if (!f) return;
  fprintf(f,
          "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
          "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
          "<plist version=\"1.0\"><dict>\n"
          "  <key>Label</key><string>io.github.naturian.freelight</string>\n"
          "  <key>ProgramArguments</key><array><string>%s</string><string>--background</string></array>\n"
          "  <key>RunAtLoad</key><true/>\n"
          "</dict></plist>\n",
          path.c_str());
  fclose(f);
}
#else
// Starting with the session: a .desktop file in ~/.config/autostart.
static std::string AutostartFile() {
  std::string dir = Narrow(AppDataDir(true));
  return dir.substr(0, dir.rfind('/')) + "/autostart/freelight.desktop";
}

bool AutostartEnabled() { return access(AutostartFile().c_str(), F_OK) == 0; }

// A path as the Exec line of a .desktop file wants it: quoted, with two layers of escaping.
std::string DesktopExec(const std::string& path) {
  std::string s = "\"";
  for (const char c : path) {
    if (c == '\\') s += "\\\\\\\\";
    else if (c == '"' || c == '`' || c == '$') s += std::string("\\\\") + c;
    else if (c == '%') s += "%%";
    else s += c;
  }
  return s + "\"";
}

void SetAutostart(bool on) {
  const std::string file = AutostartFile();
  if (!on) {
    unlink(file.c_str());
    return;
  }
  char exe[PATH_MAX] = {};
  if (readlink("/proc/self/exe", exe, sizeof exe - 1) <= 0) return;
  // An AppImage unpacks itself somewhere else every time: start the file the user has.
  const char* image = getenv("APPIMAGE");
  std::string path = image && *image ? image : exe;
  const std::string gone = " (deleted)";  // replaced by an update while we are running
  if (path.size() > gone.size() && access(path.c_str(), F_OK) != 0 && path.compare(path.size() - gone.size(), gone.size(), gone) == 0)
    path.resize(path.size() - gone.size());
  mkdir(file.substr(0, file.rfind('/')).c_str(), 0700);
  FILE* f = fopen(file.c_str(), "wb");
  if (!f) return;
  fprintf(f, "[Desktop Entry]\nType=Application\nName=Freelight\nIcon=freelight\nExec=%s --background\n",
          DesktopExec(path).c_str());
  fclose(f);
}
#endif
#endif
