// SPDX-License-Identifier: MIT
// Linux: plugs the simulated remote of mock_hid.cpp into the kernel as a HID device (/dev/uhid,
// needs root), so that the real hidraw code can be tested without hardware.
//   virtual_remote receiver|one|bluetooth     then commands on stdin, see below
#include "mock_hid.h"  // before linux/input.h, which has macros called BTN_BACK and the like

#include <fcntl.h>
#include <linux/uhid.h>
#include <poll.h>
#include <unistd.h>

#include <deque>
#include <sstream>

namespace mock {
void Handle(const uint8_t* q);
extern std::deque<std::pair<double, std::vector<uint8_t>>> toHost;
}  // namespace mock

namespace {
// HID++ short, long and the "DJ" reports, as a Logitech receiver describes them.
const uint8_t kReceiver[] = {
    0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x10, 0x75, 0x08, 0x95, 0x06, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x09, 0x01, 0x81, 0x00, 0x09, 0x01, 0x91, 0x00, 0xC0,
    0x06, 0x00, 0xFF, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x11, 0x75, 0x08, 0x95, 0x13, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x09, 0x02, 0x81, 0x00, 0x09, 0x02, 0x91, 0x00, 0xC0,
    0x06, 0x00, 0xFF, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x20, 0x75, 0x08, 0x95, 0x0E, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x09, 0x41, 0x81, 0x00, 0x09, 0x41, 0x91, 0x00, 0x85, 0x21, 0x95, 0x1F, 0x09, 0x42, 0x81, 0x00, 0x09, 0x42,
    0x91, 0x00, 0xC0};
const uint8_t kBluetooth[] = {0x06, 0x43, 0xFF, 0x0A, 0x02, 0x02, 0xA1, 0x01, 0x85, 0x11, 0x75, 0x08, 0x95, 0x13, 0x15,
                              0x00, 0x26, 0xFF, 0x00, 0x09, 0x02, 0x81, 0x00, 0x09, 0x02, 0x91, 0x00, 0xC0};

bool SendEvent(int fd, const uhid_event& e) { return write(fd, &e, sizeof e) == ssize_t(sizeof e); }

void Command(const std::string& line) {
  std::istringstream in(line);
  std::string what;
  in >> what;
  if (what == "press") {  // press 00DA: a button as a hex number, none = all let go
    uint16_t cid = 0;
    in >> std::hex >> cid;
    if (cid) mock::PressButtons({cid});
    else mock::PressButtons({});
  } else if (what == "force") {
    int f = 0;
    in >> f;
    mock::Press(f);
  } else if (what == "move") {
    int dx = 0, dy = 0;
    in >> dx >> dy;
    mock::Move(dx, dy);
  } else if (what == "restart") {  // switched off and on
    mock::ForgetSetup();
    mock::AnnounceReconnect();
  }
}
}  // namespace

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "receiver";
  const bool bt = mode == "bluetooth", one = mode == "one";
  mock::SetReceiverMode(!bt);
  if (one) mock::SetSpotlight1(true);
  const int fd = open("/dev/uhid", O_RDWR | O_CLOEXEC);
  if (fd < 0) {
    perror("/dev/uhid");
    return 77;  // "skipped" for the caller
  }
  uhid_event e{};
  e.type = UHID_CREATE2;
  snprintf(reinterpret_cast<char*>(e.u.create2.name), sizeof e.u.create2.name, "Freelight test remote");
  const uint8_t* d = bt ? kBluetooth : kReceiver;
  const size_t n = bt ? sizeof kBluetooth : sizeof kReceiver;
  memcpy(e.u.create2.rd_data, d, n);
  e.u.create2.rd_size = uint16_t(n);
  e.u.create2.bus = bt ? 0x05 : 0x03;
  e.u.create2.vendor = 0x046D;
  e.u.create2.product = bt ? 0xB506 : one ? 0xC53E : 0xC548;
  if (!SendEvent(fd, e)) {
    perror("UHID_CREATE2");
    return 77;
  }
  std::string typed;
  double lastRequest = -1e9;
  for (;;) {
    pollfd p[2] = {{fd, POLLIN, 0}, {0, POLLIN, 0}};
    poll(p, 2, 2);
    if (p[0].revents & POLLIN) {
      uhid_event in{};
      if (read(fd, &in, sizeof in) > 0 && in.type == UHID_OUTPUT) {
        std::vector<uint8_t> q(in.u.output.data, in.u.output.data + in.u.output.size);
        q.resize(20, 0);
        // The real remote drops commands that come too close together.
        if (NowMs() - lastRequest >= 20) mock::Handle(q.data());
        lastRequest = NowMs();
      }
    }
    if (p[1].revents) {
      char buf[256];
      const ssize_t got = read(0, buf, sizeof buf);
      if (got <= 0) break;  // the test is over: unplug
      typed.append(buf, size_t(got));
      for (size_t nl; (nl = typed.find('\n')) != std::string::npos; typed.erase(0, nl + 1)) Command(typed.substr(0, nl));
    }
    for (;;) {
      std::vector<uint8_t> r;
      {
        std::lock_guard<std::mutex> lk(mock::m);
        if (mock::toHost.empty() || mock::toHost.front().first > NowMs()) break;
        r = mock::toHost.front().second;
        mock::toHost.pop_front();
      }
      uhid_event out{};
      out.type = UHID_INPUT2;
      out.u.input2.size = uint16_t(r.size());
      memcpy(out.u.input2.data, r.data(), r.size());
      SendEvent(fd, out);
    }
  }
  uhid_event bye{};
  bye.type = UHID_DESTROY;
  SendEvent(fd, bye);
  close(fd);
  return 0;
}
