// SPDX-License-Identifier: MIT
#include "desktop_layer_wire.h"

#include <errno.h>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-cursor.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "../src/common.h"
#include "cursor-shape-v1.h"
#include "fake-input.h"
#include "fractional-scale-v1.h"
#include "kde-output-order-v1.h"
#include "viewporter.h"
#define namespace scope  // the name of an argument
#include "wlr-layer-shell-unstable-v1.h"
#undef namespace
#include "xdg-output-unstable-v1.h"

// Two requests that we never use name things of other protocols. This saves having those here as well.
extern "C" {
extern const wl_interface xdg_popup_interface, zwp_tablet_tool_v2_interface;
const wl_interface xdg_popup_interface = {"xdg_popup", 1, 0, nullptr, 0, nullptr};
const wl_interface zwp_tablet_tool_v2_interface = {"zwp_tablet_tool_v2", 1, 0, nullptr, 0, nullptr};
}

namespace {
template <class T>
void Destroy(T*& what, void (*how)(T*)) {
  if (what) how(what);
  what = nullptr;
}
}  // namespace

// -------------------------------------------------------------------------- what the compositor tells
struct LayerWire::On {
  static LayerWire& W(void* d) { return *static_cast<LayerWire*>(d); }
  static Output& O(void* d) { return *static_cast<Output*>(d); }

  static void Global(void* d, wl_registry*, uint32_t id, const char* what, uint32_t version) { W(d).Global(id, what, version); }
  static void Gone(void* d, wl_registry*, uint32_t id) { W(d).GlobalGone(id); }

  // ---- screens. Without xdg-output their place on the map is only guessed.
  static void Geometry(void* d, wl_output*, int32_t x, int32_t y, int32_t, int32_t, int32_t, const char*, const char*, int32_t transform) {
    O(d).transform = transform;
    if (!O(d).haveMap) O(d).at.moveTo(x, y);
  }
  static void Mode(void* d, wl_output*, uint32_t flags, int32_t w, int32_t h, int32_t) {
    if (flags & WL_OUTPUT_MODE_CURRENT) O(d).modeW = w, O(d).modeH = h;
  }
  static void Factor(void* d, wl_output*, int32_t factor) { O(d).factor = std::max(factor, 1); }
  static void Name(void* d, wl_output*, const char* name) { O(d).name = name; }
  static void About(void*, wl_output*, const char*) {}
  static void Done(void* d, wl_output*) {
    Output& o = O(d);
    if (!o.haveMap) {
      const bool turned = o.transform & 1;
      o.at.setSize(QSize(turned ? o.modeH : o.modeW, turned ? o.modeW : o.modeH) / o.factor);
    }
    if (o.wire->ready_) o.wire->host_.OutputsChanged();
  }
  static void MapPlace(void* d, zxdg_output_v1*, int32_t x, int32_t y) { O(d).haveMap = true, O(d).at.moveTo(x, y); }
  static void MapSize(void* d, zxdg_output_v1*, int32_t w, int32_t h) { O(d).haveMap = true, O(d).at.setSize({w, h}); }
  static void MapDone(void* d, zxdg_output_v1*) { Done(d, nullptr); }
  static void MapName(void* d, zxdg_output_v1*, const char* name) { O(d).name = name; }
  static void MapAbout(void*, zxdg_output_v1*, const char*) {}
  static void First(void* d, kde_output_order_v1*, const char* name) {
    if (W(d).orderFirst_.empty()) W(d).orderFirst_ = name;
  }
  static void OrderDone(void* d, kde_output_order_v1*) {
    LayerWire& w = W(d);
    w.first_ = std::exchange(w.orderFirst_, "");
    if (w.ready_) w.host_.OutputsChanged();
  }

  // ---- the pointer. There may be no mouse yet
  static void Can(void* d, wl_seat* s, uint32_t can);
  static void SeatName(void*, wl_seat*, const char*) {}
  static void Enter(void* d, wl_pointer*, uint32_t serial, wl_surface* s, wl_fixed_t x, wl_fixed_t y) {
    LayerWire& w = W(d);
    w.entered_ = serial;
    w.under_ = w.WindowOf(s);
    w.ShowPointer(w.show_);
    if (w.under_) w.host_.Entered(*w.under_, wl_fixed_to_double(x), wl_fixed_to_double(y));
  }
  static void Leave(void* d, wl_pointer*, uint32_t, wl_surface*) {
    if (std::exchange(W(d).under_, nullptr)) W(d).host_.Left();
  }
  static void Motion(void* d, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) {
    if (W(d).under_) W(d).host_.Moved(*W(d).under_, wl_fixed_to_double(x), wl_fixed_to_double(y));
  }
  static void Button(void* d, wl_pointer*, uint32_t, uint32_t, uint32_t code, uint32_t state) { W(d).host_.Button(code, state != 0); }
  static void Axis(void* d, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t v) {
    const int notches = axis < 2 ? std::exchange(W(d).notches_[axis], 0) : 0;
    W(d).host_.Wheel(axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL, notches ? notches * kNotch : wl_fixed_to_double(v));
  }
  static void Frame(void* d, wl_pointer*) { W(d).notches_[0] = W(d).notches_[1] = 0; }
  static void AxisSource(void*, wl_pointer*, uint32_t) {}
  static void AxisStop(void*, wl_pointer*, uint32_t, uint32_t) {}
  static void AxisDiscrete(void* d, wl_pointer*, uint32_t axis, int32_t notches) {  // comes before the way
    if (axis < 2) W(d).notches_[axis] = notches;
  }

  // ---- fingers
  static void Down(void* d, wl_touch*, uint32_t, uint32_t, wl_surface* s, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    LayerWindow* w = W(d).WindowOf(s);
    if (!w) return;
    W(d).touched_.push_back({id, w});
    W(d).host_.Finger(*w, id, true, wl_fixed_to_double(x), wl_fixed_to_double(y));
  }
  static void Slide(void* d, wl_touch*, uint32_t, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    for (const auto& [finger, w] : W(d).touched_)
      if (finger == id) return W(d).host_.Finger(*w, id, false, wl_fixed_to_double(x), wl_fixed_to_double(y));
  }
  static void Up(void* d, wl_touch*, uint32_t, uint32_t, int32_t id) {
    auto& all = W(d).touched_;
    all.erase(std::remove_if(all.begin(), all.end(), [id](const auto& t) { return t.first == id; }), all.end());
    W(d).host_.FingerUp(id);
  }
  static void Cancel(void* d, wl_touch*) {
    W(d).touched_.clear();
    W(d).host_.FingersGone();
  }

  static void After(void* d, wl_callback* c, uint32_t) {
    LayerWire& w = W(d);
    const auto i = std::find_if(w.after_.begin(), w.after_.end(), [c](const auto& a) { return a.first == c; });
    wl_callback_destroy(c);
    if (i == w.after_.end()) return;
    const auto what = std::move(i->second);
    w.after_.erase(i);
    what();
  }
};

void LayerWire::On::Can(void* d, wl_seat* s, uint32_t can) {
  static constexpr wl_pointer_listener told = [] {
    wl_pointer_listener l{};  // later versions have more, but we ask for version 5
    l.enter = Enter, l.leave = Leave, l.motion = Motion, l.button = Button, l.axis = Axis, l.frame = Frame;
    l.axis_source = AxisSource, l.axis_stop = AxisStop, l.axis_discrete = AxisDiscrete;
    return l;
  }();
  LayerWire& w = W(d);
  const bool has = can & WL_SEAT_CAPABILITY_POINTER;
  if (has && !w.pointer_) {
    w.pointer_ = wl_seat_get_pointer(s);
    wl_pointer_add_listener(w.pointer_, &told, d);
    if (w.shapes_) w.shape_ = wp_cursor_shape_manager_v1_get_pointer(w.shapes_, w.pointer_);
  }
  if (!has && w.pointer_) {
    Destroy(w.shape_, wp_cursor_shape_device_v1_destroy);
    Destroy(w.pointer_, wl_seat_get_version(s) >= 3 ? wl_pointer_release : wl_pointer_destroy);
    if (std::exchange(w.under_, nullptr)) w.host_.Left();
  }
  static constexpr wl_touch_listener fingers = [] {
    wl_touch_listener l{};
    l.down = Down, l.up = Up, l.motion = Slide, l.cancel = Cancel, l.frame = [](void*, wl_touch*) {};
    return l;
  }();
  const bool touch = can & WL_SEAT_CAPABILITY_TOUCH;
  if (touch && !w.touch_) {
    w.touch_ = wl_seat_get_touch(s);
    wl_touch_add_listener(w.touch_, &fingers, d);
  }
  if (!touch && w.touch_) {
    Destroy(w.touch_, wl_seat_get_version(s) >= 3 ? wl_touch_release : wl_touch_destroy);
    Cancel(d, nullptr);
  }
}

// -------------------------------------------------------------------------- connection
int LayerWire::Output::Guess() const {
  if (scale120) return scale120;
  const int w = transform & 1 ? modeH : modeW;
  return at.width() > 0 && w > 0 ? int(std::lround(120. * w / at.width())) : factor * 120;
}

void LayerWire::Global(uint32_t id, const char* what, uint32_t version) {
  const auto is = [what](const wl_interface& i) { return !strcmp(what, i.name); };
  const auto get = [&](auto*& to, const wl_interface& i, uint32_t most) {
    if (to || !is(i)) return false;
    to = static_cast<std::remove_reference_t<decltype(to)>>(wl_registry_bind(registry_, id, &i, std::min(version, most)));
    return true;
  };
  get(compositor_, wl_compositor_interface, 4);
  get(shm_, wl_shm_interface, 1);
  get(shell_, zwlr_layer_shell_v1_interface, 4);
  get(viewporter_, wp_viewporter_interface, 1);
  get(fractional_, wp_fractional_scale_manager_v1_interface, 1);
  get(maps_, zxdg_output_manager_v1_interface, 3);
  get(shapes_, wp_cursor_shape_manager_v1_interface, 1);
  if (get(fake_, org_kde_kwin_fake_input_interface, 4))
    org_kde_kwin_fake_input_authenticate(fake_, "Freelight", "moves the pointer to the presentation, passes clicks on");
  if (get(order_, kde_output_order_v1_interface, 1)) {
    static constexpr kde_output_order_v1_listener told = {On::First, On::OrderDone};
    kde_output_order_v1_add_listener(order_, &told, this);
  }
  if (get(seat_, wl_seat_interface, 5)) {
    static constexpr wl_seat_listener told = {On::Can, On::SeatName};
    seatId_ = id;
    wl_seat_add_listener(seat_, &told, this);
  }
  if (is(wl_output_interface)) {
    static constexpr wl_output_listener told = {On::Geometry, On::Mode, On::Done, On::Factor, On::Name, On::About};
    auto o = std::make_unique<Output>();
    o->wire = this;
    o->id = id;
    o->o = static_cast<wl_output*>(wl_registry_bind(registry_, id, &wl_output_interface, std::min(version, 4u)));
    wl_output_add_listener(o->o, &told, o.get());
    outputs_.push_back(std::move(o));
  }
  if (!strcmp(what, "org_kde_plasma_shell")) kde_ = true;
  if (maps_)
    for (auto& o : outputs_) {
      if (o->xdg) continue;
      static constexpr zxdg_output_v1_listener told = {On::MapPlace, On::MapSize, On::MapDone, On::MapName, On::MapAbout};
      o->xdg = zxdg_output_manager_v1_get_xdg_output(maps_, o->o);
      zxdg_output_v1_add_listener(o->xdg, &told, o.get());
    }
}

void LayerWire::GlobalGone(uint32_t id) {
  if (id == seatId_ && seat_) {
    On::Can(this, seat_, 0);
    Destroy(seat_, wl_seat_destroy);
  }
  const auto i = std::find_if(outputs_.begin(), outputs_.end(), [id](const auto& o) { return o->id == id; });
  if (i == outputs_.end()) return;
  for (LayerWindow* w : windows_)
    if (&w->output_ == i->get()) w->Unmap();
  Destroy((*i)->xdg, zxdg_output_v1_destroy);
  Destroy((*i)->o, wl_output_destroy);
  gone_.push_back(std::move(*i));  // its window still knows it
  outputs_.erase(i);
  if (ready_) host_.OutputsChanged();
}

bool LayerWire::Connect() {
  Close();
  display_ = wl_display_connect(nullptr);
  if (!display_) return false;
  static constexpr wl_registry_listener told = {On::Global, On::Gone};
  registry_ = wl_display_get_registry(display_);
  wl_registry_add_listener(registry_, &told, this);
  if (Wait(2000) && compositor_ && shm_ && shell_ && Wait(2000)) return ready_ = true;
  Close();
  return false;
}

void LayerWire::Close() {
  ready_ = false;
  under_ = nullptr;
  if (!display_) return;
  for (LayerWindow* w : windows_) w->Forget();
  for (auto& a : after_) wl_callback_destroy(a.first);
  after_.clear();
  for (auto& o : outputs_) {
    Destroy(o->xdg, zxdg_output_v1_destroy);
    Destroy(o->o, wl_output_destroy);
  }
  outputs_.clear();
  Destroy(arrow_, wl_surface_destroy);
  Destroy(theme_, wl_cursor_theme_destroy);
  Destroy(shape_, wp_cursor_shape_device_v1_destroy);
  Destroy(shapes_, wp_cursor_shape_manager_v1_destroy);
  Destroy(pointer_, wl_pointer_destroy);
  Destroy(touch_, wl_touch_destroy);
  touched_.clear();
  Destroy(seat_, wl_seat_destroy);
  Destroy(fake_, org_kde_kwin_fake_input_destroy);
  Destroy(order_, kde_output_order_v1_destroy);
  Destroy(maps_, zxdg_output_manager_v1_destroy);
  Destroy(fractional_, wp_fractional_scale_manager_v1_destroy);
  Destroy(viewporter_, wp_viewporter_destroy);
  if (shell_ && zwlr_layer_shell_v1_get_version(shell_) < 3) wl_proxy_destroy(reinterpret_cast<wl_proxy*>(std::exchange(shell_, nullptr)));
  Destroy(shell_, zwlr_layer_shell_v1_destroy);
  Destroy(shm_, wl_shm_destroy);
  Destroy(compositor_, wl_compositor_destroy);
  Destroy(registry_, wl_registry_destroy);
  wl_display_flush(display_);
  wl_display_disconnect(display_);
  display_ = nullptr;
  first_.clear(), orderFirst_.clear();
  kde_ = false;
}

int LayerWire::Fd() const { return display_ ? wl_display_get_fd(display_) : -1; }

// Until the compositor has answered everything so far. Only while connecting.
bool LayerWire::Wait(int ms) {
  static constexpr wl_callback_listener told = {[](void* d, wl_callback*, uint32_t) { *static_cast<bool*>(d) = true; }};
  bool done = false;
  wl_callback* c = wl_display_sync(display_);
  wl_callback_add_listener(c, &told, &done);
  for (const double end = NowMs() + ms; !done;) {
    if (wl_display_dispatch_pending(display_) < 0) break;
    if (done) break;
    wl_display_flush(display_);
    pollfd p = {Fd(), POLLIN, 0};
    const double left = end - NowMs();
    if (left <= 0 || (poll(&p, 1, int(left) + 1) < 0 && errno != EINTR)) break;
    if (p.revents && wl_display_dispatch(display_) < 0) break;
  }
  wl_callback_destroy(c);
  return done;
}

bool LayerWire::Dispatch() {
  if (!display_) return true;
  if (wl_display_dispatch(display_) >= 0) {
    Flush();
    return true;
  }
  const wl_interface* what = nullptr;
  uint32_t id = 0;
  const int e = wl_display_get_error(display_);
  if (e == EPROTO) {
    const uint32_t code = wl_display_get_protocol_error(display_, &what, &id);
    Log("layer: the compositor did not like something: %s, error %u", what ? what->name : "?", code);
  } else {
    Log("layer: the connection is gone (%s)", strerror(e));
  }
  return false;
}

void LayerWire::Flush() {
  if (display_) wl_display_flush(display_);  // an error shows when reading
}

void LayerWire::After(std::function<void()> what) {
  if (!display_) return;
  static constexpr wl_callback_listener told = {On::After};
  wl_callback* c = wl_display_sync(display_);
  wl_callback_add_listener(c, &told, this);
  after_.emplace_back(c, std::move(what));
  Flush();
}

LayerWindow* LayerWire::WindowOf(wl_surface* s) const {
  for (LayerWindow* w : windows_)
    if (s && w->surface_ == s) return w;
  return nullptr;
}

// -------------------------------------------------------------------------- pointer
void LayerWire::ShowPointer(bool show) {
  show_ = show;
  if (!under_ || !pointer_) return;
  if (!show) return wl_pointer_set_cursor(pointer_, entered_, nullptr, 0, 0);
  if (shape_) return wp_cursor_shape_device_v1_set_shape(shape_, entered_, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
  // Plasma 5: the picture of the desktop's theme, which it tells the programs it starts.
  const int scale = std::max(1, int(std::ceil(under_->Scale())));
  if (!theme_ || arrowScale_ != scale) {
    const char* size = getenv("XCURSOR_SIZE");
    Destroy(theme_, wl_cursor_theme_destroy);
    theme_ = wl_cursor_theme_load(getenv("XCURSOR_THEME"), std::max(size ? atoi(size) : 0, 24) * scale, shm_);
    arrowScale_ = scale;
  }
  wl_cursor* c = theme_ ? wl_cursor_theme_get_cursor(theme_, "default") : nullptr;
  if (!c && theme_) c = wl_cursor_theme_get_cursor(theme_, "left_ptr");
  if (!c) return;
  if (!arrow_) arrow_ = wl_compositor_create_surface(compositor_);
  const wl_cursor_image* i = c->images[0];
  wl_surface_set_buffer_scale(arrow_, scale);
  wl_surface_attach(arrow_, wl_cursor_image_get_buffer(c->images[0]), 0, 0);
  wl_surface_damage_buffer(arrow_, 0, 0, INT32_MAX, INT32_MAX);
  wl_surface_commit(arrow_);
  wl_pointer_set_cursor(pointer_, entered_, arrow_, int(i->hotspot_x) / scale, int(i->hotspot_y) / scale);
}

void LayerWire::FakeMove(double dx, double dy) {
  if (fake_) org_kde_kwin_fake_input_pointer_motion(fake_, wl_fixed_from_double(dx), wl_fixed_from_double(dy)), Flush();
}
void LayerWire::FakeMoveTo(double x, double y) {
  if (fake_) org_kde_kwin_fake_input_pointer_motion_absolute(fake_, wl_fixed_from_double(x), wl_fixed_from_double(y)), Flush();
}
void LayerWire::FakeButton(uint32_t code, bool down) {
  if (fake_) org_kde_kwin_fake_input_button(fake_, code, down), Flush();
}
void LayerWire::FakeWheel(bool sideways, double value) {
  if (fake_) org_kde_kwin_fake_input_axis(fake_, sideways, wl_fixed_from_double(value)), Flush();
}
// With a number that no real finger has: one may still be on the screen.
void LayerWire::FakeTap(double x, double y) {
  if (!fake_) return;
  constexpr uint32_t id = 1000;
  org_kde_kwin_fake_input_touch_down(fake_, id, wl_fixed_from_double(x), wl_fixed_from_double(y));
  org_kde_kwin_fake_input_touch_frame(fake_);
  org_kde_kwin_fake_input_touch_up(fake_, id);
  org_kde_kwin_fake_input_touch_frame(fake_);
  Flush();
}

// -------------------------------------------------------------------------- windows
struct LayerWindow::On {
  static LayerWindow& W(void* d) { return *static_cast<LayerWindow*>(d); }
  static void Configure(void* d, zwlr_layer_surface_v1* s, uint32_t serial, uint32_t w, uint32_t h) {
    LayerWindow& t = W(d);
    zwlr_layer_surface_v1_ack_configure(s, serial);
    t.w_ = int(w), t.h_ = int(h);
    const bool first = !std::exchange(t.configured_, true);
    const QSize before = std::exchange(t.pixels_, QSize());
    t.Resize();
    if (first || t.pixels_ != before) t.wire_.host_.Sized(t);
  }
  static void Closed(void* d, zwlr_layer_surface_v1*) {
    W(d).Unmap();
    W(d).wire_.host_.Closed(W(d));
  }
  static void Preferred(void* d, wp_fractional_scale_v1*, uint32_t scale) {
    LayerWindow& t = W(d);
    t.output_.scale120 = int(scale);
    if (t.scale120_ == int(scale)) return;
    t.scale120_ = int(scale);
    if (!t.configured_) return;
    t.Resize();
    t.wire_.host_.Sized(t);
  }
  static void Frame(void* d, wl_callback*, uint32_t) {
    W(d).StopWaiting();
    W(d).wire_.host_.Free(W(d));
  }
  static void Release(void* d, wl_buffer*) {
    Buffer& b = *static_cast<Buffer*>(d);
    b.busy = false;
    if (b.window->Owes() && !b.window->Waits()) b.window->wire_.host_.Free(*b.window);
  }
};

LayerWindow::LayerWindow(LayerWire& wire, LayerWire::Output& output, int number)
    : number(number), wire_(wire), output_(output), scale120_(wire.viewporter_ && wire.fractional_ ? output.Guess() : output.factor * 120) {
  for (Buffer& b : buffers_) b.window = this;
  empty_.window = this;
  wire_.windows_.push_back(this);
}

LayerWindow::~LayerWindow() {
  Forget();
  wire_.windows_.erase(std::find(wire_.windows_.begin(), wire_.windows_.end(), this));
}

void LayerWindow::Map() {
  if (surface_ || !wire_.shell_ || !output_.o) return;
  surface_ = wl_compositor_create_surface(wire_.compositor_);
  // The last word says what the window is for. With one that KWin does not know, it would let ours grow and shrink when they come and go. In
  // Plasma 6 a "utility" just appears (read, 6.0 to 6.8). Plasma 5 has that below a show (seen), so there it is the kind of the volume
  // display, which is above everything and fades in a little. Elsewhere the user can make rules for our name.
  const char* kind = !wire_.kde_ ? "freelight" : zwlr_layer_shell_v1_get_version(wire_.shell_) < 4 ? "on-screen-display" : "utility";
  layer_ = zwlr_layer_shell_v1_get_layer_surface(wire_.shell_, surface_, output_.o, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, kind);
  static constexpr zwlr_layer_surface_v1_listener told = {On::Configure, On::Closed};
  zwlr_layer_surface_v1_add_listener(layer_, &told, this);
  zwlr_layer_surface_v1_set_anchor(layer_, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                               ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
  zwlr_layer_surface_v1_set_exclusive_zone(layer_, -1);  // over panels, too
  zwlr_layer_surface_v1_set_keyboard_interactivity(layer_, 0);
  if (wire_.viewporter_) view_ = wp_viewporter_get_viewport(wire_.viewporter_, surface_);
  if (view_ && wire_.fractional_) {
    static constexpr wp_fractional_scale_v1_listener scale = {On::Preferred};
    fraction_ = wp_fractional_scale_manager_v1_get_fractional_scale(wire_.fractional_, surface_);
    wp_fractional_scale_v1_add_listener(fraction_, &scale, this);
  }
  fresh_ = true, blank_ = false;
  SetTake();
  wl_surface_commit(surface_);
}

void LayerWindow::Unmap() {
  StopWaiting();
  configured_ = blank_ = false;
  owed_ = QRegion();
  if (!surface_) return;
  Destroy(fraction_, wp_fractional_scale_v1_destroy);
  Destroy(view_, wp_viewport_destroy);
  Destroy(layer_, zwlr_layer_surface_v1_destroy);
  Destroy(surface_, wl_surface_destroy);
  for (Buffer& b : buffers_)
    if (b.busy) Drop(b);
  if (empty_.busy) Drop(empty_);
  wire_.touched_.erase(std::remove_if(wire_.touched_.begin(), wire_.touched_.end(), [this](const auto& t) { return t.second == this; }), wire_.touched_.end());
  if (wire_.under_ == this) {
    wire_.under_ = nullptr;
    wire_.host_.Left();
  }
}

void LayerWindow::Forget() {
  Unmap();
  for (Buffer& b : buffers_) Drop(b);
  Drop(empty_);
}

void LayerWindow::StopWaiting() { Destroy(frame_, wl_callback_destroy); }

QSize LayerWindow::Guess() const {
  const auto px = [this](int v) { return int((qint64(v) * scale120_ + 60) / 120); };
  return configured_ ? QSize(px(w_), px(h_)) : QSize(px(output_.at.width()), px(output_.at.height()));
}

void LayerWindow::Resize() {
  if (!fraction_) scale120_ = output_.factor * 120;
  pixels_ = Guess();
}

bool LayerWindow::Take(const QRegion& where) {
  if (where == take_) return false;
  take_ = where;
  if (!surface_) return false;
  SetTake();
  wl_surface_commit(surface_);
  return true;
}

void LayerWindow::SetTake() {
  wl_region* r = wl_compositor_create_region(wire_.compositor_);
  for (const QRect& q : take_) wl_region_add(r, q.x(), q.y(), q.width(), q.height());
  wl_surface_set_input_region(surface_, r);
  wl_region_destroy(r);
}

bool LayerWindow::Make(Buffer& b, QSize size) {
  if (b.b && b.size == size) return true;
  Drop(b);
  const int stride = size.width() * 4;
  const size_t n = size_t(stride) * size_t(size.height());
  const int fd = n && n < size_t(INT32_MAX) ? memfd_create("freelight", MFD_CLOEXEC) : -1;
  void* px = MAP_FAILED;
  if (fd >= 0 && ftruncate(fd, off_t(n)) == 0) px = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (px == MAP_FAILED) {
    Log("layer: no memory for a window of %dx%d (%s)", size.width(), size.height(), strerror(errno));
    if (fd >= 0) close(fd);
    return false;
  }
  static constexpr wl_buffer_listener told = {On::Release};
  wl_shm_pool* pool = wl_shm_create_pool(wire_.shm_, fd, int32_t(n));
  b.b = wl_shm_pool_create_buffer(pool, 0, size.width(), size.height(), stride, WL_SHM_FORMAT_ARGB8888);
  wl_shm_pool_destroy(pool);
  close(fd);
  wl_buffer_add_listener(b.b, &told, &b);
  b.px = static_cast<uint32_t*>(px);
  b.size = size;
  b.busy = false;
  b.stale = QRect(QPoint(), size);
  return true;
}

void LayerWindow::Drop(Buffer& b) {
  if (b.px) munmap(b.px, size_t(b.size.width()) * size_t(b.size.height()) * 4);
  Destroy(b.b, wl_buffer_destroy);
  b.px = nullptr;
  b.size = QSize();
  b.busy = false;
}

void LayerWindow::Commit(Buffer& b, const QRegion& changed) {
  if (view_) wp_viewport_set_destination(view_, w_, h_);
  else wl_surface_set_buffer_scale(surface_, output_.factor);
  wl_surface_attach(surface_, b.b, 0, 0);
  b.busy = true;
  if (changed.rectCount() > 16) {
    const QRect r = changed.boundingRect();
    wl_surface_damage_buffer(surface_, r.x(), r.y(), r.width(), r.height());
  } else {
    for (const QRect& r : changed) wl_surface_damage_buffer(surface_, r.x(), r.y(), r.width(), r.height());
  }
  static constexpr wl_callback_listener told = {On::Frame};
  StopWaiting();
  frame_ = wl_surface_frame(surface_);
  wl_callback_add_listener(frame_, &told, this);
  wl_surface_commit(surface_);
}

bool LayerWindow::Show(const Draw& draw) {
  if (!configured_ || pixels_.isEmpty()) return false;
  const QRect whole(QPoint(), pixels_);
  if (fresh_ || blank_) {
    owed_ = whole;
    for (Buffer& b : buffers_)
      if (b.b) b.stale = whole;
  }
  owed_ &= whole;
  if (owed_.isEmpty()) return true;
  if (frame_) return false;
  Buffer* free = nullptr;
  for (Buffer& b : buffers_) {  // rather one that is there already
    if (b.busy) continue;
    if (!free || (b.b && b.size == pixels_ && !(free->b && free->size == pixels_))) free = &b;
  }
  if (!free || !Make(*free, pixels_)) return false;
  for (Buffer& b : buffers_)
    if (b.b) b.stale += owed_;
  if (free->stale.rectCount() > 16) free->stale = free->stale.boundingRect();
  for (const QRect& r : free->stale & whole)
    draw(r, free->px + ptrdiff_t(r.y()) * pixels_.width() + r.x(), pixels_.width());
  free->stale = QRegion();
  fresh_ = blank_ = false;
  Commit(*free, std::exchange(owed_, QRegion()));
  return true;
}

bool LayerWindow::Blank() {
  if (!configured_ || pixels_.isEmpty()) return false;
  if (blank_) return true;
  if (!view_) {
    owed_ = QRect(QPoint(), pixels_);
    const bool ok = Show([](const QRect& r, uint32_t* out, int stride) {
      for (int y = 0; y < r.height(); ++y) std::fill_n(out + ptrdiff_t(y) * stride, r.width(), 0u);
    });
    return blank_ = ok;
  }
  owed_ = QRect(QPoint(), pixels_);  // so that it is tried again
  if (empty_.busy || !Make(empty_, {1, 1})) return false;
  *empty_.px = 0;
  owed_ = QRegion();
  fresh_ = false;
  Commit(empty_, QRect(0, 0, 1, 1));
  return blank_ = true;
}
