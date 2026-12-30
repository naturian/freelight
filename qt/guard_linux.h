// SPDX-License-Identifier: MIT
// Linux: what must not stay behind should Freelight crash or hang in the middle of an effect. Its windows go with the process, and
// a mouse button that it holds is let go of by the kernel, together with our mouse. But KDE would keep Esc for a program that
// is gone, for every other program. And the remote would go on without the buttons that Freelight has taken over.
//
// So Freelight is two processes: a small one that only waits, and the app, its child. When the app crashes, the first one has
// everything taken back (CleanUpDesktops) and starts it again, but not if it lasted less than a minute, or it might go on like
// that for ever. An app that no longer reacts while an effect is on ends itself, with the same result. So does Qt, which just ends
// the program when the desktop goes, and that may be there again in a moment (KWin). But whoever was told to go does not come back: at the
// end of a session the desktop and we are told so at the same moment, and what Qt then does looks like a crash. Plain C++.
#pragma once
#include <functional>

namespace guard {
enum class Role {
  App,      // go on: the first start
  Again,    // ... after a crash: quietly, as at login
  CleanUp,  // only take back what the last one left behind on the desktop, and end
  GiveUp,   // that, and give the remotes their buttons back: nobody will start again
};
// At the very beginning of main, before there is a second thread. Returns only in the child; the parent ends with it, with the
// same exit code. young: less than so many seconds is too short to be started again.
Role Split(int young = 60);

bool Heeds(int signal);  // false: whoever started us does not want us to hear this one, for example nohup

void Effect(bool on);    // something is on the screen, and the pointer may be hidden
void Stays(bool on);     // an effect or a drawing that needs no held button: Esc may be ours
void Button(bool down);  // the left mouse button, by us
bool Holding();          // is it down?
void Leaving();          // the app ends because it should: whatever happens on the way, it is not started again

// Once, in the app. seconds: how long the main thread may be stuck while one of the three is on. ask: has the main thread call
// what it is given (called from another thread). beat is how the main thread says that it is alive.
void Watch(int seconds, std::function<void(std::function<void()> beat)> ask);
}  // namespace guard
