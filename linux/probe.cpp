// SPDX-License-Identifier: MIT
// freelight-probe: shows on Linux whether the remotes are found and what their buttons send.
// Changes nothing for good: everything is given back when it ends (Ctrl+C).
#include <signal.h>
#include <unistd.h>

#include <ctime>

#include "../src/presenter.h"

static volatile sig_atomic_t g_quit = 0;

int main() {
  // However it ends (Ctrl+C, closed terminal), the buttons must be given back.
  for (int s : {SIGINT, SIGTERM, SIGHUP, SIGQUIT}) signal(s, [](int) { g_quit = 1; });
  signal(SIGPIPE, SIG_IGN);
  LogInit();
  const auto infos = EnumerateHid(0x046D, true);
  printf("Freelight probe %s\nLogitech HID devices: %zu\n", Narrow(APP_VERSION).c_str(), infos.size());
  for (auto& i : infos)
    printf("  %s %04X:%04X usage %04X:%04X in %d out %d %s\n", Narrow(i.path).c_str(), i.vid, i.pid, i.usagePage, i.usage,
           i.inLen, i.outLen, Narrow(i.product).c_str());
  bool locked = false;
  for (auto& i : infos)
    if (i.usagePage >= 0xFF00 && (hidpp::IsSpotlightPid(i.pid) || i.pid == 0xC548 || i.pid == 0xC53E))
      locked |= access(Narrow(i.path.substr(0, i.path.find(L'&'))).c_str(), R_OK | W_OK) != 0;
  if (locked)
    printf("\nNO ACCESS: Linux only lets root use the remote so far. Install the rule once:\n"
           "  sudo cp 70-freelight.rules /etc/udev/rules.d/\n"
           "  sudo udevadm control --reload && sudo udevadm trigger\n"
           "Then unplug the receiver and plug it in again. This program notices by itself.\n\n");
  printf("Looking for the remotes. Press any of their buttons; Ctrl+C ends.\n");
  fflush(stdout);
  Presenter r[MODEL_COUNT] = {Presenter(SPOTLIGHT_2), Presenter(SPOTLIGHT_1)};
  std::mutex m;
  auto sink = [&](WPARAM w, LPARAM l) {
    std::lock_guard<std::mutex> lk(m);
    const Presenter& p = r[w >> 8];
    const char* who = (w >> 8) == SPOTLIGHT_1 ? "Spotlight 1" : "Spotlight 2";
    switch (w & 0xFF) {
      case PE_CONNECTED:
        printf("%s: connected (%s), battery %d%%\n", who, p.Transport() == 2 ? "Bluetooth" : "USB receiver", p.Battery());
        break;
      case PE_DISCONNECTED: printf("%s: gone\n", who); break;
      case PE_MOVE: printf("%s: moves %d, %d\n", who, GET_X_LPARAM(l), GET_Y_LPARAM(l)); break;
      case PE_BUTTONS: {
        static const struct {
          LPARAM bit;
          const char* name;
        } names[] = {{BTN_SOFT, "highlight held"}, {BTN_HARD, "highlight pressed hard"}, {BTN_TAP, "highlight tapped"},
                     {BTN_DOUBLETAP, "highlight double-tapped"}, {BTN_BACK, "back"}, {BTN_BACK_HOLD, "back held"},
                     {BTN_NEXT, "next"}, {BTN_NEXT_HOLD, "next held"}, {BTN_ACTION_SHORT, "action"},
                     {BTN_ACTION, "action pressed twice"}};
        printf("%s:", who);
        for (auto& n : names)
          if (l & n.bit) printf(" [%s]", n.name);
        printf("%s\n", l ? "" : " let go");
        break;
      }
    }
    fflush(stdout);
  };
  Presenter::Config c;
  c.divertTap = c.divertAction = true;
  c.divertKeys = {0x00D9, 0x00DA, 0x00DB, 0x00DC, 0x00FB};
  c.moveKeys = {0x00DA, 0x00DC};
  for (Presenter& p : r) {
    p.Configure(c);
    p.Start(sink);
  }
  while (!g_quit) Sleep(100);
  for (Presenter& p : r) p.Stop();
  printf("\nEverything given back to the remotes.\n");
  return 0;
}
