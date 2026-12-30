// SPDX-License-Identifier: MIT
#include "guard_linux.h"

#include <errno.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <condition_variable>
#include <thread>

#include "../src/common.h"

namespace guard {
namespace {
std::atomic<bool> effect{false}, stays{false}, button{false}, answered{true};
bool Something() { return effect || stays || button; }
std::atomic<bool>* leaving = nullptr;  // in memory that both processes see
// Never taken apart: a thread is still waiting when the program ends.
std::mutex& m = *new std::mutex;
std::condition_variable& begins = *new std::condition_variable;
constexpr int kStuck = 86;  // the exit code of an app that did not react any more

void Turn(std::atomic<bool>& what, bool on) {
  if (what.exchange(on) || !on) return;
  std::lock_guard<std::mutex> lock(m);
  begins.notify_all();
}

// Waits for this child. Whatever we are told to do is for it, and told says that there was something.
int WaitFor(pid_t child, const sigset_t& mine, bool* told) {
  for (;;) {
    int status = 0;
    const pid_t gone = waitpid(child, &status, WNOHANG);
    if (gone == child) return status;
    if (gone < 0 && errno == ECHILD) return 1 << 8;  // nobody knows how it ended: as if it had failed
    const int s = sigwaitinfo(&mine, nullptr);
    if (s > 0 && s != SIGCHLD) *told = true, kill(child, s);
  }
}
}  // namespace

bool Heeds(int s) {
  struct sigaction now {};
  return sigaction(s, nullptr, &now) || now.sa_handler != SIG_IGN;
}

Role Split(int young) {
  signal(SIGCHLD, SIG_DFL);  // whoever started us may have switched it off, and then nobody would tell us that a child has ended
  void* shared = mmap(nullptr, sizeof *leaving, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if (shared != MAP_FAILED) leaving = new (shared) std::atomic<bool>(false);
  bool told = false;
  sigset_t mine, before;
  sigemptyset(&mine);
  for (const int s : {SIGCHLD, SIGTERM, SIGINT, SIGHUP})
    if (Heeds(s)) sigaddset(&mine, s);
  sigprocmask(SIG_BLOCK, &mine, &before);
  for (Role role = Role::App;;) {
    const double start = NowMs();
    const pid_t child = fork();
    if (child <= 0) {  // the child; or there is no room for one: then without a guard
      sigprocmask(SIG_SETMASK, &before, nullptr);
      return role;
    }
    const int status = WaitFor(child, mine, &told);
    const int sig = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    const int code = sig ? 128 + sig : WEXITSTATUS(status);  // Qt: 1 without its X server, 255 without its Wayland compositor
    if (code == 0) _exit(0);
    // Killed on purpose, or for want of memory: not again.
    const bool wanted = sig == SIGKILL || sig == SIGTERM || sig == SIGINT || sig == SIGHUP;
    const bool old = NowMs() - start >= young * 1000.;
    for (;;) {  // a second time if we are told to go during the first: then the remotes get their buttons back, too
      const bool again = old && !wanted && !told && !(leaving && *leaving);
      const pid_t helper = fork();
      if (helper == 0) {
        // At the end of a session everybody is told to go. This may still take its few seconds, but no more: it talks to others.
        for (const int s : {SIGTERM, SIGINT, SIGHUP}) signal(s, SIG_IGN);
        sigprocmask(SIG_SETMASK, &before, nullptr);
        alarm(12);
        return again ? Role::CleanUp : Role::GiveUp;
      }
      if (helper > 0) WaitFor(helper, mine, &told);
      if (!again) _exit(code);
      if (!told) break;
    }
    role = Role::Again;
  }
}

void Effect(bool on) { Turn(effect, on); }
void Stays(bool on) { Turn(stays, on); }
void Button(bool down) { Turn(button, down); }
bool Holding() { return button; }
void Leaving() {
  if (leaving) *leaving = true;
}

// Counts its own rounds and not the time: a PC that was asleep is no app that hangs.
void Watch(int seconds, std::function<void(std::function<void()>)> ask) {
  std::thread([seconds, ask] {
    for (int silent = 0;;) {
      if (!Something()) {
        std::unique_lock<std::mutex> lock(m);
        begins.wait(lock, Something);
        silent = 0;
        continue;
      }
      sleep(1);
      if (answered.exchange(false)) {
        silent = 0;
        ask([] { answered = true; });
      } else if (++silent >= seconds && Something()) {
        signal(SIGALRM, SIG_DFL);
        alarm(5);  // the log may be what everything waits for
        Log("guard: no answer for %d s while something is on the screen, starting again", silent);
        _exit(kStuck);
      }
    }
  }).detach();
}
}  // namespace guard
