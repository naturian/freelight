// SPDX-License-Identifier: MIT
// Single and double presses, the talk timer and the breathing exercise, with made-up times.
#include <cstdio>
#include <string>

#ifdef _WIN32
#include "../src/cursor.h"
#endif
#include "../src/nav.h"
#include "../src/talk.h"
#include "../src/breath_run.h"

int main() {
  std::string log;
  PressLogic n;
  n.fire = [&](PressLogic::Button b, bool twice) { log += std::string(1, "HBN"[b]) + (twice ? "2 " : "1 "); };
  int bad = 0;
  auto is = [&](const char* what, const std::string& want) {
    printf("  %s  %s: %s\n", log == want ? "ok  " : "FAIL", what, log.c_str());
    bad += log != want;
    log.clear();
  };
  const auto H = PressLogic::Highlight, B = PressLogic::Back, N = PressLogic::Next;
  n.Press(N, false, false, 0); n.Press(N, false, false, 50);
  is("no double action: every press counts", "N1 N1 ");
  n.Press(B, true, true, 1000); is("first slide: single press at once", "B1 ");
  n.Press(B, true, true, 1200); is("first slide: second press jumps", "B2 ");
  n.Press(B, true, true, 1300); is("a third press starts over", "B1 ");
  n.Press(B, true, true, 2000); n.Press(B, true, true, 2600); is("too slow for a double press", "B1 B1 ");
  double w = n.Press(N, true, false, 4000); is("black screen: waits", "");
  n.Tick(4100); is("still waits", "");
  n.Tick(4000 + w); is("then runs the single action", "N1 ");
  n.Press(N, true, false, 5000); n.Press(N, true, false, 5200); n.Tick(5600); is("double press only", "N2 ");
  n.Press(N, true, false, 6000); n.Press(B, false, false, 6100); n.Tick(6500); is("another button in between keeps the order", "N1 B1 ");
  n.Press(B, true, true, 7000); n.Press(N, true, true, 7100); n.Press(B, true, true, 7200); is("back, next, back is no double press", "B1 N1 B1 ");
  n.Press(H, true, false, 9000); n.Press(H, true, false, 9640); is("a slow double tap on the highlight button", "H2 ");
  n.Tick(9999); is("nothing left over", "");
  n.Twice(H, true); is("double tap reported by the remote", "H2 ");
  n.Twice(H, false); is("... without a double action: two taps", "H1 H1 ");
  n.Press(H, true, false, 11000); n.Drop(); n.Tick(12000); is("dropped", "");
  // timer: one letter per alert
  TalkTimer t;
  const double M = 60000;
  auto run = [&](double from, double to, bool showing = true) {
    for (double at = from; at <= to; at += 500)
      if (const auto a = t.Tick(at, showing)) log += (a == TalkTimer::End ? "E" : a == TalkTimer::Gone ? "G" : "R") + std::to_string(int(at / M)) + " ";
  };
  run(0, 5 * M); is("timer off: silent", "");
  t.Set(30, 5, 1, 0); t.Start(0, true); run(0, 40 * M); is("reminders and the end, once each", "R25 R29 E30 ");
  t.Set(10, 0, 0, 0); t.Start(0, true); run(0, 20 * M); is("only the end", "E10 ");
  t.Set(5, 5, 10, 0); t.Start(0, true); run(0, 6 * M); is("reminders longer than the talk", "E5 ");
  t.Set(60, 5, 0, 0); t.Start(0, true); run(0, 20 * M); t.Set(23, 5, 0, 20 * M); run(20 * M, 30 * M);
  is("shortened while running: no false reminder", "E23 ");
  t.Set(30, 5, 0, 0); t.Start(0, true); run(0, M); run(50 * M, 51 * M); is("the PC slept through it", "E50 ");
  t.Stop(); run(0, 40 * M); is("stopped", "");
  auto next = [&](double at, bool showing = true) { log += t.Next(at, showing) ? "start " : "- "; };
  TalkTimer fresh;
  t = fresh; next(0, false); next(0); next(M); is("starts with the first Next in a presentation", "- start - ");
  t.Stop(); next(2 * M); is("stopped by hand: stays off in this presentation", "- ");
  run(2 * M, 10 * M, false); next(20 * M); is("... but not in the next one", "start ");
  run(20 * M, 23 * M); run(23 * M, 30 * M, false); next(33 * M); is("closed after a rehearsal: new timer for the talk", "G26 start ");
  run(33 * M, 40 * M); run(40 * M, 42 * M, false); run(42 * M, 70 * M); is("a short break in between changes nothing", "R58 E63 ");
  t = fresh; t.Start(0, false); run(0, 60 * M, false); is("by hand without a presentation", "R25 E30 G40 ");
  t = fresh; t.Start(0, false); run(0, 5 * M, false); run(5 * M, 20 * M); next(20 * M); run(20 * M, 40 * M, false);
  is("by hand before the presentation: ends with it", "- G23 ");
  for (auto c : {std::make_pair(889, 890), {890, 890}, {890, 891}, {880, 889}, {600, 890}, {889, 895}})
    log += ClockReached(c.first, c.second, 890) ? "1" : "0";
  log += ClockReached(1439, 0, 0) ? "1" : "0";
  log += ClockReached(1438, 2, 1439) ? "1" : "0";
  log += ClockReached(10, 11, -1) ? "1 " : "0 ";
  is("alarm at 14:50: on time, only once, not after a long sleep, past midnight", "100001110 ");
#ifdef _WIN32
  // Windows' pointer speed while the button is held: every level faster than the one before,
  // wherever the user's own speed is, and the middle one leaves it alone.
  bool rises = true;
  for (int own = 4; own <= 14; ++own)
    for (int l = 0; l < 9; ++l) {
      const int a = pointerspeed::Adjusted(own, pointerspeed::Factor(l)), b = pointerspeed::Adjusted(own, pointerspeed::Factor(l + 1));
      if (b < a || a < 1 || b > 20 || (l == 4 && a != own) || (l < 4 && a >= own) || (l > 4 && a <= own)) rises = false;
    }
  log += rises ? "rises " : "no ";
  for (int l : {0, 4, 9}) log += std::to_string(pointerspeed::Adjusted(10, pointerspeed::Factor(l))) + " ";
  is("pointer speed levels", "rises 4 10 17 ");
#endif
  // breathing: phases in order, and never a jump in size
  float size = 0, jump = 0;
  int last = -1;
  for (double at = 0; at <= Breath::kAll + 1000; at += 33) {
    const Breath b = Breath::At(at);
    if (b.phase != last) log += "RIMOD"[last = b.phase];
    jump = b.size - size > jump ? b.size - size : size - b.size > jump ? size - b.size : jump;
    size = b.size;
  }
  is("breathing", "RIMOIMOIMOIMOD");
  if (jump > .02f || Breath::At(Breath::kAll - 100).phase != Breath::Out || Breath::At(Breath::kAll).phase != Breath::Done) {
    printf("  FAIL  breathing is smooth and ends in time\n");
    ++bad;
  }
  // the window of it: says "done" for four seconds, but closes at once if it was stopped
  {
    breath::Run r;
    breath::Start begins;
    log += begins(-1) ? "x" : "";
    log += begins(5) ? "b" : "x";
    log += begins(500) ? "x" : "-";
    log += begins(3) ? "b" : "x";  // started again
    log += r.Tick(9000, 0) ? "o" : "x";
    log += r.Tick(-1, 33) ? "x" : "c";
    r.Begin();
    log += r.Tick(Breath::kAll - 20, 0) && !r.Over() ? "o" : "x";
    log += r.Tick(-1, 33) && r.Over() && r.Tick(-1, 4000) ? "d" : "x";
    log += r.Tick(-1, 4100) ? "x" : "c";
    is("the window of the breathing exercise", "b-bocodc");
  }
  printf("%s\n", bad ? "FAILED" : "PASSED");
  return bad ? 1 : 0;
}
