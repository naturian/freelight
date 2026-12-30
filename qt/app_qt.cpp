// SPDX-License-Identifier: MIT
#include "app_qt.h"

#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusConnectionInterface>
#include <QtDBus/QDBusMessage>
#include <dirent.h>
#include <unistd.h>

#include <climits>
#include <fstream>

#include "../src/settings.h"

namespace {
const QString kName = "io.github.naturian.freelight", kPath = "/io/github/naturian/freelight", kInterface = "io.github.naturian.freelight.App";
constexpr double kPatience = 10000;  // ms: to end takes a while if a remote sleeps

bool Wait(const std::function<bool()>& done) {
  for (const double end = NowMs() + kPatience; NowMs() < end; Sleep(50))
    if (done()) return true;
  return done();
}
}  // namespace

// -------------------------------------------------------------------------- one instance
OneInstance::Result OneInstance::Start(const char* what) {
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) return NoBus;
  bus.registerObject(kPath, this, QDBusConnection::ExportAllSlots);  // before the name, or somebody may ask too early
  if (bus.registerService(kName)) return First;
  QDBusMessage m = QDBusMessage::createMethodCall(kName, kPath, kInterface, what);
  if (!strcmp(what, "ShowSettings")) {
    QString token = qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
    if (token.isEmpty()) token = qEnvironmentVariable("DESKTOP_STARTUP_ID");
    m << token;
  }
  if (bus.call(m, QDBus::Block, 3000).type() == QDBusMessage::ReplyMessage) return Told;
  Log("app: another Freelight is just ending, waiting for it");
  return Wait([&] { return bus.registerService(kName); }) ? First : Told;
}

bool OneInstance::End() {
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected() || !bus.interface()->isServiceRegistered(kName)) return false;
  bus.call(QDBusMessage::createMethodCall(kName, kPath, kInterface, "Quit"), QDBus::Block, 3000);
  return Wait([&] { return !bus.interface()->isServiceRegistered(kName).value(); });
}

void OneInstance::ShowSettings(const QString& token) {
  if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());  // Qt looks for it there
  if (show) show();
}
void OneInstance::Quit() {
  if (quit) quit();
}

// -------------------------------------------------------------------------- other programs
const wchar_t* OtherRemoteApp(const std::string& p) {
  if (p == "solaar") return L"Solaar";
  if (p == "projecteur") return L"Projecteur";
  if (p == "logid") return L"logiops";
  return nullptr;
}

const wchar_t* RunningRemoteApp(const std::string& proc) {
  const wchar_t* found = nullptr;
  DIR* dir = opendir(proc.c_str());
  if (!dir) return nullptr;
  while (dirent* e = found ? nullptr : readdir(dir)) {
    if (*e->d_name < '0' || *e->d_name > '9') continue;
    std::string name;
    std::getline(std::ifstream(proc + "/" + e->d_name + "/comm"), name);  // of a script it is the name of the script
    found = OtherRemoteApp(name);
  }
  closedir(dir);
  return found;
}

// -------------------------------------------------------------------------- start at login
std::string ExecProgram(const std::string& line) {
  std::string s;  // first what every value of such a file has: \\ is one backslash
  for (size_t i = 0; i < line.size(); ++i) {
    if (line[i] == '\\' && i + 1 < line.size()) ++i;
    s += line[i];
  }
  std::string out;
  const bool quoted = !s.empty() && s[0] == '"';
  for (size_t i = quoted; i < s.size() && s[i] != (quoted ? '"' : ' '); ++i) {
    if (quoted && s[i] == '\\' && i + 1 < s.size()) ++i;
    if (s[i] == '%' && i + 1 < s.size() && s[i + 1] == '%') ++i;
    out += s[i];
  }
  return out;
}

void RefreshAutostart() {
  if (!AutostartEnabled()) return;
  const std::string dir = Narrow(AppDataDir(true));
  std::ifstream f(dir.substr(0, dir.rfind('/')) + "/autostart/freelight.desktop");
  for (std::string line; std::getline(f, line);) {
    if (line.compare(0, 5, "Exec=") != 0) continue;
    // Another one that is still there stays the one the user has chosen.
    if (access(ExecProgram(line.substr(5)).c_str(), X_OK) == 0) return;
    Log("app: writing the entry for starting at login again");
    SetAutostart(true);
    return;
  }
}

// -------------------------------------------------------------------------- the udev rule
std::string OwnRule() {
  std::vector<std::string> places;
  if (const char* image = getenv("APPDIR")) places.push_back(std::string(image) + "/usr/lib/udev/rules.d");
  char exe[PATH_MAX] = {};
  if (readlink("/proc/self/exe", exe, sizeof exe - 1) > 0) {
    const std::string dir = std::string(exe).substr(0, std::string(exe).rfind('/'));
    places.push_back(dir + "/../lib/udev/rules.d");
    places.push_back(dir);
  }
#ifdef FREELIGHT_SOURCE
  places.push_back(FREELIGHT_SOURCE "/linux");
#endif
  for (const std::string& p : places) {
    char full[PATH_MAX];
    if (realpath((p + "/70-freelight.rules").c_str(), full)) return full;
  }
  return "/usr/lib/udev/rules.d/70-freelight.rules";
}
