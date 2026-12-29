// SPDX-License-Identifier: MIT
// The talk timer and the breathing exercise. No Windows calls: time comes in as a parameter
// (milliseconds), so this can be tested on its own.
#pragma once

class TalkTimer {
 public:
  enum Alert { None = 0, Reminder, End };

  // Length and reminders (minutes before the end, 0 = off). A change while the timer is
  // running does not set off the reminders it skips.
  void Set(int minutes, int remind1, int remind2, double now) {
    if (minutes == minutes_ && remind1 == remind_[0] && remind2 == remind_[1]) return;
    minutes_ = minutes;
    remind_[0] = remind1;
    remind_[1] = remind2;
    if (running_) last_ = Left(now);
  }
  void Start(double now) {
    running_ = true;
    start_ = now;
    last_ = Left(now);
  }
  void Stop() { running_ = false; }
  bool Running() const { return running_; }
  double Left(double now) const { return start_ + minutes_ * 60000. - now; }  // < 0: over time

  // What has come due since the last call. If several have (the PC slept), the last one counts.
  Alert Tick(double now) {
    if (!running_) return None;
    const double left = Left(now);
    Alert a = None;
    for (int m : remind_)
      if (m > 0 && last_ > m * 60000. && left <= m * 60000.) a = Reminder;
    if (last_ > 0 && left <= 0) a = End;
    last_ = left;
    return a;
  }

 private:
  bool running_ = false;
  int minutes_ = 30, remind_[2] = {5, 0};
  double start_ = 0, last_ = 0;
};

// A short lead-in, then six slow breaths: 4 s in, 2 s hold, 6 s out. 75 seconds in all.
struct Breath {
  enum Phase { Ready = 0, In, Hold, Out, Done };
  Phase phase = Done;
  float size = 0;  // how full the lungs are, 0..1

  static constexpr double kLead = 3000, kIn = 4000, kHold = 2000, kOut = 6000;
  static constexpr int kRounds = 6;

  static Breath At(double ms) {
    Breath b;
    if (ms < 0) return b;
    if (ms < kLead) {
      b.phase = Ready;
      return b;
    }
    ms -= kLead;
    const double round = kIn + kHold + kOut;
    if (ms >= kRounds * round) return b;
    ms -= int(ms / round) * round;
    const auto ease = [](double t) { return float(t * t * (3 - 2 * t)); };
    if (ms < kIn) {
      b.phase = In;
      b.size = ease(ms / kIn);
    } else if (ms < kIn + kHold) {
      b.phase = Hold;
      b.size = 1;
    } else {
      b.phase = Out;
      b.size = 1 - ease((ms - kIn - kHold) / kOut);
    }
    return b;
  }
};
