// SPDX-License-Identifier: MIT
// Single and double presses, with made-up times.
#include <cstdio>
#include <string>

#include "../src/nav.h"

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
  printf("%s\n", bad ? "FAILED" : "PASSED");
  return bad ? 1 : 0;
}
