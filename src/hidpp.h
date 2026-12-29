// SPDX-License-Identifier: MIT
// Logitech HID++ 2.0 over a Windows HID collection.
//
// What we know about the Spotlight 2 (measured on real hardware by the foco
// and Projecteur projects; Logitech does not document any of this):
//  * It only accepts LONG reports (0x11, 20 bytes). Short reports get silence.
//  * Over Bluetooth it is device 0xFF; behind a Logi Bolt receiver it is 1..6.
//  * Buttons report nothing over HID++ until diverted with 0x1B04 setCidReporting.
//    CID 0x00D8 = highlight button light press, 0x01A8 = hard press.
//  * Do not divert raw XY, or the gyro stops moving the pointer.
//  * Commands sent back-to-back are silently dropped, so they are spaced out.
//  * Vibration is feature 0x19B0 (setState fn 2, playWaveform fn 4).
//  * How hard the highlight button must be pressed is feature 0x19C0 (force sensing
//    button; "pressure: Soft / Medium / Hard" in Logi Options+). We send it whenever the
//    remote (re)connects, like the button setup, in case the remote has lost it.
#pragma once
#include "common.h"

#include <condition_variable>
#include <map>

#include "hid.h"

namespace hidpp {

constexpr uint8_t kShort = 0x10;
constexpr uint8_t kLong = 0x11;
// Every request carries a software ID that the answer repeats. We go through 8..15, so a
// late answer to an earlier request is never taken for the answer to the current one.
inline bool IsOurSwId(uint8_t fnSw) { return (fnSw & 0x08) != 0; }
// Behind a Logi Bolt receiver an idle Spotlight 2 was measured to take 550-750 ms to
// answer. (Empty slots and remotes that are not connected are refused at once.)
constexpr int kReceiverTimeoutMs = 1500;

enum : uint16_t {
  F_ROOT = 0x0000,
  F_FEATURE_SET = 0x0001,
  F_DEVICE_INFO = 0x0003,
  F_DEVICE_NAME = 0x0005,
  F_BATTERY_STATUS = 0x1000,
  F_UNIFIED_BATTERY = 0x1004,
  F_HAPTIC = 0x19B0,
  F_FORCE_BUTTON = 0x19C0,
  F_PRESENTER = 0x1A00,
  F_REPROG_V4 = 0x1B04,
  F_WIRELESS_STATUS = 0x1D4B,
  F_POINTER_SPEED = 0x2205,
};

enum : uint16_t {
  CID_HIGHLIGHT_SOFT = 0x00D8,
  CID_HIGHLIGHT_HARD = 0x01A8,
  CID_ACTION = 0x01B0,
  CID_TAP = 0x0050,
  CID_DOUBLETAP = 0x00DF,
  CID_NEXT = 0x00D9,
  CID_NEXT_HOLD = 0x00DA,
  CID_BACK = 0x00DB,
  CID_BACK_HOLD = 0x00DC,
  CID_LASER_SHORT = 0x00FB,
  CID_LASER_LONG = 0x00FC,
};

// Reprog-controls capability flags (getCidInfo bytes 4 | 8 << 8)
enum : uint16_t {
  KF_MOUSE = 0x01, KF_FN = 0x02, KF_NONSTD = 0x04, KF_FN_SENS = 0x08,
  KF_REPROGRAMMABLE = 0x10, KF_DIVERTABLE = 0x20, KF_PERSIST_DIVERTABLE = 0x40,
  KF_VIRTUAL = 0x80, KF_RAW_XY = 0x100, KF_FORCE_RAW_XY = 0x200,
  KF_ANALYTICS = 0x400, KF_RAW_WHEEL = 0x800,
};

const char* FeatureName(uint16_t id);
const char* ControlName(uint16_t cid);
const char* ErrorName(uint8_t code);

struct Reply {
  bool ok = false;
  bool timeout = false;
  bool writeFailed = false;
  bool fromReceiver = false;  // a HID++ 1.0 error: the receiver could not deliver the request
  uint8_t error = 0;
  uint8_t d[16]{};
  // Worth trying again later: no answer, busy, or the remote is out of range.
  bool Temporary() const {
    if (ok) return false;
    if (!error) return true;
    return fromReceiver ? error == 4 || error == 7 || error == 8 || error == 9 : error == 8;
  }
  std::string Describe() const;
};

struct Control {
  uint16_t cid = 0, tid = 0, flags = 0;
  uint8_t pos = 0, group = 0, gmask = 0;
  // current reporting (getCidReporting)
  bool haveReporting = false;
  uint16_t repFlags = 0, remap = 0;
};

class Device {
 public:
  using NotifyFn = std::function<void(const uint8_t*, size_t)>;
  using GoneFn = std::function<void()>;

  ~Device() { Close(); }
  // longCol: the collection that carries 20-byte reports. shortCol (optional):
  // a receiver's 7-byte collection, used for connect/disconnect notifications.
  bool Open(const HidInfo& longCol, const HidInfo* shortCol, NotifyFn onNotify, GoneFn onGone);
  void Close();
  bool IsOpen() const { return long_.IsOpen(); }

  // Find a Spotlight on this channel. Sets devIdx. Returns false if none answers.
  bool Locate(std::string* nameOut);

  Reply Call(uint8_t featIdx, uint8_t fn, std::initializer_list<uint8_t> params,
             int timeoutMs = 450);
  Reply CallBuf(uint8_t featIdx, uint8_t fn, const uint8_t* params, size_t n, int timeoutMs);
  // expect/expectLen: the reply must start with these bytes (e.g. the CID a
  // setCidReporting reply echoes), so a late answer to an earlier request is never
  // mistaken for this one.
  Reply CallDev(uint8_t dev, uint8_t featIdx, uint8_t fn, const uint8_t* params, size_t n,
                int timeoutMs, const uint8_t* expect = nullptr, size_t expectLen = 0);
  // Fire and forget (no wait for the reply).
  bool Send(uint8_t featIdx, uint8_t fn, std::initializer_list<uint8_t> params);

  uint8_t FeatureIndex(uint16_t featureId);  // 0 = not supported
  std::string ReadName();
  bool ProtocolVersion(uint8_t& major, uint8_t& minor);
  std::vector<Control> ReadControls(bool withReporting);
  Reply SetCidReporting(uint16_t cid, uint8_t flags, uint16_t remap);
  Reply GetCidReporting(uint16_t cid);

  uint8_t devIdx = 0xFF;
  bool viaReceiver = false;
  const HidInfo& LongInfo() const { return long_.Info(); }

 private:
  void OnReport(const uint8_t* r, size_t n);
  HidChannel long_, short_;
  NotifyFn onNotify_;
  std::mutex callMutex_;   // one request at a time
  std::mutex m_;
  std::condition_variable cv_;
  bool pending_ = false, done_ = false;
  uint8_t pDev_ = 0, pFeat_ = 0, pFnSw_ = 0;
  uint8_t pExpect_[2]{};
  size_t pExpectLen_ = 0;
  Reply reply_;
  static std::atomic<double> lastWrite_;  // shared: the remote cares about spacing, not about our objects
  std::map<uint16_t, uint8_t> features_;
};

bool IsSpotlightPid(uint16_t pid);
bool IsReceiverPid(uint16_t pid);

// What Logi Options+ sends (0x19C0 function 6: button, 3, 0) so that the hard press is reported.
constexpr uint8_t kForceReportingOn = 3;

// Pointer speed (0x2205: function 0 reads, 1 sets): both remotes take 0x10..0x19 and start
// with 0x14. We call that 0..9 with 4 in the middle.
constexpr int kSpeedLevels = 10, kSpeedDefault = 4;
inline uint8_t SpeedValue(int level) { return uint8_t(0x10 + (level < 0 ? 0 : level > 9 ? 9 : level)); }

// Force sensing value for a hard press "force" level (like "pressure" in Logi Options+),
// around the remote's own default: 0 Lightest = the lowest value the remote allows,
// 1 Soft = halfway between that and the default, 2 Medium = the default, 3 Firm = as far
// above the default as Lightest is below it. (The Spotlight 2 refuses values far above
// its default even though it reports a much higher maximum.)
inline uint16_t PressureTarget(uint16_t def, uint16_t mn, uint16_t mx, int level) {
  int t = def;
  if (level <= 0) t = mn;
  else if (level == 1) t = def - (int(def) - mn) / 2;
  else if (level >= 3) t = def + (int(def) - mn);
  return uint16_t(t < mn ? mn : t > mx ? mx : t);
}

// The force sensing button's "set" takes the same layout as its "get" returns, after the
// button number: build it from a fresh read so that values we do not understand are kept.
inline size_t ForceSetParams(uint8_t button, const uint8_t* current, uint16_t value,
                             uint8_t out[16]) {
  out[0] = button;
  memcpy(out + 1, current, 15);
  out[1] = uint8_t(value >> 8);
  out[2] = uint8_t(value & 0xFF);
  return 16;
}

}  // namespace hidpp
