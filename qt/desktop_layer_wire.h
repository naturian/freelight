// SPDX-License-Identifier: MIT
// Our own connection to the Wayland compositor, for LayerDesktop: the screens, one window for each place on the layer "overlay" with
// pictures in shared memory, the pointer while it is on them, and the made-up mouse of KWin. Decides nothing. No Qt but its
// rectangles; no thread, nothing waits but Connect.
#pragma once
#include <QtCore/QRectF>
#include <QtGui/QRegion>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct wl_buffer;
struct wl_callback;
struct wl_compositor;
struct wl_cursor_theme;
struct wl_display;
struct wl_output;
struct wl_pointer;
struct wl_registry;
struct wl_seat;
struct wl_shm;
struct wl_surface;
struct wl_touch;
struct wp_cursor_shape_device_v1;
struct wp_cursor_shape_manager_v1;
struct wp_fractional_scale_manager_v1;
struct wp_fractional_scale_v1;
struct wp_viewport;
struct wp_viewporter;
struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;
struct zxdg_output_manager_v1;
struct zxdg_output_v1;
struct org_kde_kwin_fake_input;
struct kde_output_order_v1;

class LayerWindow;

class LayerWire {
 public:
  class Host {
   public:
    virtual ~Host() = default;
    virtual void OutputsChanged() = 0;               // there is news in Outputs()
    virtual void Sized(LayerWindow& w) = 0;          // Pixels() is known, or has changed
    virtual void Free(LayerWindow& w) = 0;           // the last picture is on the screen: time for the next one
    virtual void Closed(LayerWindow& w) = 0;         // the compositor has taken it away
    virtual void Entered(LayerWindow& w, double x, double y) = 0;  // the pointer, in its units
    virtual void Moved(LayerWindow& w, double x, double y) = 0;
    virtual void Left() = 0;
    virtual void Button(uint32_t code, bool down) = 0;  // BTN_LEFT ...
    virtual void Wheel(bool sideways, double value) = 0;  // kNotch for a notch, > 0 = down
    virtual void Finger(LayerWindow& w, int id, bool down, double x, double y) = 0;  // has come down there, or has moved
    virtual void FingerUp(int id) = 0;
    virtual void FingersGone() = 0;  // the compositor took them for something else
  };
  struct Output {
    LayerWire* wire = nullptr;
    wl_output* o = nullptr;
    zxdg_output_v1* xdg = nullptr;
    uint32_t id = 0;
    std::string name;
    QRect at;  // on the map of the desktop
    int modeW = 0, modeH = 0, factor = 1, transform = 0;  // in pixels, before it is turned
    bool haveMap = false;
    int scale120 = 0;  // what a window on it was told, 120 = 100 %. 0: nothing yet
    int Guess() const;  // the scale as far as it is known without a window
  };

  explicit LayerWire(Host& host) : host_(host) {}
  LayerWire(const LayerWire&) = delete;
  LayerWire& operator=(const LayerWire&) = delete;
  ~LayerWire() { Close(); }
  // A mouse with notches tells them along with a way of 15. What is made up has no notches, only the way, and programs take 10 for one.
  static constexpr double kNotch = 10;
  bool Connect();  // false: no compositor, or it has no layer shell. Waits for its first answers
  void Close();
  bool Connected() const { return display_ != nullptr; }
  int Fd() const;
  bool Dispatch();  // there is something to read. False: the connection is gone, Close comes next
  void Flush();

  const std::vector<std::unique_ptr<Output>>& Outputs() const { return outputs_; }
  void Tidy() { gone_.clear(); }  // no window is on an output any more that is not in there
  const std::string& First() const { return first_; }  // the main screen in KDE, empty if not known
  bool Kde() const { return kde_; }
  void ShowPointer(bool show);  // while it is on one of our windows
  // As soon as the compositor has dealt with everything so far.
  void After(std::function<void()> what);

  // KWin's made-up mouse, if it lets us have it.
  bool CanFake() const { return fake_ != nullptr; }
  void FakeMove(double dx, double dy);
  void FakeMoveTo(double x, double y);
  void FakeButton(uint32_t code, bool down);
  void FakeWheel(bool sideways, double value);
  void FakeTap(double x, double y);
  bool HasTouch() const { return touch_ != nullptr; }  // there is a touch screen

 private:
  friend class LayerWindow;
  struct On;  // what the compositor tells
  void Global(uint32_t id, const char* what, uint32_t version);
  void GlobalGone(uint32_t id);
  bool Wait(int ms);
  LayerWindow* WindowOf(wl_surface* s) const;

  Host& host_;
  wl_display* display_ = nullptr;
  wl_registry* registry_ = nullptr;
  wl_compositor* compositor_ = nullptr;
  wl_shm* shm_ = nullptr;
  wl_seat* seat_ = nullptr;
  uint32_t seatId_ = 0;
  wl_pointer* pointer_ = nullptr;
  wl_touch* touch_ = nullptr;
  std::vector<std::pair<int, LayerWindow*>> touched_;  // which window each finger is on
  zwlr_layer_shell_v1* shell_ = nullptr;
  wp_viewporter* viewporter_ = nullptr;
  wp_fractional_scale_manager_v1* fractional_ = nullptr;
  zxdg_output_manager_v1* maps_ = nullptr;
  wp_cursor_shape_manager_v1* shapes_ = nullptr;
  wp_cursor_shape_device_v1* shape_ = nullptr;
  org_kde_kwin_fake_input* fake_ = nullptr;
  kde_output_order_v1* order_ = nullptr;
  std::vector<std::unique_ptr<Output>> outputs_, gone_;
  std::vector<LayerWindow*> windows_;
  std::vector<std::pair<wl_callback*, std::function<void()>>> after_;
  std::string first_, orderFirst_;
  bool kde_ = false, ready_ = false;

  LayerWindow* under_ = nullptr;  // the window the pointer is on
  uint32_t entered_ = 0;
  int notches_[2] = {};  // in this frame, down and sideways
  bool show_ = true;
  wl_cursor_theme* theme_ = nullptr;
  wl_surface* arrow_ = nullptr;
  int arrowScale_ = 0;
};

// One window of ours, as large as the output it is on.
class LayerWindow {
 public:
  LayerWindow(LayerWire& wire, LayerWire::Output& output, int number);
  LayerWindow(const LayerWindow&) = delete;
  LayerWindow& operator=(const LayerWindow&) = delete;
  ~LayerWindow();
  const int number;

  bool Open() const { return surface_ != nullptr; }
  void Map();    // Sized comes when it can be drawn on
  void Unmap();  // off the screen at once. Keeps its memory, until Forget
  void Forget();
  QSize Pixels() const { return pixels_; }  // empty until the compositor has said so
  QSize Guess() const;                      // what they will be, then
  double Scale() const { return scale120_ / 120.; }
  bool Waits() const { return frame_ != nullptr; }  // for the screen: what is drawn now would not be seen
  void StopWaiting();

  // Where it takes the pointer, in its units. Everything else goes to what is below. True: that is new for the compositor, but
  // it only looks again when the pointer moves.
  bool Take(const QRegion& where);

  // Draw(part, pixels, stride) for all that has changed since this memory was last on the screen. False: not now, it is
  // remembered and Free comes.
  using Draw = std::function<void(const QRect& part, uint32_t* out, int stride)>;
  void Owe(const QRegion& changed) { owed_ += changed; }
  bool Owes() const { return !owed_.isEmpty(); }
  bool Show(const Draw& draw);
  bool Blank();  // there, but nothing to be seen: only takes the pointer

 private:
  friend class LayerWire;
  struct On;
  struct Buffer {
    LayerWindow* window = nullptr;
    wl_buffer* b = nullptr;
    uint32_t* px = nullptr;
    QSize size;
    bool busy = false;
    QRegion stale;  // in here it is not what the screen shows
  };
  bool Make(Buffer& b, QSize size);
  static void Drop(Buffer& b);
  void Resize();
  void SetTake();
  void Commit(Buffer& b, const QRegion& changed);

  LayerWire& wire_;
  LayerWire::Output& output_;
  wl_surface* surface_ = nullptr;
  zwlr_layer_surface_v1* layer_ = nullptr;
  wp_viewport* view_ = nullptr;
  wp_fractional_scale_v1* fraction_ = nullptr;
  wl_callback* frame_ = nullptr;
  int w_ = 0, h_ = 0, scale120_ = 120;
  QSize pixels_;
  QRegion take_, owed_;
  bool blank_ = false, fresh_ = true, configured_ = false;
  Buffer buffers_[3], empty_;
};
