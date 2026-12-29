// SPDX-License-Identifier: MIT
// freelight-probe: shows on Linux and macOS whether the remotes are found and what their buttons send.
// Changes nothing for good: everything is given back when it ends (Ctrl+C).
#include <signal.h>
#include <unistd.h>

#include <ctime>
#ifdef __APPLE__
#include <IOKit/hid/IOHIDLib.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#endif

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
#ifdef __linux__
  bool locked = false;
  for (auto& i : infos)
    if (i.usagePage >= 0xFF00 && (hidpp::IsSpotlightPid(i.pid) || i.pid == 0xC548 || i.pid == 0xC53E))
      locked |= access(Narrow(i.path.substr(0, i.path.find(L'&'))).c_str(), R_OK | W_OK) != 0;
  if (locked)
    printf("\nNO ACCESS: Linux only lets root use the remote so far. Install the rule once:\n"
           "  sudo cp 70-freelight.rules /etc/udev/rules.d/\n"
           "  sudo udevadm control --reload && sudo udevadm trigger\n"
           "Then unplug the receiver and plug it in again. This program notices by itself.\n\n");
#elif defined(__APPLE__)
  // Only needed for Bluetooth, where the remote also is a keyboard. This makes macOS ask once.
  if (IOHIDCheckAccess(kIOHIDRequestTypeListenEvent) != kIOHIDAccessTypeGranted) {
    fputs(Tr("For a remote on Bluetooth, allow this terminal under Privacy & Security, Input Monitoring.\n",
              "Für einen Spotlight über Bluetooth: dieses Terminal unter Datenschutz & Sicherheit,\n"
              "Eingabeüberwachung erlauben.\n"), stdout);
    IOHIDRequestAccess(kIOHIDRequestTypeListenEvent);
  }
#endif
  fputs(Tr("Looking for the remotes. Press any of their buttons; Ctrl+C ends.\n",
            "Suche die Spotlights. Drück irgendeine Taste daran; Strg+C beendet.\n"), stdout);
  fflush(stdout);
  Presenter r[MODEL_COUNT] = {Presenter(SPOTLIGHT_2), Presenter(SPOTLIGHT_1)};
  static const struct {
    LPARAM bit;
    const char *en, *de;
    int models;  // 1 = Spotlight 2, 2 = Spotlight 1
  } names[] = {{BTN_TAP, "highlight, short", "Highlight kurz", 3},
               {BTN_SOFT, "highlight, held", "Highlight halten", 2},
               {BTN_DOUBLETAP, "highlight, twice", "Highlight doppelt", 2},
               {BTN_HARD, "highlight, pressed hard", "Highlight fest", 1},
               {BTN_NEXT, "next, short", "Weiter kurz", 3},
               {BTN_NEXT_HOLD, "next, held", "Weiter halten", 3},
               {BTN_BACK, "back, short", "Zurück kurz", 3},
               {BTN_BACK_HOLD, "back, held", "Zurück halten", 3},
               {BTN_ACTION_SHORT, "action, short", "Action kurz", 1},
               {BTN_ACTION, "action, twice", "Action doppelt", 1}};
  LPARAM seen[MODEL_COUNT] = {};
  int moves[MODEL_COUNT] = {};
  std::mutex m;
  auto missing = [&](int model) {
    std::string t;
    for (auto& n : names)
      if ((n.models & (model == SPOTLIGHT_1 ? 2 : 1)) && !(seen[model] & n.bit)) t += (t.empty() ? "" : ", ") + std::string(Tr(n.en, n.de));
    if (t.empty()) fputs(Tr("  All buttons work.\n", "  Alle Tasten funktionieren.\n"), stdout);
    else printf(Tr("  Not tried yet: %s\n", "  Fehlt noch: %s\n"), t.c_str());
  };
  auto sink = [&](WPARAM w, LPARAM l) {
    std::lock_guard<std::mutex> lk(m);
    const int model = int(w >> 8);
    const Presenter& p = r[model];
    const char* who = model == SPOTLIGHT_1 ? "Spotlight 1" : "Spotlight 2";
    switch (w & 0xFF) {
      case PE_CONNECTED:
        printf(Tr("%s: connected (%s), battery %d%%\n", "%s: verbunden (%s), Akku %d %%\n"), who,
               p.Transport() == 2 ? "Bluetooth" : Tr("USB receiver", "USB-Empfänger"), p.Battery());
        missing(model);
        break;
      case PE_DISCONNECTED: printf(Tr("%s: gone\n", "%s: weg\n"), who); break;
      case PE_MOVE: ++moves[model]; break;
      case PE_BUTTONS:
        for (auto& n : names)
          if (l & n.bit) {
            printf("%s: %s\n", who, Tr(n.en, n.de));
            if (!(seen[model] & n.bit)) {
              seen[model] |= n.bit;
              missing(model);
            }
          }
        if (!l && moves[model]) {
          printf(Tr("  (moved while held: %d reports)\n", "  (beim Halten bewegt: %d Meldungen)\n"), moves[model]);
          moves[model] = 0;
        }
        break;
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
  fputs(Tr("\nEverything given back to the remotes.\n", "\nAlles an die Spotlights zurückgegeben.\n"), stdout);
  return 0;
}
