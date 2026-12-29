// SPDX-License-Identifier: MIT
// What every frame of the overlay decides, apart from the windows: how far each screen is dimmed, how
// visible the message is, which windows show, and when it is all over. Plain C++, so that
// tests/test_mac_overlay.mm can check that nothing ever stays on the screen.
#pragma once
#include "../src/look.h"

class Fades {
 public:
  void Reset(size_t screens) { *this = Fades(), dim_.assign(screens, 0.f); }
  void Start() { last_ = 0; }  // the next frame is the first one after a break
  void ShowToast(int screen, double until) { toastOn_ = screen, toastUntil_ = until; }
  void EndToast() { toastUntil_ = 0; }

  // want: an effect is on. at: the screen with the pointer; only that one is dimmed, the one it has
  // left fades out. stalled: the screen does not tick, so go straight to the end of every fade.
  // False: nothing is shown any more, and no further frame is needed.
  bool Frame(double now, bool want, int at, bool stalled) {
    float dt = float(now - last_);
    if (last_ == 0 || dt > 50.f) dt = 16.f;
    if (stalled) dt = 1000.f;
    last_ = now;
    toastWanted_ = toastOn_ >= 0 && toastUntil_ > now;
    toast_ = toastOn_ < 0 ? 0.f : FadeStep(toast_, toastWanted_ ? 1.f : 0.f, dt);
    bool any = false;
    for (size_t i = 0; i < dim_.size(); ++i) {
      dim_[i] = FadeStep(dim_[i], want && int(i) == at ? 1.f : 0.f, dt);
      any |= Shown(i);
    }
    return any;
  }

  float Dim(size_t i) const { return dim_[i]; }
  float Toast() const { return toast_; }
  int ToastOn() const { return toastOn_; }  // the screen, or -1
  bool Shown(size_t i) const { return dim_[i] > 0.f || (toastOn_ == int(i) && (toast_ > 0.f || toastWanted_)); }

 private:
  std::vector<float> dim_;
  int toastOn_ = -1;
  bool toastWanted_ = false;
  float toast_ = 0.f;
  double toastUntil_ = 0, last_ = 0;
};
