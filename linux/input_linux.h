// SPDX-License-Identifier: MIT
// Linux: motion and keys of the remotes, for the engine, read from /dev/hidraw*. The desktop goes on getting
// their input. Only here it is known where a motion came from, and only here a motion report without any
// motion can be seen: evdev drops it, and a light hold with a still hand is exactly that. src/hid_linux.cpp
// has the same files open for the buttons; each reader gets every report.
//
// Everything happens on the thread that calls Dispatch, there is no thread of its own. The front end
// watches Fd() (Qt: QSocketNotifier) and calls Dispatch when there is something to read.
//
// All other devices: other_input.h.
#pragma once
#include <map>
#include <memory>
#include <set>

#include "../src/engine.h"
#include "../src/report.h"

class LinuxInput {
 public:
  using PointerFn = std::function<void(Source, const PointerReport&)>;
  using KeyFn = std::function<void(Source, uint16_t vk, bool down)>;

  // Other places are for the tests.
  explicit LinuxInput(std::string dev = "/dev", std::string sys = "/sys/class/hidraw") : dev_(dev), sys_(sys) {}
  LinuxInput(const LinuxInput&) = delete;
  LinuxInput& operator=(const LinuxInput&) = delete;
  ~LinuxInput() { Stop(); }

  bool Start(PointerFn pointer, KeyFn key);  // calls neither of them yet
  void Stop();                               // also from within one of them
  int Fd() const { return epoll_; }
  void Dispatch();  // never waits
  // To be called every few seconds. Remotes that come, go or may be used from now on are noticed by themselves;
  // this is for whatever was missed.
  void Check();

  bool Hears(Source from) const;  // is a mouse of this kind being listened to?
  // A remote or its receiver is there, but Linux does not let us use it: the udev rule is missing.
  bool Locked() const { return !locked_.empty(); }
  // For the user. commands: what to type once, empty if the rule is installed and only has to come into effect.
  // ownRule: the full path of the 70-freelight.rules that came with this program. places: where udev looks.
  struct Unlock {
    std::wstring why, commands;
  };
  static Unlock HowToUnlock(const std::string& ownRule,
                            const std::vector<std::string>& places = {"/etc/udev/rules.d", "/usr/local/lib/udev/rules.d",
                                                                      "/usr/lib/udev/rules.d", "/lib/udev/rules.d"});

 private:
  struct Device {
    std::string name;
    int fd = -1;
    Source source = Source::Other;
    ReportDecoder decoder;
  };
  void Read(const std::shared_ptr<Device>& d);
  void Remove(uint64_t id);
  bool Changed();

  const std::string dev_, sys_;
  PointerFn pointer_;
  KeyFn key_;
  int epoll_ = -1, watch_ = -1;
  uint64_t lastId_ = 0;
  std::map<uint64_t, std::shared_ptr<Device>> devices_;
  std::set<std::string> locked_, failed_;
};
