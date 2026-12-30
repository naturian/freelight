// SPDX-License-Identifier: MIT
#include "rules_mac.h"

PermissionFlow::Ask PermissionFlow::Step(bool inputGranted, bool answered, bool accessGranted, bool screenMissing,
                                         double now, const std::function<bool()>& show) {
  // One question at a time. (Should macOS not tell that it was answered, go on after a while.)
  constexpr double kPatience = 45000;
  Ask next = Nothing;
  if (!inputGranted && asked_[InputMonitoring] < 0) next = InputMonitoring;
  else if (!inputGranted && !answered && now - asked_[InputMonitoring] < kPatience) return Nothing;
  else if (!accessGranted && asked_[Accessibility] < 0) next = Accessibility;
  else if (!accessGranted && now - asked_[Accessibility] < kPatience) return Nothing;
  else if (screenMissing && asked_[ScreenRecording] < 0) next = ScreenRecording;
  if (next == Nothing || show()) return Nothing;
  asked_[next] = now;
  return next;
}

bool PermissionFlow::First(Ask what, double now) {
  if (asked_[what] >= 0) return false;
  asked_[what] = now;
  return true;
}

PermissionRounds::Look PermissionRounds::Next(bool input, bool send, bool screen, bool magnifier, bool seen) {
  const bool all = round_ == 0 || seen;
  round_ = (round_ + 1) % 30;
  return {all || !input, all || !send, all || (magnifier && !screen)};
}

const wchar_t* OtherRemoteApp(const std::string& process) {
  std::string p;
  for (const char c : process)
    if (c != ' ' && c != '_' && c != '-') p += char(tolower(uint8_t(c)));
  const auto begins = [&p](const char* with) { return p.compare(0, strlen(with), with) == 0; };
  if (begins("logioptionsplus") || begins("logioptions+")) return L"Logi Options+";
  if (begins("logimgr") || begins("logioptions") || begins("logitechoptions")) return L"Logitech Options";
  if (begins("logipresentation") || begins("logitechpresentation")) return L"Logitech Presentation";
  return nullptr;
}
