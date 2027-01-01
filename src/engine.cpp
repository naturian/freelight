// SPDX-License-Identifier: MIT
#include "engine.h"

#include "demo.h"

namespace {

// How far the remote has to move for one step while back or next is held. Measured: moving the
// arm up or down once reports 400 to 800 with a Spotlight 2 and about 1200 with a Spotlight 1.
constexpr int kScrollStep = 160, kVolumeStep = 60, kPanStart = 12;
// Less than this and no area was meant: only a press.
constexpr int kAreaStart = 40;

// Does it need us to type, click or move the pointer?
bool Sends(KeyAction a, Gesture g) {
  switch (a) {
    case KeyAction::Default: return g == G_TAP || g == G_BACK || g == G_NEXT || g == G_ACTION;  // see Engine::Start and OnButtons
    case KeyAction::Nothing:
    case KeyAction::NextEffect:
    case KeyAction::ClearDrawing:
    case KeyAction::RestartTimer:
    case KeyAction::Breathe: return false;
    default: return HoldEffect(a) == Effect::None;
  }
}

}  // namespace

Engine::Engine(Platform& os, RemoteLink& spotlight2, RemoteLink& spotlight1)
    : os_(os), r_{Remote(SPOTLIGHT_2, os, spotlight2), Remote(SPOTLIGHT_1, os, spotlight1)} {}

void Engine::Start() {
  feltStrength_ = s_.hapticStrength;
  feltStep_ = s_.hapticStep;
  talk_.Set(s_.talkMinutes, s_.remind1, s_.remind2, NowMs());
  for (Remote& r : r_) {
    r.presses.fire = [this, &r](PressLogic::Button b, bool twice) {
      static const Gesture gestures[][2] = {{G_TAP, G_TAP2}, {G_BACK, G_BACK2}, {G_NEXT, G_NEXT2}};
      const Gesture g = gestures[b][twice ? 1 : 0];
      KeyAction a = ActionOf(r.model, g);
      if (a == KeyAction::Default) {  // taken over, so do what the remote would have done
        a = g == G_TAP ? KeyAction::MouseClick : g == G_BACK ? KeyAction::PreviousSlide
            : g == G_NEXT ? KeyAction::NextSlide : KeyAction::Nothing;
      }
      Tell(r, g, ActionOf(r.model, g));
      if (r.lastPress < r.heldSince) r.holdTold = -1;  // it only waited for a second one: show the hold again
      Do(r, a, g);
    };
  }
}

void Engine::Shutdown() {
  for (Remote& r : r_) EndMove(r);
  if (std::exchange(boxed_, false)) os_.KeepInShow(false);
}

void Engine::AllReleased() {
  for (Remote& r : r_) Released(r);
  UpdateEffect();
}

std::wstring Engine::StatusLine() {
  if (r_[0].p.Paused()) return Tr(L"Paused", L"Pausiert");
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

int Engine::StatusLevel() {
  if (!r_[0].p.Connected() && !r_[1].p.Connected()) return 0;
  return otherApp_ || s_.paused ? 2 : 1;
}

RemoteLink::Config Engine::PresenterConfig(Model m) const {
  RemoteLink::Config c;
  c.divertSoft = !s_.paused;
  c.divertHard = !s_.paused;
  if (!s_.paused) {
    // Where we may not type and click, a button that needs it stays with the remote: taken over it
    // would do nothing at all. A button that is pressed once or twice goes as a whole.
    const bool send = os_.CanSend();
    const auto ours = [&](Gesture one, Gesture two, bool wanted = false) {
      const KeyAction a = ActionOf(m, one), b = ActionOf(m, two);
      wanted |= a != KeyAction::Default || b != KeyAction::Default;
      return wanted && (send || !(Sends(a, one) || Sends(b, two)));
    };
    const auto key = [&](uint16_t cid, Gesture one, Gesture two, bool wanted = false) {
      if (!ours(one, two, wanted)) return;
      c.divertKeys.insert(cid);
      if (IsMove(ActionOf(m, one))) c.moveKeys.insert(cid);
    };
    c.divertAction = ours(G_ACTION2, G_ACTION2);
    c.divertTap = ours(G_TAP, G_TAP2, s_.freeze || DrawsArea(m));  // a tap ends a frozen effect
    key(hidpp::CID_BACK, G_BACK, G_BACK2);
    key(hidpp::CID_BACK_HOLD, G_BACK_HOLD, G_BACK_HOLD);
    key(hidpp::CID_NEXT, G_NEXT, G_NEXT2);
    key(hidpp::CID_NEXT_HOLD, G_NEXT_HOLD, G_NEXT_HOLD);
    // By itself the remote sends nothing at all for a short press of the action button.
    key(hidpp::CID_LASER_SHORT, G_ACTION, G_ACTION, m == SPOTLIGHT_2);
  }
  if (m == SPOTLIGHT_2) {
    c.hardCid = uint16_t(s_.hardCid);
  } else {
    c.holdFromMotion = oneFromMotion_;
  }
  // "Never" is about presses: the timer and the breathing exercise need the vibration.
  c.hapticEnabled = s_.haptics != HapticMode::Off || s_.timerOn || talk_.Running() || breathStart_ >= 0 ||
                    NowMs() < buzzUntil_;
  c.hapticLevel = m == SPOTLIGHT_2 ? kStepLevel[Clamp(s_.hapticStep, 0, 2)] : s_.hapticStrength;
  c.pointerSpeed = s_.pointerSpeed;
  c.pressure = s_.pressure;
  c.lightFromMotion = s_.lightFromMotion;
  return c;
}

void Engine::ApplySettings() {
  s_.Sanitize();
  os_.SetLook(s_);
  if (s_.paused) {  // pausing ends an effect that was switched on
    latched_ = Effect::None;
    for (Remote& r : r_) EndMove(r);
  }
  if (s_.paused || !Keeps(frozen_)) frozen_ = Effect::None;
  if (s_.alarmAt != alarmSet_) {
    alarmSet_ = s_.alarmAt;
    lastClock_ = os_.LocalMinutes();
    if (alarmSet_ >= 0) os_.StartTimer(TIMER_CLOCK, 5000);
    else os_.StopTimer(TIMER_CLOCK);
  }
  if (s_.ownScreen == 2) os_.StartTimer(TIMER_SCREEN, 1000);
  else os_.StopTimer(TIMER_SCREEN);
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
  if (s_.hapticStrength != feltStrength_ || s_.hapticStep != feltStep_) os_.StartTimer(TIMER_FEEL, 400);  // let it be felt
  for (Remote& r : r_) r.p.Configure(PresenterConfig(r.model));
  UpdateEffect();
  os_.StatusChanged();
}

void Engine::PrefsChanged() {
  ApplySettings();
  os_.StartTimer(TIMER_SAVE, 400);
}

void Engine::SaveSoon() { os_.StartTimer(TIMER_SAVE, 400); }

void Engine::TogglePause() {
  s_.paused = !s_.paused;
  latched_ = Effect::None;
  PrefsChanged();
}

void Engine::ResetToDefaults() {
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

void Engine::Replace(const Settings& s) {
  s_ = s;
  for (Remote& r : r_) r.holdFx = Effect::None;
  Log("app: settings taken from a file");
  PrefsChanged();
}

// -------------------------------------------------------------------------- effects
Effect Engine::Desired(const Remote** by, bool* hard) const {
  if (s_.paused) return Effect::None;
  const double now = NowMs();
  bool held = false;
  for (const Remote& r : r_) {
    bool firm = false;
    if (r.buttons & BTN_HARD) firm = true;
    else if ((r.buttons & BTN_SOFT) || r.MotionLight()) firm = r.StillHard(now);
    else if (now >= r.motionUntil) continue;  // (HID++ not working: motion means pressed)
    const Effect e = firm ? HardEffect(r) : LightEffect(r);
    held = true;
    if (e != Effect::None && by) *by = &r, *hard = firm;
    if (e != Effect::None) return e;
  }
  if (held) return Effect::None;
  if (previewEffect_ != Effect::None) return previewEffect_;
  if (frozen_ != Effect::None) return frozen_;
  return latched_;
}

// Slide transitions can take a while: look again 0.3, 1 and 2.5 s after the last change.
void Engine::ArmLens() {
  if (shown_ != Effect::Magnifier) return;
  const double since = NowMs() - screenChanged_;
  for (double at : {300., 1000., 2500.})
    if (since < at - 5) {
      os_.StartTimer(TIMER_LENS, int(at - since) + 5);
      return;
    }
}

// What holding the highlight button shows once this action was run, if that is what it changes.
Effect Engine::HoldAfter(const Remote& r, KeyAction a) const {
  const Effect light = s_.keys[r.model].light, fx = HoldEffect(a);
  if (fx != Effect::None) return r.holdFx == fx || light == fx ? light : fx;
  if (a != KeyAction::NextEffect) return Effect::None;
  static const Effect order[] = {Effect::Spotlight, Effect::Magnifier, Effect::Laser, Effect::Draw};
  constexpr int n = int(sizeof order / sizeof order[0]);
  int i = 0;
  for (int k = 0; k < n; ++k)
    if (order[k] == (r.holdFx != Effect::None ? r.holdFx : light)) i = k;
  do i = (i + 1) % n;
  while (!os_.CanShow(order[i]) && order[i] != Effect::Spotlight);
  return order[i];
}

// The settings window shows what this press does. To be called before it is done: some actions change what the
// next one does.
void Engine::Tell(const Remote& r, Gesture g, KeyAction a) {
  if (s_.paused) return;
  demo::What w;
  w.model = r.model;
  w.press = g;
  w.action = a;
  if (a == KeyAction::Custom) w.chord = s_.keys[r.model].chord[g];
  w.after = HoldEffect(a) != Effect::None || a == KeyAction::NextEffect;
  if (w.after) w.effect = Showable(HoldAfter(r, a));
  os_.Pressed(w);
}

// The same for the highlight button while it is held, also when a hard press eases into a light one.
void Engine::TellHolds() {
  const double now = NowMs();
  for (Remote& r : r_) {
    int is = -1;
    if (r.buttons & BTN_HARD) is = demo::kHard;
    else if (r.Held()) is = r.StillHard(now) ? r.holdTold : int(demo::kLight);
    if (is == r.holdTold) continue;
    r.holdTold = is;
    if (is < 0 || s_.paused) continue;
    demo::What w;
    w.model = r.model;
    w.press = is;
    w.effect = is == demo::kHard ? HardEffect(r) : LightEffect(r);
    os_.Pressed(w);
  }
}

void Engine::UpdateEffect() {
  MotionEnded();
  TellHolds();
  if (AnyHeld() && !s_.paused) os_.HoldPointerSpeed(s_.pointerSpeed);
  else os_.ReleasePointerSpeed();
  const Effect e = Desired();
  if (e == Effect::Spotlight)
    if (const Area a = AreaNow(); a != area_ || (e != shown_ && a == Area::Drag)) os_.SetArea(area_ = a);
  if (e == shown_) return KeepInShow();
  const bool previewing = previewEffect_ != Effect::None && e == previewEffect_ && !AnyHeld();
  const bool fromRemote = !previewing && (latched_ == Effect::None || AnyHeld());
  if (shown_ == Effect::None && e != Effect::None && fromRemote) {
    if (s_.recenter && NowMs() - lastEffectEnd_ > 3000 && e != Effect::Draw) os_.Recenter();
    else os_.IntoShow();
  }
  shown_ = e;
  ArmLens();  // switched on in the middle of a slide transition?
  shownFromRemote_ = fromRemote;
  os_.SetEffect(e);
  if (e == Effect::None) {
    os_.HideCursor(false);
    lastEffectEnd_ = NowMs();
  } else if (s_.hideCursor && !previewing) {
    os_.HideCursor(true);
  } else {
    os_.HideCursor(false);
  }
  KeepInShow();
}

// Only while the remote moves it: the mouse may go where it likes.
void Engine::KeepInShow() {
  const bool keep = s_.boxIn && !s_.paused && shown_ != Effect::None && AnyHeld();
  if (keep || boxed_) os_.KeepInShow(keep);
  boxed_ = keep;
}

// Ends an effect that stayed after letting go. False if there was none.
bool Engine::Unfreeze() {
  if (!s_.freeze && !s_.spotDraw) return false;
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
void Engine::Freeze(Remote& r, bool hard) {
  const Effect e = hard ? HardEffect(r) : LightEffect(r);
  if (s_.paused || e == Effect::None) return;
  bool keep = s_.freeze && e != Effect::Draw;
  frozenArea_ = e == Effect::Spotlight && s_.Draws(r.model, hard);
  if (frozenArea_) {
    areaDone_ = true;
    keep = areaPath_ >= kAreaStart || !os_.SeesMotion(r.model);
  }
  frozen_ = keep ? e : Effect::None;
}

bool Engine::DrawsArea(Model m) const {
  const KeyPrefs& k = s_.keys[m];
  bool any = k.light == Effect::Spotlight || (m == SPOTLIGHT_2 && k.second == Effect::Spotlight);
  for (KeyAction a : k.act) any |= a == KeyAction::HoldSpotlight;
  return any && s_.spotDraw;
}

// Switched on in Settings there is no button to draw with: then it follows the pointer as usual.
Area Engine::AreaNow() const {
  if (!s_.spotDraw) return Area::None;
  if (AnyHeld()) {
    const Remote* by = nullptr;
    bool hard = false;
    Desired(&by, &hard);
    return !by || !s_.Draws(by->model, hard) ? Area::None : areaDone_ ? Area::Stay : Area::Drag;
  }
  return previewEffect_ == Effect::None && frozen_ == Effect::Spotlight && frozenArea_ ? Area::Stay : Area::None;
}

// A hold seen only as motion is over once the motion has stopped for a moment.
void Engine::MotionEnded() {
  for (Remote& r : r_) {
    if (r.motionUntil == 0 || NowMs() < r.motionUntil) continue;
    const double last = r.motionUntil - 250;
    if (last - r.heldSince >= 300)
      Log("app: Spotlight %d moved the pointer by %d in %.0f ms", r.model == SPOTLIGHT_1 ? 1 : 2, r.heldPath, last - r.heldSince);
    r.motionUntil = 0;
    // Not after a short tap, and not after a hard press: that left its own effect. Nor while that
    // still lasts and only the hand is still.
    // And only a hold that was really seen, not the guess for a remote that is not set up yet.
    if (!(r.buttons & BTN_HARD) && r.p.Connected() && r.p.LightFromMotion() && last - r.heldSince >= 300 && last >= r.hardUp + kLettingGo)
      Freeze(r, false);
  }
}

void Engine::Latch(Effect e) {
  frozen_ = Effect::None;
  latched_ = (latched_ == e) ? Effect::None : e;
  if (latched_ != Effect::None)
    os_.Toast(std::wstring(EffectName(latched_)) + (os_.HearsEsc() ? Tr(L"  —  Esc to stop", L"  –  Esc beendet") : L""));
  UpdateEffect();
}

// The highlight button starts being held (reported by the remote, or seen as motion), lightly or
// pressed all the way at once.
void Engine::OnHold(Remote& r) {
  r.heldSince = NowMs();
  r.heldMotion = r.heldPath = 0;
  areaDone_ = false;
  areaPath_ = 0;
  StopBreath();
  if (r.batteryBuzz) {
    r.batteryBuzz = false;
    Buzz(3, kWaveSharp, &r);
  }
  latched_ = Effect::None;  // the remote takes over from Settings
  r.holdTold = -1;
  // (A hard press has a vibration of its own.)
  if (s_.haptics == HapticMode::EveryPress && !(r.buttons & BTN_HARD)) Haptic(r, kWaveSubtle);
}

void Engine::OnHoldEnd(Remote& r) {
  if (r.model != SPOTLIGHT_1 || r.p.LightFromMotion()) return;
  Log("app: Spotlight 1 moved the pointer by %d in %.0f ms", r.heldPath, NowMs() - r.heldSince);
  // Taking the hold over is only fine while the remote still moves the pointer. If it does
  // not, leave the hold to the remote from now on and see it as pointer motion.
  if (NowMs() - r.heldSince > 700) {
    Log("app: Spotlight 1 held for %.0f ms, %d pointer reports", NowMs() - r.heldSince, r.heldMotion);
    if (r.heldMotion > 0) {
      r.movedInHold = true;
    } else if (os_.SeesMotion(r.model) && !r.movedInHold && ++r.stillHolds >= 3 && !oneFromMotion_) {
      Log("app: it does not move the pointer that way; leaving the hold to the remote");
      oneFromMotion_ = true;
      ApplySettings();
    }
  }
}

void Engine::OnButtons(Remote& r, LPARAM mask) {
  const LPARAM old = r.buttons, down = mask & ~old, up = old & ~mask;
  r.buttons = mask;
  os_.LiveChanged();
  r.lastButtonChange = NowMs();
  const bool motionMode = r.p.LightFromMotion();
  if (!motionMode) r.motionUntil = 0;  // HID++ reports the light press: motion means nothing
  const LPARAM highlight = BTN_SOFT | BTN_HARD;
  // Letting go of a hard press passes through the light press for a moment;
  // keep the hard-press effect briefly so that does not flash the other effect.
  if ((up & BTN_HARD) && (mask & BTN_SOFT)) {
    r.holdHardUntil = NowMs() + 170;
    os_.StartTimer(TIMER_HOLD, 180);
  } else if ((up & BTN_HARD) && motionMode) {
    // Whether the button is still held lightly only shows in the pointer motion that
    // follows, so keep the hard-press effect a little longer.
    r.holdHardUntil = NowMs() + 300;
    os_.StartTimer(TIMER_HOLD, 310);
  }
  if (up & BTN_HARD) {
    r.hardUp = NowMs();
    Freeze(r, true);
  } else if ((up & BTN_SOFT) && !(mask & highlight) && NowMs() - r.heldSince >= 300 && NowMs() - r.hardUp > kLettingGo) {
    Freeze(r, false);
  }
  if (down & BTN_HARD) {
    // A quick firm press never was a light one: the hold begins here, too.
    if (!(old & highlight) && !r.MotionLight()) OnHold(r);
    r.holdHardUntil = 0;
    r.holdTold = -1;
    areaDone_ = false;
    areaPath_ = 0;
    latched_ = Effect::None;
    Haptic(r, kWaveSharp);
  } else if ((down & BTN_SOFT) && !(old & highlight)) {
    OnHold(r);
  }
  if ((up & BTN_SOFT) && !(mask & highlight)) OnHoldEnd(r);
  OnPresses(r, mask, old);
  UpdateEffect();
}

void Engine::OnPresses(Remote& r, LPARAM mask, LPARAM old) {
  const auto act = [&](Gesture g) { return ActionOf(r.model, g); };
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
    const bool pages = b != PressLogic::Highlight && (act(one) == KeyAction::Default || act(one) == slide);
    const KeyAction t = act(two);
    const bool absolute = t == KeyAction::FirstSlide || t == KeyAction::LastSlide ||
                          t == KeyAction::StartShow || t == KeyAction::EndShow;
    wait = std::max(wait, r.presses.Press(b, t != KeyAction::Default, pages && absolute, NowMs()));
  };
  if ((down & (BTN_TAP | BTN_DOUBLETAP)) && Unfreeze()) {  // this press was only for that
    r.presses.Drop();
    r.swallowTaps = NowMs() + PressLogic::Window(PressLogic::Highlight);
  }
  if ((down & BTN_TAP) && (s_.freeze || DrawsArea(r.model)) && r.p.LightFromMotion()) r.motionUntil = 0, r.motionBurst = 0;  // it was no hold
  const bool taps = NowMs() >= r.swallowTaps;
  if (taps && (down & BTN_TAP)) press(PressLogic::Highlight, G_TAP, G_TAP2, KeyAction::Default);
  if (down & BTN_BACK) press(PressLogic::Back, G_BACK, G_BACK2, KeyAction::PreviousSlide);
  if (down & BTN_NEXT) press(PressLogic::Next, G_NEXT, G_NEXT2, KeyAction::NextSlide);
  if (wait > 0) os_.StartTimer(TIMER_NAV, 20);  // both remotes share it: look often
  if (taps && (down & BTN_DOUBLETAP)) r.presses.Twice(PressLogic::Highlight, act(G_TAP2) != KeyAction::Default);
  // Holding, or another button: no second press will follow the last one.
  if (down & (BTN_ACTION | BTN_ACTION_SHORT | holds | BTN_SOFT | BTN_HARD)) r.presses.Flush();
  if (down & BTN_ACTION_SHORT) {
    const KeyAction a = act(G_ACTION);
    Tell(r, G_ACTION, a);
    // Whatever fills the screen is ended, too: in a browser F5 would load the slides anew.
    Do(r, a != KeyAction::Default ? a : os_.ShowOpen() || os_.PresentationRunning() ? KeyAction::EndShow : KeyAction::StartShow, G_ACTION);
  }
  if (down & BTN_ACTION) {
    Tell(r, G_ACTION2, act(G_ACTION2));
    Do(r, act(G_ACTION2), G_ACTION2);
  }
  if (down & holds) {
    const Gesture g = (down & BTN_BACK_HOLD) ? G_BACK_HOLD : G_NEXT_HOLD;
    const KeyAction a = act(g);
    Tell(r, g, a);
    const bool pages = a == KeyAction::PageBack || a == KeyAction::PageForward;
    r.repeat = pages || a == KeyAction::VolumeUp || a == KeyAction::VolumeDown ? a : KeyAction::Default;
    r.repeats = 0;
    if (r.repeat != KeyAction::Default) os_.StartTimer(TIMER_REPEAT, 160);  // while held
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
void Engine::OnMove(Remote& r, int dx, int dy) {
  if (r.move == KeyAction::Default || s_.paused) return;
  ++r.moves;
  r.movedX += dx;
  r.movedY += dy;
  r.moveX += dx;
  r.moveY += dy;
  if (r.move == KeyAction::MovePan) {
    if (!r.dragging) {
      if (std::abs(r.moveX) + std::abs(r.moveY) < kPanStart) return;  // a steady hand is no pan
      if (os_.CanPan()) {
        r.dragging = true;
        os_.MouseButton(true);
      }
    }
    os_.MouseMove(r.moveX, r.moveY);
    r.moveX = r.moveY = 0;
    // Should the end of the hold ever get lost, the mouse button must not stay down.
    os_.StartTimer(TIMER_MOVE, 3000);
    return;
  }
  const int step = r.move == KeyAction::MoveScroll ? kScrollStep : kVolumeStep;
  for (; std::abs(r.moveY) >= step; r.moveY -= r.moveY > 0 ? step : -step) {
    const bool up = r.moveY < 0;
    if (r.move == KeyAction::MoveScroll) os_.MouseWheel(up ? 1 : -1);
    else SendKeyTap(up ? VK_VOLUME_UP : VK_VOLUME_DOWN);
  }
}

void Engine::EndMove(Remote& r) {
  if (r.dragging) os_.MouseButton(false);
  if (r.move != KeyAction::Default)
    Log("app: held and moved by %d, %d in %d reports", r.movedX, r.movedY, r.moves);
  r.dragging = false;
  r.move = KeyAction::Default;
  r.moveX = r.moveY = r.movedX = r.movedY = r.moves = 0;
}

// The remote has turned the slide.
void Engine::SlideTurned() {
  Unfreeze();
  if (s_.centerOnSlide && !AnyHeld() && os_.PresentationRunning()) os_.Recenter();
}

// Every press of a slide button, taken over or not: the talk goes on.
void Engine::OnSlideButton(bool next) {
  StopBreath();
  if (next && s_.timerOn && talk_.Next(NowMs(), os_.PresentationRunning())) TimerStarted();
}

// ... and it lights up in Settings for a moment (a short press is over in 45 ms).
void Engine::ShowNav(Remote& r, LPARAM bits) {
  OnSlideButton((bits & BTN_NEXT) != 0);
  if (r.batteryBuzz) {  // after the timer has started: more important than its short pulse
    r.batteryBuzz = false;
    Buzz(3, kWaveSharp, &r);
  }
  r.navLit = bits;
  r.navUntil = NowMs() + 250;
  os_.LiveChanged();
  os_.StartTimer(TIMER_NAV_LIT, 260);
}

// ------------------------------------------------------------- timer, breathing
void Engine::StartTimer() {
  talk_.Start(NowMs(), os_.PresentationRunning());
  TimerStarted();
}

void Engine::TimerStarted() {
  Log("app: timer started, %d min", s_.talkMinutes);
  os_.StartTimer(TIMER_TALK, 500);
  ApplySettings();
  Buzz(1, kWaveSubtle);
}

void Engine::StopTimer() {
  talk_.Stop();
  ApplySettings();
}

std::wstring Engine::TimerLine() {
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

void Engine::OnTalkTick() {
  const TalkTimer::Alert a = talk_.Tick(NowMs(), os_.PresentationRunning());
  UpdateTimerWindow();
  if (!talk_.Busy()) os_.StopTimer(TIMER_TALK);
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
  os_.LiveChanged();
  const int minute = int(talk_.Left(NowMs()) / 60000);
  if (minute != talkShown_) {
    talkShown_ = minute;
    os_.StatusChanged();
  }
}

void Engine::ToggleBreath() {
  if (breathStart_ >= 0) {
    StopBreath();
    return;
  }
  breathStart_ = NowMs();
  breathPhase_ = Breath::Ready;
  os_.StartTimer(TIMER_BREATH, 33);
  ApplySettings();
}

void Engine::StopBreath() {
  if (breathStart_ < 0) return;
  breathStart_ = -1;
  breathEnd_ = NowMs();
  for (Remote& r : r_) r.p.StopAlarm();
  os_.StopTimer(TIMER_BREATH);
  ApplySettings();
}

void Engine::OnBreathTick() {
  if (breathStart_ < 0) return;
  const Breath::Phase p = Breath::At(NowMs() - breathStart_).phase;
  if (p != breathPhase_) {
    breathPhase_ = p;
    if (p != Breath::Ready)
      for (Remote& r : r_)
        if (r.p.Connected()) r.p.PlayBreath(p == Breath::In ? 0 : p == Breath::More ? 1 : p == Breath::Out ? 2 : 3);
    if (p == Breath::Done) {
      Buzz(1, kWaveSubtle);
      breathStart_ = -1;
      os_.StopTimer(TIMER_BREATH);
      ApplySettings();
      return;
    }
  }
  os_.LiveChanged();
}

// Once per charge: a message now, and three pulses when the remote is next in the hand.
void Engine::CheckBattery(Remote& r) {
  const int b = r.p.Battery();
  if (!r.p.Connected()) return;
  if (r.p.Charging() || b > 25) {
    r.batteryLow = r.batteryBuzz = false;
  } else if (b >= 0 && b < 15 && s_.batteryAlarm && !r.batteryLow) {
    r.batteryLow = r.batteryBuzz = true;
    const std::wstring name = r.model == SPOTLIGHT_1 ? L"Spotlight 1" : L"Spotlight 2";
    Log("app: battery of the %s is low (%d%%)", Narrow(name).c_str(), b);
    os_.Notify((name + Tr(L": battery low", L": Akku fast leer")).c_str(),
            (Tr(L"Only ", L"Noch ") + std::to_wstring(b) +
             Tr(L"% left. Please charge it soon.", L" %. Bitte bald aufladen.")).c_str());
  }
  if (!s_.batteryAlarm) r.batteryBuzz = false;
}

void Engine::OnClock() {
  const int now = os_.LocalMinutes();
  const bool due = ClockReached(lastClock_, now, s_.alarmAt);
  lastClock_ = now;
  if (!due) return;
  Log("app: alarm at %02d:%02d", s_.alarmAt / 60, s_.alarmAt % 60);
  wchar_t at[16];
  swprintf(at, 16, L"%d:%02d", s_.alarmAt / 60, s_.alarmAt % 60);
  FlashClock(10000, at);
  if (!os_.PresentationRunning())
    os_.Notify((std::wstring(Tr(L"It is ", L"Es ist ")) + at + Tr(L"", L" Uhr")).c_str(),
            Tr(L"The alarm you set in Freelight.", L"Dein Alarm aus Freelight."));
  s_.alarmAt = -1;  // once
  StopBreath();
  Buzz(4);
  PrefsChanged();
}

// The Spotlight 2 only vibrates softly, so what matters is also hard to miss on the presenter's
// own screen: the clock is twice as large for a while and blinks once a second.
void Engine::FlashClock(int ms, const std::wstring& text) {
  flashUntil_ = NowMs() + ms;
  flashText_ = text;
  os_.StartTimer(TIMER_FLASH, 500);
  UpdateTimerWindow();
}

// What the clock shows. Where, and whether at all, is up to the platform.
void Engine::UpdateTimerWindow() {
  ClockView v;
  v.x = s_.clockX;
  v.y = s_.clockY;
  std::wstring& text = v.text;
  ClockLook& look = v.look;
  if (s_.ownScreen == 1 && talk_.Running()) {
    const double left = talk_.Left(NowMs());
    const int sec = left >= 0 ? int((left + 999) / 1000) : int(-left / 1000);
    wchar_t t[24];
    swprintf(t, 24, L"%ls%d:%02d", left < 0 ? L"+" : L"", sec / 60, sec % 60);
    text = t;
    const int soon = std::max(s_.remind1, s_.remind2);
    look = left < 0 ? ClockLook::Over : left <= soon * 60000. ? ClockLook::Soon : ClockLook::Plain;
  } else if (s_.ownScreen == 2) {
    const int now = os_.LocalMinutes();
    wchar_t t[16];
    swprintf(t, 16, L"%d:%02d", now / 60, now % 60);
    text = t;
  }
  const bool flash = NowMs() < flashUntil_ && s_.ownScreen != 0;
  if (flash) {
    if (!flashText_.empty() && !(s_.ownScreen == 1 && talk_.Running())) {
      text = flashText_;
      look = ClockLook::Over;
    }
    if (os_.AnimationsOn() && int((flashUntil_ - NowMs()) / 500) % 2)
      look = look == ClockLook::Over ? ClockLook::Flash : ClockLook::Plain;
  }
  if (text.empty()) return os_.HideClock();
  v.big = flash;
  os_.ShowClock(v);
}

// Vibrates in every connected remote, whichever is in the hand, or only in one.
void Engine::Buzz(int pulses, uint8_t wave, Remote* only, bool asSet) {
  if (s_.haptics == HapticMode::Off) {
    const int ms = pulses * 1000 + 4000;  // resting remotes take a moment
    buzzUntil_ = NowMs() + ms;
    for (Remote& r : r_) r.p.Configure(PresenterConfig(r.model));
    os_.StartTimer(TIMER_BUZZ_END, ms + 50);
  }
  for (Remote& r : r_) {
    if (!r.p.Connected() || (only && only != &r)) continue;
    if (asSet || wave == kWaveSubtle) r.p.PlayHaptic(wave);
    else r.p.PlayAlarm(pulses, pulses >= 4);  // four pulses: time is up
  }
}

void Engine::Do(Remote& r, KeyAction a, Gesture g) {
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
    os_.Toast(EffectName(next));
    UpdateEffect();
    return;
  }
  switch (a) {
    case KeyAction::MouseClick: os_.MouseClick(); break;
    case KeyAction::PageBack:
    case KeyAction::PreviousSlide: SendKeyTap(VK_LEFT); SlideTurned(); break;
    case KeyAction::PageForward:
    case KeyAction::NextSlide: SendKeyTap(VK_RIGHT); SlideTurned(); break;
    case KeyAction::FirstSlide: SendKeyTap(VK_HOME); SlideTurned(); break;
    case KeyAction::LastSlide: SendKeyTap(VK_END); SlideTurned(); break;
    case KeyAction::Custom: {
      const uint16_t chord = s_.keys[r.model].chord[g];
      os_.SendOwnKey(chord);
      if ((chord >= VK_PRIOR && chord <= VK_DOWN) || chord == VK_SPACE || chord == VK_RETURN) SlideTurned();
      break;
    }
    case KeyAction::StartShow: SendKeyTap(VK_F5); break;
    case KeyAction::ContinueShow: os_.SendChord(CHORD_SHIFT | VK_F5); break;
    case KeyAction::EndShow: SendKeyTap(VK_ESCAPE); break;
    case KeyAction::BlackScreen: SendKeyTap('B'); break;
    case KeyAction::WhiteScreen: SendKeyTap('W'); break;
    case KeyAction::VolumeUp: SendKeyTap(VK_VOLUME_UP); break;
    case KeyAction::VolumeDown: SendKeyTap(VK_VOLUME_DOWN); break;
    case KeyAction::Mute: SendKeyTap(VK_VOLUME_MUTE); break;
    case KeyAction::PlayPause: SendKeyTap(VK_MEDIA_PLAY_PAUSE); break;
    case KeyAction::ClearDrawing: os_.ClearInk(); break;
    case KeyAction::RestartTimer: StartTimer(); break;
    case KeyAction::Breathe:
      if (NowMs() - breathEnd_ > 900) ToggleBreath();  // else this very press has just ended it
      break;
    case KeyAction::NextEffect: {
      Effect& light = s_.keys[r.model].light;
      light = HoldAfter(r, a);
      r.holdFx = Effect::None;
      os_.Toast(EffectName(light));
      PrefsChanged();
      break;
    }
    default: break;
  }
}

// -------------------------------------------------------------------------- input
void Engine::OnRemoteMotion(Remote& r) {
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
    os_.StartTimer(TIMER_MOTION, 40);
    if (!wasHeld) {
      if (!(r.buttons & BTN_HARD)) OnHold(r);
      r.p.Activity();  // the remote is awake: a good moment to check its setup
      os_.LiveChanged();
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
  os_.StartTimer(TIMER_MOTION, 60);
  if (r.p.Connected() && now - r.lastNudge > 2000) {
    r.lastNudge = now;
    r.p.Reconfigure();
  } else if (!r.p.Connected() && now - r.lastNudge > 4000) {
    r.lastNudge = now;
    r.p.Rescan();
  }
  UpdateEffect();
}

// The remote this input came from, or null.
Engine::Remote* Engine::Heard(Source from, bool pointer) {
  Remote* r = from == Source::Other ? nullptr : &r_[from == Source::Spotlight1 ? SPOTLIGHT_1 : SPOTLIGHT_2];
  // Not connected, but something came from the remote or its receiver: the remote may just
  // have woken up, so look for it now instead of at the next (much later) retry.
  // A mouse on a shared receiver is no such sign, so look less often then.
  const double patience = from == Source::SharedReceiver && pointer ? 15000 : 2000;
  if (r && !r->p.Connected() && !r->p.Paused() && NowMs() - r->lastNudge > patience) {
    r->lastNudge = NowMs();
    r->p.Rescan();
  }
  return r;
}

// Behind a shared receiver keys and clicks could come from another device.
bool Engine::Sure(const Remote* r, Source from) const {
  return r && (from != Source::SharedReceiver || (r->p.Connected() && !r->p.ReceiverShared()));
}

// Unless it is live, the magnifier shows a still picture: take new ones once the screen has changed.
void Engine::ScreenChanges() {
  screenChanged_ = NowMs();
  ArmLens();
}

// Slides also move on with a click, Enter or the up and down keys. Elsewhere those mean
// something else, so drawings only go away for them while a show is in front.
void Engine::MaybeNextSlide() {
  if (s_.clearInkOnSlide && os_.HasInk() && os_.ShowInFront()) os_.ClearInk();
}

void Engine::OnPointer(Source from, const PointerReport& m) {
  Remote* r = Heard(from, true);
  const bool sure = Sure(r, from);
  if (m.leftUp || m.wheel) ScreenChanges();
  if (m.leftUp) MaybeNextSlide();
  if (!r) return;
  if (m.leftDown && sure) {  // its own click
    ShowNav(*r, BTN_TAP);
    Tell(*r, G_TAP, KeyAction::Default);
  }
  const bool moved = m.dx || m.dy;
  // With the light press left to the remote, every motion report counts (even one that
  // did not move: the gyro is on, so the button is held), and so does motion through a
  // receiver that only the presenter uses.
  const bool motionMode = r->p.LightFromMotion();
  if (moved || (motionMode && m.noButtonFlags)) {
    r->heldPath += std::abs(m.dx) + std::abs(m.dy);
    areaPath_ += std::abs(m.dx) + std::abs(m.dy);
    if (from != Source::SharedReceiver || (motionMode && !r->p.ReceiverShared())) OnRemoteMotion(*r);
    if (boxed_) KeepInShow();
  }
}

void Engine::OnKey(Source from, uint16_t vk, bool down) {
  Remote* r = Heard(from, false);
  const bool sure = Sure(r, from);
  if (!down) return;
  if (r) {  // from the remote itself
    if (keyLogs_ < 12) {
      ++keyLogs_;
      Log("app: Spotlight %d sent key %02X", r->model == SPOTLIGHT_1 ? 1 : 2, vk);
    }
    const bool turns = vk == VK_LEFT || vk == VK_PRIOR || vk == VK_RIGHT || vk == VK_NEXT;
    if (sure && (vk == VK_LEFT || vk == VK_PRIOR)) ShowNav(*r, BTN_BACK), Tell(*r, G_BACK, KeyAction::Default);
    if (sure && (vk == VK_RIGHT || vk == VK_NEXT)) ShowNav(*r, BTN_NEXT), Tell(*r, G_NEXT, KeyAction::Default);
    // Whoever sent it: the slides move on, and that is what the timer waits for.
    if (!sure && (vk == VK_RIGHT || vk == VK_NEXT) && os_.PresentationRunning()) OnSlideButton(true);
    if (turns && (sure || os_.ShowOpen())) SlideTurned();
  }
  switch (vk) {
    case VK_ESCAPE:
      Unfreeze();
      if (latched_ != Effect::None) {
        latched_ = Effect::None;
        UpdateEffect();
      }
      if (os_.HasInk()) os_.ClearInk();
      break;
    case VK_LEFT:
    case VK_RIGHT:
    case VK_PRIOR:
    case VK_NEXT:
    case VK_SPACE:
    case VK_HOME:
    case VK_END:
    case VK_F5:
      ScreenChanges();
      if (s_.clearInkOnSlide && os_.HasInk()) os_.ClearInk();
      break;
    case VK_RETURN:
    case VK_UP:
    case VK_DOWN:
      MaybeNextSlide();
      [[fallthrough]];
    case 'B':
    case 'W':
      ScreenChanges();
      break;
  }
}

// -------------------------------------------------------------------------- events
// Nothing is held any more, whatever the remote said last.
void Engine::Released(Remote& r) {
  r.buttons = 0;
  r.repeat = KeyAction::Default;
  r.presses.Drop();
  EndMove(r);
  frozen_ = Effect::None;  // nothing might be left to end it with
  r.motionUntil = r.holdHardUntil = 0;
  r.motionBurst = 0;
}

void Engine::OnRemoteEvent(WPARAM w, LPARAM l) {
  Remote& r = r_[Clamp(int(w >> 8), 0, MODEL_COUNT - 1)];
  switch (w & 0xFF) {
    case PE_BUTTONS:
      OnButtons(r, l);
      break;
    case PE_DISCONNECTED:
      Released(r);
      [[fallthrough]];
    case PE_CONNECTED:
      UpdateEffect();
      os_.StatusChanged();
      CheckBattery(r);
      break;
    case PE_MOVE:
      OnMove(r, GET_X_LPARAM(l), GET_Y_LPARAM(l));
      break;
    default:
      os_.StatusChanged();
      CheckBattery(r);
      break;
  }
}

void Engine::OnTimer(TimerId id) {
  switch (id) {
    case TIMER_HOLD:
      os_.StopTimer(TIMER_HOLD);
      UpdateEffect();
      break;
    case TIMER_NAV:
      os_.StopTimer(TIMER_NAV);
      for (Remote& r : r_) {
        r.presses.Tick(NowMs());
        if (r.presses.Waiting()) os_.StartTimer(TIMER_NAV, 20);
      }
      break;
    case TIMER_LENS:
      os_.StopTimer(TIMER_LENS);
      if (shown_ == Effect::Magnifier) os_.RefreshLens();
      ArmLens();
      break;
    case TIMER_TALK:
      OnTalkTick();
      break;
    case TIMER_BREATH:
      OnBreathTick();
      break;
    case TIMER_MOVE:
      os_.StopTimer(TIMER_MOVE);
      for (Remote& r : r_)
        if (r.dragging) {  // moving on starts a new drag, should the hold still last
          os_.MouseButton(false);
          r.dragging = false;
          r.moveX = r.moveY = 0;
        }
      break;
    case TIMER_CLOCK:
      OnClock();
      break;
    case TIMER_FLASH:
      if (NowMs() >= flashUntil_) os_.StopTimer(TIMER_FLASH);
      UpdateTimerWindow();
      break;
    case TIMER_SCREEN:
      UpdateTimerWindow();
      break;
    case TIMER_BUZZ_END:
      os_.StopTimer(TIMER_BUZZ_END);
      for (Remote& r : r_) r.p.Configure(PresenterConfig(r.model));
      break;
    case TIMER_FEEL:
      os_.StopTimer(TIMER_FEEL);
      if (breathStart_ < 0) {
        if (s_.hapticStrength != feltStrength_) Buzz(1, kWaveSharp, &r_[SPOTLIGHT_1]);
        if (s_.hapticStep != feltStep_) Buzz(1, kWaveSharp, &r_[SPOTLIGHT_2], true);
      }
      feltStrength_ = s_.hapticStrength;
      feltStep_ = s_.hapticStep;
      break;
    case TIMER_NAV_LIT:
      os_.StopTimer(TIMER_NAV_LIT);
      os_.LiveChanged();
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
      if (!more) os_.StopTimer(TIMER_REPEAT);
      break;
    }
    case TIMER_MOTION:
      if (NowMs() >= r_[0].motionUntil && NowMs() >= r_[1].motionUntil) os_.StopTimer(TIMER_MOTION);
      os_.LiveChanged();  // the live test shows the light press let go
      UpdateEffect();
      break;
    case TIMER_SAVE:
      os_.StopTimer(TIMER_SAVE);
      os_.SaveSettings(s_);
      break;
  }
}
