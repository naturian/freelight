// SPDX-License-Identifier: MIT
// Runs the real Presenter / HID++ code against the simulated remote in mock_hid.cpp.
//   ./build.sh test   (cross-compiles; run the exe on Windows or under Wine), or with cmake on Linux
#include <cstdio>

#include "../src/presenter.h"
#include "mock_hid.h"

namespace {
std::vector<std::pair<WPARAM, LPARAM>> g_events;
int g_failures = 0;

#define CHECK(cond)                                                     \
  do {                                                                  \
    if (cond) {                                                         \
      printf("  ok    %s\n", #cond);                                    \
    } else {                                                            \
      printf("  FAIL  %s  (line %d)\n", #cond, __LINE__);               \
      ++g_failures;                                                     \
    }                                                                   \
  } while (0)

// Events come from the presenter's threads; they are looked at between two Pump calls.
std::mutex g_arrived;
std::vector<std::pair<WPARAM, LPARAM>> g_new;
void Collect(WPARAM w, LPARAM l) {
  std::lock_guard<std::mutex> lk(g_arrived);
  g_new.push_back({w, l});
}

void Pump(int ms) {
  const double end = NowMs() + ms;
  do {
    Sleep(5);
    std::lock_guard<std::mutex> lk(g_arrived);
    g_events.insert(g_events.end(), g_new.begin(), g_new.end());
    g_new.clear();
  } while (NowMs() < end);
}

bool WaitFor(WPARAM ev, int ms) {
  const double end = NowMs() + ms;
  while (NowMs() < end) {
    Pump(20);
    for (auto& e : g_events)
      if (e.first == ev) return true;
  }
  return false;
}

// Effective state in the simulated remote: 1 = diverted, 0 = normal, 0xEE = never touched.
// Raw XY must never end up on (it would freeze the pointer).
uint8_t Rep(uint16_t cid) {
  std::lock_guard<std::mutex> lk(mock::m);
  auto it = mock::reporting.find(cid);
  if (it == mock::reporting.end()) return 0xEE;
  if (it->second & 0x10) return 0x99;
  return it->second & 0x01;
}

// A busy computer may need longer than that for what the app does by itself.
template <class F>
void Until(F done, int ms = 3000) {
  for (const double end = NowMs() + ms; !done() && NowMs() < end;) Pump(20);
}

uint16_t Remap(uint16_t cid) {
  std::lock_guard<std::mutex> lk(mock::m);
  auto it = mock::remaps.find(cid);
  return it == mock::remaps.end() ? 0 : it->second;
}

std::vector<LPARAM> Buttons() {
  std::vector<LPARAM> v;
  for (auto& e : g_events)
    if (e.first == PE_BUTTONS) v.push_back(e.second);
  return v;
}
}  // namespace

int main(int argc, char** argv) {
  const bool rx = argc > 1 && strcmp(argv[1], "receiver") == 0;
  const bool quirky = argc > 1 && strcmp(argv[1], "quirky") == 0;
  mock::SetReceiverMode(rx);
  mock::SetQuirky(quirky);
  printf("=== %s ===\n", rx ? "Logi Bolt receiver"
                      : quirky ? "Bluetooth, quirky remote (hard press not flagged, events "
                                 "tagged, first command dropped)"
                               : "Bluetooth");
  // Over Bluetooth the light press is left to the remote (the app sees it as pointer
  // motion); behind this receiver, which a mouse also uses, it is taken over as before.
  const bool motion = !rx;
  if (argc > 1 && strcmp(argv[1], "slow") == 0) {
    // Measured on a real Spotlight 2 behind a Bolt receiver: 550-750 ms per answer.
    printf("slow answers through a receiver\n");
    mock::SetReceiverMode(true);
    mock::SetLatency(700);
    Presenter s;
    Presenter::Config sc;
    s.Configure(sc);
    s.Start(Collect);
    CHECK(WaitFor(PE_CONNECTED, 45000));
    CHECK(s.DeviceName() == L"Spotlight 2");
    CHECK(s.Transport() == 1);
    CHECK(s.HasHaptics());
    CHECK(s.HasPressure());
    CHECK(s.ReceiverShared());
    // An alarm uses the waveform that vibrates, and leaves it time to finish.
    size_t from;
    {
      std::lock_guard<std::mutex> lk(mock::m);
      from = mock::fromHost.size();
    }
    s.PlayAlarm(2);
    double first = 0, second = 0;
    for (const double end = NowMs() + 5000; NowMs() < end && !second; Pump(10)) {
      std::lock_guard<std::mutex> lk(mock::m);
      for (; from < mock::fromHost.size(); ++from) {
        const auto& q = mock::fromHost[from];
        if (q[2] == 20 && (q[3] >> 4) == 4 && q[4] == 14) (first ? second : first) = NowMs();
      }
    }
    CHECK(first && second - first >= 850);
    s.PlayAlarm(1, true);  // time is up: the insistent one, if the remote has it
    int urgent = 0;
    for (const double end = NowMs() + 2500; NowMs() < end; Pump(10)) {
      std::lock_guard<std::mutex> lk(mock::m);
      for (; from < mock::fromHost.size(); ++from)
        if (mock::fromHost[from][2] == 20 && (mock::fromHost[from][3] >> 4) == 4) urgent = mock::fromHost[from][4];
    }
    CHECK(urgent == 6);
    Pump(2500);
    int level = 0, loudest = 0;  // full strength for the alarm, then as set (60)
    {
      std::lock_guard<std::mutex> lk(mock::m);
      for (const auto& q : mock::fromHost)
        if (q[2] == 20 && (q[3] >> 4) == 2) level = q[5], loudest = std::max(loudest, level);
    }
    CHECK(loudest == 100 && level == 60);
    // One waveform for a whole breath; the next one waits until the remote has finished it.
    auto sent = [&](int fn, int value, double ms) {
      int count = 0;
      for (const double end = NowMs() + ms; NowMs() < end; Pump(10)) {
        std::lock_guard<std::mutex> lk(mock::m);
        for (; from < mock::fromHost.size(); ++from)
          if (const auto& q = mock::fromHost[from]; q[2] == 20 && (q[3] >> 4) == fn && q[4] == value) ++count;
      }
      return count;
    };
    s.PlayBreath(0);
    CHECK(sent(4, 17, 2500) == 1);
    s.PlayBreath(1);
    s.PlayBreath(2);
    s.PlayBreath(0);
    CHECK(sent(4, 17, 1500) == 0);
    mock::WaveOver(17);
    CHECK(sent(4, 17, 1500) == 1);
    s.StopAlarm();
    CHECK(sent(6, 0xFF, 1500) == 1);
    s.PlayAlarm(1);
    CHECK(sent(4, 14, 1800) == 1);
    // Stopped while the remote has not even answered yet.
    Pump(1500);
    s.PlayBreath(0);
    int asked = 0;
    for (int i = 0; i < 300 && !asked; ++i) asked = sent(4, 17, 10);
    s.StopAlarm();
    CHECK(asked == 1 && sent(6, 0xFF, 2500) == 1);
    CHECK(s.Battery() == 83);
    CHECK(Rep(0x01A8) == 1);
    CHECK(mock::ForceValue() == 200);
    s.Stop();
    printf("\n%s\n", g_failures ? "FAILED" : "PASSED");
    return g_failures ? 1 : 0;
  }
  if (argc > 1 && strcmp(argv[1], "one") == 0) {
    printf("Spotlight 1 on its own receiver\n");
    mock::SetSpotlight1(true);
    Presenter two;  // must leave the other remote alone
    two.Configure(Presenter::Config());
    two.Start(Presenter::Sink());
    Presenter s(SPOTLIGHT_1);
    Presenter::Config sc;
    sc.divertTap = true;
    sc.divertKeys = {0x00DC};
    s.Configure(sc);
    s.Start(Collect);
    const WPARAM tag = WPARAM(SPOTLIGHT_1) << 8;
    CHECK(WaitFor(PE_CONNECTED | tag, 8000));
    CHECK(s.Transport() == 1 && s.Battery() == 70);
    CHECK(s.HasHaptics() && !s.HasPressure() && !s.HasActionButton());
    CHECK(!s.LightFromMotion() && !two.Connected());
    CHECK(Rep(0x00D8) == 1 && Rep(0x0050) == 1 && Rep(0x00DF) == 1 && Rep(0x00DC) == 1);
    CHECK(Rep(0x01A8) == 0xEE && Rep(0x00D9) == 0xEE && Rep(0x00DB) == 0xEE);
    g_events.clear();
    for (uint16_t cid : {0x0050, 0x00D8, 0x00DF, 0x00DC}) {
      mock::PressButtons({cid});
      Pump(120);
      mock::PressButtons({});
      Pump(120);
    }
    std::vector<LPARAM> got;
    for (auto& e : g_events)
      if (e.first == (PE_BUTTONS | tag) && e.second) got.push_back(e.second);
    CHECK((got == std::vector<LPARAM>{BTN_TAP, BTN_SOFT, BTN_DOUBLETAP, BTN_BACK_HOLD}));
    size_t before;
    {
      std::lock_guard<std::mutex> lk(mock::m);
      before = mock::fromHost.size();
    }
    s.PlayHaptic(0);
    Pump(250);
    int buzz = 0, again = 0;
    {
      std::lock_guard<std::mutex> lk(mock::m);
      for (size_t i = before; i < mock::fromHost.size(); ++i) {
        const auto& q = mock::fromHost[i];
        if (q[2] == 9 && (q[3] >> 4) == 1 && q[5] == 0xE8 && q[6] > 100) ++buzz;
        if (q[2] == 7 && (q[3] >> 4) == 3) ++again;
      }
    }
    CHECK(buzz == 1);
    // An alarm waits for each pulse to arrive, and they stay apart.
    auto alarm = [&](int pulses, int ms) {
      std::vector<double> at;
      size_t from = mock::fromHost.size();
      s.PlayAlarm(pulses);
      for (const double end = NowMs() + ms; NowMs() < end; Pump(10)) {
        std::lock_guard<std::mutex> lk(mock::m);
        for (; from < mock::fromHost.size(); ++from) {
          const auto& q = mock::fromHost[from];
          if (q[2] == 9 && (q[3] >> 4) == 1 && q[4] == 8 && q[6] > 100) at.push_back(NowMs());
        }
      }
      for (size_t i = 1; i < at.size(); ++i)
        if (at[i] - at[i - 1] < 380) return -1;
      return int(at.size());
    };
    CHECK(alarm(4, 2600) == 4);
    mock::SetLatency(900);  // resting
    CHECK(alarm(2, 3500) == 2);
    mock::SetLatency(0);
    s.PlayAlarm(4);
    Pump(600);
    s.StopAlarm();
    CHECK(alarm(1, 1000) == 1);
    // Breathing: on and on, softer on the way out, until it is over.
    auto hum = [&](int step, double ms) {
      size_t at;
      {
        std::lock_guard<std::mutex> lk(mock::m);
        at = mock::fromHost.size();
      }
      s.PlayBreath(step);
      Pump(ms);
      int count = 0, level = 0;
      std::lock_guard<std::mutex> lk(mock::m);
      for (; at < mock::fromHost.size(); ++at)
        if (const auto& q = mock::fromHost[at]; q[2] == 9 && (q[3] >> 4) == 1) ++count, level = q[6];
      return count * 1000 + level;
    };
    Pump(500);
    const int in = hum(0, 1100), more = hum(1, 900), out = hum(2, 1100);
    hum(3, 100);  // one may be on its way at the very moment it is stopped
    const int over = hum(3, 600);
    printf("in %d, more %d, out %d, over %d\n", in, more, out, over);
    CHECK(in / 1000 >= 4 && in / 1000 <= 6 && in % 1000 == 75);
    CHECK(more / 1000 >= 2 && more / 1000 <= 3 && more % 1000 == 75);
    CHECK(out / 1000 >= 4 && out / 1000 <= 6 && out % 1000 == 64);
    CHECK(over == 0);
    // A press during an alarm is felt at once, not after it.
    {
      std::lock_guard<std::mutex> lk(mock::m);
      before = mock::fromHost.size();
    }
    s.PlayAlarm(4);
    Pump(250);
    s.PlayHaptic(0);
    Pump(150);
    int during = 0;
    {
      std::lock_guard<std::mutex> lk(mock::m);
      for (size_t i = before; i < mock::fromHost.size(); ++i)
        if (mock::fromHost[i][2] == 9 && mock::fromHost[i][4] == 2) ++during;
    }
    CHECK(during == 1);
    s.StopAlarm();
    CHECK(again == 0);  // set up once, not over and over
    printf("pointer speed, and motion while back is held\n");
    CHECK(s.HasPointerSpeed() && mock::SpeedValue() == 0x14);
    auto moved = [&](int dx, int dy, bool due = true) {
      g_events.clear();
      mock::PressButtons({0x00DC});
      mock::Move(dx, dy);
      auto told = [&] {
        for (auto& e : g_events)
          if (e.first == (PE_MOVE | tag)) return true;
        return false;
      };
      Pump(150);
      if (due)
        for (int i = 0; i < 60 && !told(); ++i) Pump(50);  // a busy machine takes its time
      mock::PressButtons({});
      Pump(100);
      for (auto& e : g_events)
        if (e.first == (PE_MOVE | tag) && int(short(LOWORD(e.second))) == dx && int(short(HIWORD(e.second))) == dy) return true;
      printf("        events for %d, %d:", dx, dy);
      for (auto& e : g_events) printf(" %llx/%llx", (unsigned long long)e.first, (unsigned long long)e.second);
      printf("\n");
      return false;
    };
    CHECK(!moved(5, -7, false));
    sc.pointerSpeed = 7;
    sc.moveKeys = {0x00DC};
    s.Configure(sc);
    Pump(500);
    CHECK(mock::SpeedValue() == 0x17);
    CHECK(Rep(0x00DC) == 0x99 && Rep(0x00D8) == 1);  // raw XY for back only
    CHECK(moved(5, -7) && moved(-300, 12));
    mock::ForgetSetup();  // switched off and on again
    mock::AnnounceReconnect();
    Pump(1500);
    CHECK(mock::SpeedValue() == 0x17 && Rep(0x00DC) == 0x99 && moved(1, 1));
    sc.moveKeys.clear();
    s.Configure(sc);
    Pump(500);
    CHECK(Rep(0x00DC) == 1 && !moved(5, -7));
    // Asked for motion while out of range, then given up again: it must not stay taken over.
    mock::SetOutOfRange(true);
    sc.moveKeys = {0x00DC};
    s.Configure(sc);
    Pump(500);
    mock::SetOutOfRange(false);
    sc.moveKeys.clear();
    sc.divertKeys.clear();
    s.Configure(sc);
    Pump(1500);
    CHECK(Rep(0x00DC) == 0);
    sc.divertKeys = {0x00DC};
    s.Configure(sc);
    Pump(300);
    // Back from sleep, but busy at first: the speed is sent again a little later.
    mock::ForgetSetup();
    mock::RefuseSpeed(2);
    mock::AnnounceReconnect();
    Pump(700);
    CHECK(mock::SpeedValue() == 0x14);
    for (int i = 0; i < 80 && mock::SpeedValue() != 0x17; ++i) Pump(100);
    CHECK(mock::SpeedValue() == 0x17);
    printf("settings changed while the remote is out of range\n");
    mock::SetOutOfRange(true);
    sc.divertKeys = {0x00DA};  // next held is new, back held is given up
    s.Configure(sc);
    Pump(600);
    CHECK(Rep(0x00DA) == 0xEE && Rep(0x00DC) == 1);
    mock::SetOutOfRange(false);
    mock::AnnounceReconnect();
    Pump(1500);
    CHECK(Rep(0x00DA) == 1 && Rep(0x00DC) == 0);
    printf("asleep for longer, and slow to wake up\n");
    auto requests = [] {
      std::lock_guard<std::mutex> lk(mock::m);
      return mock::fromHost.size();
    };
    mock::SetOutOfRange(true);
    sc.divertKeys = {0x00DA, 0x00DC};
    s.Configure(sc);
    Pump(18000);
    const size_t tried = requests();
    Pump(6000);
    CHECK(requests() == tried);  // a few attempts, then silence
    CHECK(s.Connected() && Rep(0x00DC) == 0);
    mock::SetOutOfRange(false);
    mock::RefuseButtons(5 * 4);  // awake, but the buttons are busy for another moment
    mock::AnnounceReconnect();
    for (int i = 0; i < 90 && Rep(0x00DC) != 1; ++i) Pump(100);
    CHECK(Rep(0x00DC) == 1 && Rep(0x00DA) == 1);  // without a press
    sc.divertKeys = {0x00DA};
    s.Configure(sc);
    Pump(500);
    sc.holdFromMotion = true;
    s.Configure(sc);
    Pump(400);
    CHECK(s.LightFromMotion() && Rep(0x00D8) == 0);
    s.Stop();
    two.Stop();
    CHECK(Rep(0x00D8) == 0 && Rep(0x0050) == 0 && Rep(0x00DF) == 0 && Rep(0x00DA) == 0);
    printf("\n%s\n", g_failures ? "FAILED" : "PASSED");
    return g_failures ? 1 : 0;
  }
  printf("connect\n");
  Presenter p;
  Presenter::Config c;
  p.Configure(c);
  p.Start(Collect);
  CHECK(WaitFor(PE_CONNECTED, 6000));
  CHECK(p.Connected());
  CHECK(p.Transport() == (rx ? 1 : 2));
  CHECK(p.DeviceName() == L"Spotlight 2");
  CHECK(p.Battery() == 83);
  CHECK(p.HasHaptics());
  CHECK(p.HasActionButton());
  CHECK(p.LightFromMotion() == motion);
  CHECK(p.ReceiverShared() == rx);
  CHECK(Rep(0x01A8) == 1);  // the hard press is reported to us
  if (motion) {
    CHECK(Rep(0x00D8) == 0);  // the light press is explicitly left to the remote
    std::lock_guard<std::mutex> lk(mock::m);
    CHECK(mock::lastFlags[0x00D8] == 0x22);  // (raw XY explicitly off as well)
  } else {
    CHECK(Rep(0x00D8) == 1);  // taken over...
    std::lock_guard<std::mutex> lk(mock::m);
    CHECK(mock::lastFlags[0x00D8] == 0x23);  // ...with raw XY explicitly switched off
  }
  CHECK(Rep(0x01B0) == 0xEE);  // action button left alone by default

  printf("buttons\n");
  g_events.clear();
  mock::PressButtons({0x00D8});
  Pump(150);
  mock::PressButtons({0x00D8, 0x01A8});
  Pump(150);
  mock::PressButtons({0x00D8});
  Pump(150);
  mock::PressButtons({});
  Pump(120);
  auto b = Buttons();
  CHECK(b.size() == 4);
  if (b.size() == 4) {
    CHECK(b[0] == BTN_SOFT);
    CHECK(b[1] == (BTN_SOFT | BTN_HARD));
    CHECK(b[2] == BTN_SOFT);
    CHECK(b[3] == 0);
  }

  printf("pressure (how hard the hard press is)\n");
  if (!quirky) {
    CHECK(p.HasPressure());
    CHECK(mock::ForceValue() == 200);  // Medium = the remote's own default, sent at connect
    c.pressure = 1;
    p.Configure(c);
    Pump(400);
    CHECK(mock::ForceValue() == 120);  // Soft: halfway to the lightest
    c.pressure = 3;
    p.Configure(c);
    Pump(400);
    CHECK(mock::ForceValue() == 360);  // Firm: as far above the default as Lightest is below
    c.pressure = 0;
    p.Configure(c);
    Pump(400);
    CHECK(mock::ForceValue() == 40);   // Lightest
    c.pressure = 2;
    p.Configure(c);
    Pump(400);
    CHECK(mock::ForceValue() == 200);
  } else {
    CHECK(!p.HasPressure());  // this remote has no such feature: nothing is sent
  }
  g_events.clear();
  mock::Press(300);  // a firm press
  Pump(150);
  mock::Press(0);
  Pump(150);
  b = Buttons();
  CHECK(b.size() == 2 && b[0] == BTN_HARD && b[1] == 0);

  printf("remote lost its pressure setting without telling us\n");
  Pump(2200);  // the setup check runs at most every few seconds
  mock::ForgetPressure();
  g_events.clear();
  mock::Press(60);  // light press: Freelight checks the setup straight away...
  if (motion) p.Activity();  // (the app sees the pointer move and says so)
  Pump(300);
  if (!quirky) Until([] { return mock::ForceValue() == 200; });
  mock::Press(300);  // ...so pressing all the way still works
  Pump(150);
  mock::Press(0);
  Pump(150);
  b = Buttons();
  if (motion)
    CHECK(b.size() == 2 && b[0] == BTN_HARD && b[1] == 0);
  else
    CHECK(b.size() == 3 && b[0] == BTN_SOFT && b[1] == BTN_HARD && b[2] == 0);
  if (!quirky) CHECK(mock::ForceValue() == 200);

  printf("remote stopped reporting the hard press without telling us\n");
  Pump(3200);
  mock::ForgetHardPress();
  g_events.clear();
  mock::Press(60);
  if (motion) p.Activity();
  Pump(300);
  Until([] { return Rep(0x01A8) == 1; });
  mock::Press(300);
  Pump(150);
  mock::Press(0);
  Pump(150);
  b = Buttons();
  if (motion)
    CHECK(b.size() == 2 && b[0] == BTN_HARD && b[1] == 0);
  else
    CHECK(b.size() == 3 && b[0] == BTN_SOFT && b[1] == BTN_HARD && b[2] == 0);
  CHECK(Rep(0x01A8) == 1);

  if (motion) {
    printf("light press taken over again behind our back\n");
    Pump(3200);
    mock::reporting[0x00D8] = 0x01;  // (e.g. another program)
    p.Activity();
    Pump(400);
    Until([] { return Rep(0x00D8) == 0; });
    CHECK(Rep(0x00D8) == 0);  // handed back, so...
    g_events.clear();
    mock::Press(300);  // ...the hard press keeps working
    Pump(150);
    mock::Press(0);
    Pump(150);
    b = Buttons();
    CHECK(b.size() == 2 && b[0] == BTN_HARD && b[1] == 0);
  }
  if (motion && !quirky) {
    printf("taking the light press over (older versions) stops the hard press\n");
    c.lightFromMotion = false;
    p.Configure(c);
    Pump(400);
    CHECK(!p.LightFromMotion());
    CHECK(Rep(0x00D8) == 1);
    g_events.clear();
    mock::Press(300);
    Pump(150);
    mock::Press(0);
    Pump(150);
    b = Buttons();
    CHECK(b.size() == 2 && b[0] == BTN_SOFT && b[1] == 0);  // light only: the bug users saw
    c.lightFromMotion = true;
    p.Configure(c);
    Pump(400);
    CHECK(p.LightFromMotion());
    CHECK(Rep(0x00D8) == 0);
    g_events.clear();
  }

  printf("hard press reported as another control (found by versions up to 1.0)\n");
  mock::SetHardAs(0x00FB);
  c.hardCid = 0x00FB;
  p.Configure(c);
  for (const double end = NowMs() + 5000; NowMs() < end && Rep(0x00FB) != 1;) Pump(20);  // a busy build machine takes its time
  Pump(100);
  CHECK(Rep(0x00FB) == 1);
  g_events.clear();
  mock::Press(300);
  Pump(150);
  mock::Press(0);
  Pump(150);
  b = Buttons();
  CHECK(b.size() == 2 && b[0] == BTN_HARD && b[1] == 0);
  mock::SetHardAs(0x01A8);
  c.hardCid = 0;
  p.Configure(c);
  Pump(400);
  CHECK(Rep(0x00FB) == 0);  // handed back

  printf("back and next\n");
  CHECK(Rep(0x00DC) == 0xEE);  // untouched without an action
  c.divertKeys = {0x00DC, 0x00D9};
  p.Configure(c);
  Pump(400);
  CHECK(Rep(0x00DC) == 1 && Rep(0x00D9) == 1);
  CHECK(Rep(0x00DB) == 0xEE && Rep(0x00DA) == 0xEE);
  g_events.clear();
  mock::PressButtons({0x00DC});
  Pump(150);
  mock::PressButtons({});
  Pump(150);
  mock::PressButtons({0x00D9});
  Pump(150);
  mock::PressButtons({});
  Pump(150);
  b = Buttons();
  CHECK(b.size() == 4 && b[0] == BTN_BACK_HOLD && b[1] == 0 && b[2] == BTN_NEXT && b[3] == 0);
  mock::ForgetSetup();
  mock::AnnounceReconnect();
  Pump(1500);
  CHECK(Rep(0x00DC) == 1 && Rep(0x00D9) == 1);  // set up again after sleep
  c.divertKeys.clear();
  p.Configure(c);
  Pump(400);
  CHECK(Rep(0x00DC) == 0 && Rep(0x00D9) == 0);  // handed back

  printf("haptics\n");
  size_t before;
  {
    std::lock_guard<std::mutex> lk(mock::m);
    before = mock::fromHost.size();
  }
  p.PlayHaptic(0x07);
  Pump(250);
  bool played = false;
  {
    std::lock_guard<std::mutex> lk(mock::m);
    for (size_t i = before; i < mock::fromHost.size(); ++i) {
      const auto& q = mock::fromHost[i];
      if (q[2] == 20 && (q[3] >> 4) == 4 && q[4] == 0x07) played = true;
    }
  }
  CHECK(played);

  printf("action button\n");
  c.divertAction = true;
  p.Configure(c);
  Pump(400);
  CHECK(Rep(0x01B0) == 1);

  printf("remote slept and woke up\n");
  mock::ForgetSetup();
  mock::AnnounceReconnect();
  Pump(1500);
  CHECK(Rep(0x00D8) == (motion ? 0 : 1));
  CHECK(Rep(0x01A8) == 1);
  if (!quirky) CHECK(mock::ForceValue() == 200);  // pressure sent again
  g_events.clear();
  mock::Press(300);  // hard press reporting was switched on again too
  Pump(150);
  mock::Press(0);
  Pump(150);
  b = Buttons();
  CHECK(b.size() == 2 && b[0] == BTN_HARD && b[1] == 0);

  printf("pause / resume\n");
  p.Pause(true);
  CHECK(p.Paused());
  CHECK(Rep(0x00D8) == 0);
  CHECK(Rep(0x01A8) == 0);
  CHECK(Rep(0x01B0) == 0);
  g_events.clear();
  // The laser on another button, left on the remote by an earlier version.
  {
    std::lock_guard<std::mutex> lk(mock::m);
    mock::remaps[0x01B0] = 0x00FC;
  }
  p.Pause(false);
  CHECK(WaitFor(PE_CONNECTED, 6000));
  CHECK(Rep(0x00D8) == (motion ? 0 : 1));
  CHECK(Rep(0x01A8) == 1);

  Pump(400);
  CHECK(Remap(0x01B0) == 0x01B0 && Rep(0x01B0) == 1);  // taken off, and the button is ours again

  printf("shutdown\n");
  p.Stop();
  CHECK(Rep(0x00D8) == 0);
  CHECK(Rep(0x01A8) == 0);
  CHECK(mock::dropped == 0);  // never sent commands faster than the remote accepts
  if (quirky) CHECK(mock::DeliberateDrops() == 1);

  printf("\n%s (%d failure%s)\n", g_failures ? "FAILED" : "PASSED", g_failures,
         g_failures == 1 ? "" : "s");
  return g_failures ? 1 : 0;
}
