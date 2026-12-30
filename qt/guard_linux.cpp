// SPDX-License-Identifier: MIT
#include "guard_linux.h"

#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <condition_variable>
#include <thread>

#include "../src/common.h"

namespace guard {
namespace {
std::atomic<bool> effect{false}, button{false}, answered{true};
// Never taken apart: a thread is still waiting when the program ends.
std::mutex& m = *new std::mutex;
std::condition_variable& begins = *new std::condition_variable;
constexpr int kStuck = 86;  // the exit code of an app that did not react any more

void Turn(std::atomic<bool>& what, bool on) {
  if (what.exchange(on) || !on) return;
  std::lock_guard<std::mutex> lock(m);
  begins.notify_all();
}

// Waits for this child. Whatever we are told to do is for it.
int WaitFor(pid_t child, const sigset_t& mine) {
  for (;;) {
    int status = 0;
    if (waitpid(child, &status, WNOHANG) == child) return status;
    const int s = sigwaitinfo(&mine, nullptr);
    if (s > 0 && s != SIGCHLD) kill(child, s);
  }
}
}  // namespace

Role Split(int young) {
  sigset_t mine, before;
  sigemptyset(&mine);
  for (const int s : {SIGCHLD, SIGTERM, SIGINT, SIGHUP}) sigaddset(&mine, s);
  sigprocmask(SIG_BLOCK, &mine, &before);
  for (Role role = Role::App;;) {
    const double start = NowMs();
    const pid_t child = fork();
    if (child <= 0) {  // the child; or there is no room for one: then without a guard
      sigprocmask(SIG_SETMASK, &before, nullptr);
      return role;
    }
    const int status = WaitFor(child, mine);
    const int sig = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    const int code = sig ? 128 + sig : WEXITSTATUS(status);  // Qt: 1 without its X server, 255 without its Wayland compositor
    if (code == 0) _exit(0);
    // Killed on purpose, or for want of memory: not again.
    const bool wanted = sig == SIGKILL || sig == SIGTERM || sig == SIGINT || sig == SIGHUP;
    const bool again = !wanted && NowMs() - start >= young * 1000.;
    const pid_t helper = fork();
    if (helper == 0) {
      // At the end of a session everybody is told to go. This may still take its few seconds, but no more: it talks to others.
      for (const int s : {SIGTERM, SIGINT, SIGHUP}) signal(s, SIG_IGN);
      sigprocmask(SIG_SETMASK, &before, nullptr);
      alarm(12);
      return again ? Role::CleanUp : Role::GiveUp;
    }
    if (helper > 0) WaitFor(helper, mine);
    if (!again) _exit(code);
    role = Role::Again;
  }
}

void Effect(bool on) { Turn(effect, on); }
void Button(bool down) { Turn(button, down); }
bool Holding() { return button; }

// Counts its own rounds and not the time: a PC that was asleep is no app that hangs.
void Watch(int seconds, std::function<void(std::function<void()>)> ask) {
  std::thread([seconds, ask] {
    for (int silent = 0;;) {
      if (!effect && !button) {
        std::unique_lock<std::mutex> lock(m);
        begins.wait(lock, [] { return effect || button; });
        silent = 0;
        continue;
      }
      sleep(1);
      if (answered.exchange(false)) {
        silent = 0;
        ask([] { answered = true; });
      } else if (++silent >= seconds && (effect || button)) {
        signal(SIGALRM, SIG_DFL);
        alarm(5);  // the log may be what everything waits for
        Log("guard: no answer for %d s while an effect is on, starting again", silent);
        _exit(kStuck);
      }
    }
  }).detach();
}
}  // namespace guard
