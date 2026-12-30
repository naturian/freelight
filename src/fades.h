// SPDX-License-Identifier: MIT
// What every frame of the overlay decides, apart from the windows: how visible everything is and on
// which screen, which windows show, and when it is all over; and when the magnifier needs a new
// picture. For macOS and Linux; plain C++, so that tests/test_mac_overlay.mm and tests/test_rules.cpp can
// check that nothing ever stays on the screen.
#pragma once
#include "look.h"

class Fades {
 public:
  struct Want {
    bool dim = false, lens = false, dot = false;
  };

  void Reset(size_t screens) { *this = Fades(), dim_.assign(screens, 0.f), inked_.assign(screens, false); }
  void Start() { last_ = 0; }  // the next frame is the first one after a break
  void ShowToast(int screen, double until) { toastOn_ = screen, toastUntil_ = until; }
  void EndToast() { toastUntil_ = 0; }

  // Ink is there at once and stays, without any frames, until it is cleared.
  void Inked(size_t screen) { inked_[screen] = true, ink_ = 1.f, clearing_ = false; }
  void ClearInk() { clearing_ = HasInk(); }
  void DropInk() { std::fill(inked_.begin(), inked_.end(), false), ink_ = 0.f, clearing_ = false; }
  bool HasInk() const { return std::find(inked_.begin(), inked_.end(), true) != inked_.end(); }
  bool Clearing() const { return clearing_; }

  // want: what the effect shows. at: the screen with the pointer. Only that one is dimmed, the one it
  // has left fades out; the lens and the dot go along. What is not wanted fades out where it is.
  // stalled: the screen does not tick, so go straight to the end of every fade.
  // False: nothing moves any more, and no further frame is needed.
  bool Frame(double now, Want want, int at, bool stalled) {
    float dt = float(now - last_);
    // After a hiccup no jump. But a slow PC, whose every frame is late, must not fade in slow motion.
    dt = last_ == 0 ? 16.f : std::min(dt, 50.f);
    if (stalled) dt = 1000.f;
    last_ = now;
    if (at < 0) want = Want();
    toastWanted_ = toastOn_ >= 0 && toastUntil_ > now;
    toast_ = toastOn_ < 0 ? 0.f : FadeStep(toast_, toastWanted_ ? 1.f : 0.f, dt);
    if (want.lens) lensOn_ = at;
    if (want.dot) dotOn_ = at;
    lens_ = FadeStep(lens_, want.lens ? 1.f : 0.f, dt);
    dot_ = FadeStep(dot_, want.dot ? 1.f : 0.f, dt);
    if (clearing_ && (ink_ = FadeStep(ink_, 0.f, dt)) <= 0.f) DropInk();
    bool any = toast_ > 0.f || toastWanted_ || lens_ > 0.f || dot_ > 0.f || clearing_;
    for (size_t i = 0; i < dim_.size(); ++i) {
      dim_[i] = FadeStep(dim_[i], want.dim && int(i) == at ? 1.f : 0.f, dt);
      any |= dim_[i] > 0.f;
    }
    return any;
  }

  float Dim(size_t i) const { return dim_[i]; }
  float Lens() const { return lens_; }
  float Dot() const { return dot_; }
  float Ink() const { return ink_; }
  float Toast() const { return toast_; }
  int LensOn() const { return lensOn_; }  // the screen, or -1
  int DotOn() const { return dotOn_; }
  int ToastOn() const { return toastOn_; }
  bool Shown(size_t i) const {
    const int s = int(i);
    return dim_[i] > 0.f || inked_[i] || (lensOn_ == s && lens_ > 0.f) || (dotOn_ == s && dot_ > 0.f) ||
           (toastOn_ == s && (toast_ > 0.f || toastWanted_));
  }

 private:
  std::vector<float> dim_;
  std::vector<bool> inked_;
  float lens_ = 0.f, dot_ = 0.f, ink_ = 0.f, toast_ = 0.f;
  int lensOn_ = -1, dotOn_ = -1, toastOn_ = -1;
  bool clearing_ = false, toastWanted_ = false;
  double toastUntil_ = 0, last_ = 0;
};

// The magnifier shows a still picture of one screen. It comes a moment after it was asked for, and by
// then the effect may be over or the pointer on another screen.
class PictureWish {
 public:
  // In every frame that wants the lens there. True: ask for a picture, and call Came with Number().
  bool Want(int screen, double now) {
    if (asked_ && askedFor_ == screen && now - askedAt_ < kLost) return false;
    if (!stale_ && Has(screen)) return false;
    if (!stale_ && failedFor_ == screen) return false;  // until the slide or the effect changes
    asked_ = true, stale_ = false;
    askedFor_ = screen, askedAt_ = now, failedFor_ = -1;
    ++number_;
    return true;
  }
  int Number() const { return number_; }
  void Refresh() { stale_ = true; }  // the old one stays until the new one is there
  // False: nobody is waiting for this one any more.
  bool Came(int number, bool ok) {
    if (!asked_ || number != number_) return false;
    asked_ = false;
    if (ok) have_ = askedFor_;
    else failedFor_ = askedFor_;
    return true;
  }
  bool Has(int screen) const { return have_ >= 0 && have_ == screen; }
  bool Idle() const { return have_ < 0 && !asked_ && failedFor_ < 0; }
  void Forget() { asked_ = stale_ = false, have_ = failedFor_ = -1; }

 private:
  static constexpr double kLost = 3000;  // ms; then it will not come any more
  int number_ = 0, askedFor_ = -1, have_ = -1, failedFor_ = -1;
  double askedAt_ = 0;
  bool asked_ = false, stale_ = false;
};
