// SPDX-License-Identifier: MIT
// The on-screen effects on macOS: one click-through window per screen that never takes focus.
// Plain C++, so that .cpp and .mm files can include it. All calls on the main thread.
#pragma once
#include "../src/common.h"
#include "../src/settings.h"
#include "../src/slide_watch.h"

class MacOverlay {
 public:
  bool Start();  // after NSApplication exists; false without it. Nothing is shown yet.
  void Stop();   // takes everything off the screen at once
  void SetLook(const Settings& s);
  // True for every effect. The magnifier needs the permission "Screen Recording"; without it nothing is
  // shown, and needsScreenRecording says so.
  static bool CanShow(Effect) { return true; }
  static bool MayRecord();        // that permission. Never asks the user for it.
  void SetArea(Area a);           // see Platform
  void SetEffect(Effect e);       // Effect::None hides
  void Toast(const std::wstring& text);  // an empty one ends it
  void ClearInk();                // it fades out
  bool HasInk() const;
  void RefreshLens();             // the screen has changed: take a new picture for the magnifier
  // The effects do not leave this screen, as CGDisplayBounds has it. Empty: they go everywhere.
  void KeepIn(double x, double y, double w, double h);
  void DisplayChanged();  // screens came, went or changed

  // Hides the mouse pointer while an effect shows, or brings it back. With the magnifier it only goes while there
  // is a lens to see instead: its picture may come late, or never.
  void HideCursor(bool hide);
  std::function<void(bool hide)> hidePointer;  // does it (maccursor)

  // Looks up the screens ahead of time, else the first lens comes later. That may be when macOS asks the user once
  // more whether we may record the screen: only do it if the magnifier is used, and never during a show.
  static bool LensPrepared();
  static void PrepareLens();

  // The windows and screens there are, for the presenter view: the effects are also shown on the slide there. Finding it takes
  // the permission "Screen Recording", too; without it, or without this, there is just no such copy.
  std::function<void(std::vector<WindowBox>*, std::vector<DisplayBox>*)> lookAround;
  // The place in the show for this point of the slide in the presenter view, both as the list of windows has them. False: it is
  // not on that slide, or nobody knows where that is.
  bool InShow(double* x, double* y) const;

  // Called once, when the magnifier is wanted and the permission is missing: not during SetEffect but
  // right after it. A show may be running, so this is not the moment for a window.
  std::function<void()> needsScreenRecording;

  struct Impl;

 private:
  Impl* impl_ = nullptr;
};
