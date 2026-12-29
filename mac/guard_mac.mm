// SPDX-License-Identifier: MIT
#include "guard_mac.h"

#import <ApplicationServices/ApplicationServices.h>
#import <Foundation/Foundation.h>
#include <crt_externs.h>
#include <signal.h>
#include <spawn.h>
#include <sys/syslimits.h>
#include <unistd.h>

#include <atomic>
#include <thread>

#include "../src/common.h"

namespace guard {
namespace {
std::atomic<bool> effect{false}, button{false}, answered{true};
double oldEnough = 0;  // from then on a crash is worth a new start
dispatch_semaphore_t Begins() {
  static const dispatch_semaphore_t s = dispatch_semaphore_create(0);
  return s;
}

void Turn(std::atomic<bool>& what, bool on) {
  if (!what.exchange(on) && on) dispatch_semaphore_signal(Begins());
}

// Everything that OpenAgain needs, made ahead: after a crash nothing of it can be made any more.
struct Helper {
  char pid[16] = {}, app[PATH_MAX] = {};
  posix_spawnattr_t how{};
  posix_spawn_file_actions_t files{};
  Helper() {
    snprintf(pid, sizeof pid, "%d", getpid());
    NSString* path = NSBundle.mainBundle.bundlePath;
    if ([path hasSuffix:@".app"]) strlcpy(app, path.fileSystemRepresentation, sizeof app);
    // Not of our family: launchd ends all of it together with an app that it has started at login.
    posix_spawnattr_init(&how);
    posix_spawnattr_setflags(&how, POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT | POSIX_SPAWN_SETSIGMASK);
    sigset_t none;
    sigemptyset(&none);
    posix_spawnattr_setsigmask(&how, &none);
    posix_spawn_file_actions_init(&files);
    for (int f = 0; f < 3; ++f) posix_spawn_file_actions_addopen(&files, f, "/dev/null", O_RDWR, 0);
  }
};
Helper& TheHelper() {
  static Helper* const h = new Helper;
  return *h;
}

// Little is allowed in here, so this may get stuck as well. Then the alarm ends us, and what the
// window server does by itself still happens.
void Crashed(int sig) {
  signal(SIGALRM, SIG_DFL);
  alarm(2);
  if (button.exchange(false) && letGo) letGo();
  if (again && NowMs() >= oldEnough) again();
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
      if (button.exchange(false) && letGo) letGo();
      if (again) again();
      Log("guard: no answer for %d s while an effect is on, starting again", silent);
      _exit(1);  // quietly: macOS would show its window about a crash over the slides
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
void (*again)() = [] { OpenAgain(true); };

// There is only one Freelight at a time, so a small helper waits until we are gone. macOS may take a moment longer
// to notice, and until then it refuses to start us.
bool OpenAgain(bool quietly) {
  Helper& h = TheHelper();
  if (!*h.app) return false;
  static const char wait[] = "while kill -0 \"$0\" 2>/dev/null; do sleep 0.2; done; "
                             "for i in 1 2 3 4 5 6; do sleep 0.3; /usr/bin/open \"$@\" && exit; done";
  const char* loud[] = {"/bin/sh", "-c", wait, h.pid, h.app, nullptr};
  const char* quiet[] = {"/bin/sh", "-c", wait, h.pid, "-g", h.app, "--args", "--background", nullptr};
  pid_t pid = 0;
  return posix_spawn(&pid, "/bin/sh", &h.files, &h.how, const_cast<char**>(quietly ? quiet : loud), *_NSGetEnviron()) == 0;
}

void Effect(bool on) { Turn(effect, on); }
void Button(bool down) { Turn(button, down); }
bool Holding() { return button; }

void Start(int seconds, int young) {
  TheHelper();
  oldEnough = NowMs() + young * 1000.;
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
