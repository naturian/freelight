// SPDX-License-Identifier: MIT
// Tells single from double presses. No Windows calls: time comes in as a parameter, so this
// can be tested on its own.
#pragma once
#include <functional>

class PressLogic {
 public:
  enum Button { Highlight = 0, Back, Next };

  // Does what the button is set up to do: once pressed, or twice.
  std::function<void(Button, bool twice)> fire;

  // The remote reports a short press when it is over. People tap the highlight button more
  // slowly than they page through slides.
  static double Window(Button b) { return b == Highlight ? 700 : 350; }

  // hasDouble: the button has a double-press action. overtakes: that action ends up in the
  // same place even if the single one ran first (first slide after previous slide), so the
  // first press need not wait. Returns how long until Tick is needed (0 = not at all).
  double Press(Button b, bool hasDouble, bool overtakes, double now) {
    if (pending_ == int(b) && now < deadline_) {
      pending_ = -1;
      fire(b, true);
      return 0;
    }
    Flush();
    if (!hasDouble) {
      last_ = -1;
      fire(b, false);
      return 0;
    }
    if (overtakes) {
      const bool second = last_ == int(b) && now - lastAt_ < Window(b);
      last_ = second ? -1 : int(b);
      lastAt_ = now;
      fire(b, second);
      return 0;
    }
    last_ = -1;
    pending_ = int(b);
    deadline_ = now + Window(b);
    return Window(b);
  }
  // The remote itself reported a double press.
  void Twice(Button b, bool hasDouble) {
    Flush();
    last_ = -1;
    if (hasDouble) {
      fire(b, true);
    } else {
      fire(b, false);
      fire(b, false);
    }
  }
  void Tick(double now) {
    if (now >= deadline_) Flush();
  }
  void Flush() {  // no second press follows any more
    if (pending_ < 0) return;
    const Button b = Button(pending_);
    pending_ = -1;
    fire(b, false);
  }
  void Drop() { pending_ = last_ = -1; }
  bool Waiting() const { return pending_ >= 0; }

 private:
  int pending_ = -1, last_ = -1;
  double deadline_ = 0, lastAt_ = -1e9;
};
