// SPDX-License-Identifier: MIT
#include "guard_mac.h"

#import <ApplicationServices/ApplicationServices.h>
#include <signal.h>
#include <unistd.h>

#include <atomic>
#include <thread>

#include "../src/common.h"

namespace guard {
namespace {
std::atomic<bool> effect{false}, button{false}, answered{true};
dispatch_semaphore_t Begins() {
  static const dispatch_semaphore_t s = dispatch_semaphore_create(0);
  return s;
}

void Turn(std::atomic<bool>& what, bool on) {
  if (!what.exchange(on) && on) dispatch_semaphore_signal(Begins());
}

// Little is allowed in here, so this may get stuck as well. Then the alarm ends us, and what the
// window server does by itself still happens.
void Crashed(int sig) {
  signal(SIGALRM, SIG_DFL);
  alarm(2);
  if (button.exchange(false) && letGo) letGo();
  signal(sig, SIG_DFL);
  raise(sig);  // as soon as this returns, and with the usual crash report
}

// Counts its own rounds and not the time: a Mac that was asleep is no app that hangs.
void Watch(int seconds) {
  for (int silent = 0;;) {
    if (!effect && !button) {
      dispatch_semaphore_wait(Begins(), DISPATCH_TIME_FOREVER);
      silent = 0;
      continue;
    }
    sleep(1);
    if (answered.exchange(false)) {
      silent = 0;
      dispatch_async(dispatch_get_main_queue(), ^{
        answered = true;
      });
    } else if (++silent >= seconds && (effect || button)) {
      signal(SIGALRM, SIG_DFL);
      alarm(5);  // the log may be what everything waits for
      Log("guard: no answer for %d s while an effect is on, ending", silent);
      abort();  // on to Crashed
    }
  }
}

void Release() {
  CGEventRef now = CGEventCreate(nullptr);
  const CGPoint at = now ? CGEventGetLocation(now) : CGPointZero;
  if (CGEventRef e = CGEventCreateMouseEvent(nullptr, kCGEventLeftMouseUp, at, kCGMouseButtonLeft)) CGEventPost(kCGHIDEventTap, e);
}
}  // namespace

void (*letGo)() = Release;

void Effect(bool on) { Turn(effect, on); }
void Button(bool down) { Turn(button, down); }
bool Holding() { return button; }

void Start(int seconds) {
  // A stack of its own: the usual one may be what has run out.
  static char room[64 * 1024];
  stack_t stack{};
  stack.ss_sp = room;
  stack.ss_size = sizeof room;
  sigaltstack(&stack, nullptr);
  struct sigaction a {};
  a.sa_handler = Crashed;
  a.sa_flags = SA_ONSTACK;
  for (const int s : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT}) sigaction(s, &a, nullptr);
  std::thread(Watch, seconds).detach();
}
}  // namespace guard
