// SPDX-License-Identifier: MIT
// Linux: the small things around the app: one Freelight at a time, starting at login, who else wants the remote.
#pragma once
#include <QtCore/QObject>

#include <functional>
#include <string>

// One Freelight for each session, by a name on the bus of the session. A second one tells the first what the user wants.
//   gdbus call --session -d io.github.naturian.freelight -o /io/github/naturian/freelight -m io.github.naturian.freelight.App.Quit
class OneInstance : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "io.github.naturian.freelight.App")
 public:
  enum Result { First, Told, NoBus };  // NoBus: nobody can tell, so go on
  // what: a method below, called on the one that runs already. If it does not answer it is about to end, but keeps the name until the
  // remotes have their buttons back: then this waits, and may still be the first.
  Result Start(const char* what);
  // Ends the one that is running, and waits until it has. False: there is none, or it did not end.
  static bool End();
  std::function<void()> show, quit;

 public slots:
  void Here() {}  // only answers
  void ShowSettings(const QString& token);  // token: of the desktop, so that the window may come to the front (Wayland)
  void Quit();
};

// The name of a program that also controls the remote, by the name of its process, or null.
const wchar_t* OtherRemoteApp(const std::string& process);
// The one that is running, or null. proc: another place for the tests.
const wchar_t* RunningRemoteApp(const std::string& proc = "/proc");

// At every start: writes the file for starting at login again if the program in it is gone (an AppImage that was
// moved or updated).
void RefreshAutostart();
// The program in the Exec line of a .desktop file, the opposite of DesktopExec in src/settings.cpp.
std::string ExecProgram(const std::string& line);

// The full path of the udev rule that came with this program, or empty.
std::string OwnRule();
