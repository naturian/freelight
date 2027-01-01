// SPDX-License-Identifier: MIT
// The talk timer and the breathing exercise. No Windows calls: time comes in as a parameter
// (milliseconds), so this can be tested on its own.
#pragma once

class TalkTimer {
 public:
  enum Alert { None = 0, Reminder, End, Gone };  // Gone: it has stopped by itself
  static constexpr double kGone = 3 * 60000.;    // a presentation closed this long is over

  // Length and reminders (minutes before the end, 0 = off). A change while the timer is
  // running does not set off the reminders it skips.
  void Set(int minutes, int remind1, int remind2, double now) {
    if (minutes == minutes_ && remind1 == remind_[0] && remind2 == remind_[1]) return;
    minutes_ = minutes;
    remind_[0] = remind1;
    remind_[1] = remind2;
    if (running_) last_ = Left(now);
  }
  // showing: a presentation is on the screen. The timer then belongs to it and ends with it.
  void Start(double now, bool showing) {
    running_ = true;
    had_ = showing;
    byHand_ = !showing;
    seen_ = now;
    start_ = now;
    last_ = Left(now);
  }
  // Next was pressed: starts the timer once per presentation. True if it did.
  bool Next(double now, bool showing) {
    if (running_ || had_ || !showing) return false;
    Start(now, true);
    return true;
  }
  void Stop() { running_ = false; }  // stays off for the rest of this presentation
  void Forget() { had_ = running_; }
  bool Busy() const { return running_ || had_; }  // needs Tick
  bool Running() const { return running_; }
  double Left(double now) const { return start_ + minutes_ * 60000. - now; }  // < 0: over time

  // What has come due since the last call. If several have (the PC slept), the last one counts.
  Alert Tick(double now, bool showing) {
    if (showing) {
      seen_ = now;
      if (running_) had_ = true, byHand_ = false;
    } else if (!byHand_ && now - seen_ > kGone) {
      had_ = false;
      if (running_) return Stop(), Gone;
    }
    if (!running_) return None;
    const double left = Left(now);
    Alert a = None;
    for (int m : remind_)
      if (m > 0 && last_ > m * 60000. && left <= m * 60000.) a = Reminder;
    if (last_ > 0 && left <= 0) a = End;
    last_ = left;
    if (byHand_ && left < -10 * 60000.) return Stop(), Gone;
    return a;
  }

 private:
  bool running_ = false;
  bool had_ = false;     // this presentation has had its timer
  bool byHand_ = false;  // started without a presentation
  int minutes_ = 30, remind_[2] = {5, 0};
  double start_ = 0, last_ = 0, seen_ = 0;
};

// Has the clock reached "alarm" since the last look? All in minutes since midnight. After a
// longer gap (the PC slept) the moment has passed, and vibrating late would only confuse.
inline bool ClockReached(int last, int now, int alarm) {
  if (alarm < 0) return false;
  const int gone = (now - last + 1440) % 1440, until = (alarm - last + 1440) % 1440;
  return gone > 0 && gone <= 10 && until > 0 && until <= gone;
}

// The "physiological sigh": breathe in, a little more on top, then out slowly. After a short
// lead-in four rounds of it.
struct Breath {
  enum Phase { Ready = 0, In, More, Out, Done };
  Phase phase = Done;
  float size = 0;  // how full the lungs are, 0..1
  int round = 0;   // 0..kRounds - 1

  static constexpr double kLead = 5000, kIn = 4600, kMore = 2300, kOut = 9700;
  static constexpr int kRounds = 4;  // of 16.6 s: as long as the Spotlight 2's own vibration for it
  static constexpr double kAll = kLead + kRounds * (kIn + kMore + kOut);
  static constexpr float kFirst = 0.56f;  // as full as the first breath makes them

  static Breath At(double ms) {
    Breath b;
    if (ms < 0) return b;
    if (ms < kLead) {
      b.phase = Ready;
      return b;
    }
    if (ms >= kAll) return b;
    ms -= kLead;
    const double round = kIn + kMore + kOut;
    b.round = int(ms / round);
    ms -= b.round * round;
    const auto ease = [](double t) { return float(t * t * (3 - 2 * t)); };
    if (ms < kIn) {
      b.phase = In;
      b.size = kFirst * ease(ms / kIn);
    } else if (ms < kIn + kMore) {
      b.phase = More;
      b.size = kFirst + (1 - kFirst) * ease((ms - kIn) / kMore);
    } else {
      b.phase = Out;
      b.size = 1 - ease((ms - kIn - kMore) / kOut);
    }
    return b;
  }
  bool Filling() const { return phase == In || phase == More; }
};
