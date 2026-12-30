// SPDX-License-Identifier: MIT
// Linux: which device it is that the kernel shows. On Bluetooth its two numbers come from BlueZ, and right after the pairing BlueZ may not
// have asked the remote for them yet: then both are 0 until the next time it connects (seen with BlueZ 5.88 and both remotes). So a Bluetooth
// device without numbers is known by its name. The names are also in linux/70-freelight.rules.
#pragma once
#include <cstdio>
#include <cstring>
#include <string>

struct HidId {
  unsigned bus = 0, vid = 0, pid = 0;
};

// name: of the device, or of one of its parts, which has more words after it ("Spotlight 2 Mouse").
inline void NumbersFromName(HidId& id, const std::string& name) {
  if (id.bus != 5 || id.vid || id.pid) return;
  const auto is = [&](const char* n) { return name.compare(0, strlen(n), n) == 0 && (name.size() == strlen(n) || name[strlen(n)] == ' '); };
  const unsigned pid = is("Spotlight 2") ? 0xB506 : is("SPOTLIGHT") ? 0xB503 : 0;
  if (pid) id.vid = 0x046D, id.pid = pid;
}

// The line of that name in a uevent file.
inline std::string UeventField(const std::string& uevent, const char* name) {
  const std::string key = std::string(name) + "=";
  size_t at = uevent.compare(0, key.size(), key) == 0 ? 0 : uevent.find("\n" + key);
  if (at == std::string::npos) return {};
  at = uevent.find('=', at) + 1;
  return uevent.substr(at, uevent.find('\n', at) - at);
}

// "HID_ID=0003:0000046D:0000C548": the bus and the two numbers, for USB and Bluetooth alike. False: it says nothing.
inline bool ReadHidId(const std::string& uevent, HidId* id) {
  if (sscanf(UeventField(uevent, "HID_ID").c_str(), "%x:%x:%x", &id->bus, &id->vid, &id->pid) != 3) return false;
  NumbersFromName(*id, UeventField(uevent, "HID_NAME"));
  return true;
}
