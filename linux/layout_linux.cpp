// SPDX-License-Identifier: MIT
#include "layout_linux.h"

#include <errno.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xcb/xcb.h>
#include <xcb/xinput.h>
#include <xkbcommon/xkbcommon-x11.h>
#include <xkbcommon/xkbcommon.h>

namespace {
constexpr int kXkb = 8;  // XKB counts the keys of the kernel from here

xkb_context* Context() {
  static xkb_context* const c = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  return c;
}

// The keys that type something. Not the number pad: what it does depends on Num Lock.
bool Types(int code) {
  return (code >= KEY_1 && code <= KEY_EQUAL) || (code >= KEY_Q && code <= KEY_RIGHTBRACE) ||
         (code >= KEY_A && code <= KEY_GRAVE) || (code >= KEY_BACKSLASH && code <= KEY_SLASH) || code == KEY_102ND ||
         code == KEY_RO || code == KEY_YEN;
}

uint32_t Typed(xkb_keymap* map, int group, int code, bool shift) {
  xkb_state* s = xkb_state_new(map);
  if (!s) return 0;
  const xkb_mod_index_t m = xkb_keymap_mod_get_index(map, XKB_MOD_NAME_SHIFT);
  xkb_state_update_mask(s, shift && m != XKB_MOD_INVALID ? 1u << m : 0, 0, 0, 0, 0, xkb_layout_index_t(group));
  const uint32_t c = xkb_state_key_get_utf32(s, xkb_keycode_t(code + kXkb));
  xkb_state_unref(s);
  return c;
}

// ------------------------------------------------------------------ Wayland
struct Asked {
  wl_seat* seat = nullptr;
  wl_keyboard* keyboard = nullptr;
  std::string keymap;
  int group = -1;
  bool done = false;
};

const wl_keyboard_listener kKeyboard = {
    [](void* d, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
      if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && size) {
        void* p = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (p != MAP_FAILED) {
          static_cast<Asked*>(d)->keymap.assign(static_cast<const char*>(p), strnlen(static_cast<const char*>(p), size));
          munmap(p, size);
        }
      }
      close(fd);
    },
    [](void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {}, [](void*, wl_keyboard*, uint32_t, wl_surface*) {},
    [](void*, wl_keyboard*, uint32_t, uint32_t, uint32_t, uint32_t) {},
    [](void* d, wl_keyboard*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t group) { static_cast<Asked*>(d)->group = int(group); },
    [](void*, wl_keyboard*, int32_t, int32_t) {}};

const wl_seat_listener kSeat = {[](void* d, wl_seat* seat, uint32_t can) {
                                  auto* a = static_cast<Asked*>(d);
                                  if (!(can & WL_SEAT_CAPABILITY_KEYBOARD) || a->keyboard) return;
                                  a->keyboard = wl_seat_get_keyboard(seat);
                                  wl_keyboard_add_listener(a->keyboard, &kKeyboard, a);
                                },
                                [](void*, wl_seat*, const char*) {}};

const wl_registry_listener kRegistry = {[](void* d, wl_registry* r, uint32_t name, const char* what, uint32_t) {
                                          auto* a = static_cast<Asked*>(d);
                                          if (a->seat || strcmp(what, wl_seat_interface.name) != 0) return;
                                          a->seat = static_cast<wl_seat*>(wl_registry_bind(r, name, &wl_seat_interface, 1));
                                          wl_seat_add_listener(a->seat, &kSeat, a);
                                        },
                                        [](void*, wl_registry*, uint32_t) {}};

const wl_callback_listener kDone = {[](void* d, wl_callback*, uint32_t) { static_cast<Asked*>(d)->done = true; }};

// Like wl_display_roundtrip, but a desktop that hangs must not take us along.
bool Roundtrip(wl_display* w, Asked* a, double until) {
  a->done = false;
  wl_callback* cb = wl_display_sync(w);
  wl_callback_add_listener(cb, &kDone, a);
  bool ok = true;
  while (ok && !a->done) {
    while (wl_display_prepare_read(w) != 0) wl_display_dispatch_pending(w);
    wl_display_flush(w);
    pollfd p = {wl_display_get_fd(w), POLLIN, 0};
    const int wait = int(until - NowMs());
    if (a->done || wait <= 0 || poll(&p, 1, wait) <= 0) {
      wl_display_cancel_read(w);
      ok = a->done;
      break;
    }
    ok = wl_display_read_events(w) == 0 && wl_display_dispatch_pending(w) >= 0;
  }
  wl_callback_destroy(cb);
  return ok;
}

// A connection of our own for a moment, without any window.
bool AskWayland(std::string* keymap, int* group) {
  // Without a name libwayland tries "wayland-0", which may be there although this session is on X11.
  const char* name = getenv("WAYLAND_DISPLAY");
  wl_display* w = name && *name ? wl_display_connect(name) : nullptr;
  if (!w) return false;
  Asked a;
  wl_registry* r = wl_display_get_registry(w);
  wl_registry_add_listener(r, &kRegistry, &a);
  const double until = NowMs() + 300;
  // What there is; what the seat has; the layout.
  for (int i = 0; i < 3 && Roundtrip(w, &a, until); ++i) {}
  if (a.keyboard) wl_keyboard_destroy(a.keyboard);
  if (a.seat) wl_seat_destroy(a.seat);
  wl_registry_destroy(r);
  wl_display_disconnect(w);
  *keymap = a.keymap;
  *group = a.group;
  return !a.keymap.empty();
}

// ------------------------------------------------------------------ X11
// Every keyboard has a layout of its own there, and one that is plugged in later does not get what
// setxkbmap has set before. So what counts is the one of our own keyboard, if there is one yet.
int OurKeyboard(xcb_connection_t* x) {
  int id = -1;
  free(xcb_input_xi_query_version_reply(x, xcb_input_xi_query_version(x, 2, 0), nullptr));
  auto* all = xcb_input_xi_query_device_reply(x, xcb_input_xi_query_device(x, XCB_INPUT_DEVICE_ALL), nullptr);
  if (!all) return id;
  for (auto i = xcb_input_xi_query_device_infos_iterator(all); i.rem; xcb_input_xi_device_info_next(&i))
    if (i.data->type == XCB_INPUT_DEVICE_TYPE_SLAVE_KEYBOARD &&
        std::string(xcb_input_xi_device_info_name(i.data), size_t(xcb_input_xi_device_info_name_length(i.data))) == kOurKeyboard)
      id = i.data->deviceid;
  free(all);
  return id;
}

xkb_keymap* AskX11(int* group) {
  xcb_connection_t* x = xcb_connect(nullptr, nullptr);
  xkb_keymap* map = nullptr;
  if (!xcb_connection_has_error(x) &&
      xkb_x11_setup_xkb_extension(x, XKB_X11_MIN_MAJOR_XKB_VERSION, XKB_X11_MIN_MINOR_XKB_VERSION,
                                  XKB_X11_SETUP_XKB_EXTENSION_NO_FLAGS, nullptr, nullptr, nullptr, nullptr)) {
    const int32_t id = xkb_x11_get_core_keyboard_device_id(x), ours = OurKeyboard(x);
    if (id >= 0) map = xkb_x11_keymap_new_from_device(Context(), x, ours >= 0 ? ours : id, XKB_KEYMAP_COMPILE_NO_FLAGS);
    // Which of its layouts is in use is the same for all of them.
    if (xkb_state* s = map ? xkb_x11_state_new_from_device(map, x, id) : nullptr) {
      *group = int(xkb_state_serialize_layout(s, XKB_STATE_LAYOUT_EFFECTIVE));
      xkb_state_unref(s);
    }
  }
  xcb_disconnect(x);
  return map;
}

int g_group = -1;
KeyLayout g_layout;
double g_askedAt = -1e9;

const KeyLayout& Now() {
  if (NowMs() - g_askedAt > 3000) {
    const std::string before = g_layout.Name();
    g_layout = KeyLayout::OfSession();
    g_askedAt = NowMs();
    if (!g_layout || g_layout.Name() != before)
      Log("platform: keyboard layout: %s", g_layout ? g_layout.Name().c_str() : "not known, taking the American one");
    if (!g_layout) g_layout = KeyLayout::FromNames("us");
  }
  return g_layout;
}
}  // namespace

KeyLayout KeyLayout::From(xkb_keymap* map, int group) {
  KeyLayout k;
  if (!map) return k;
  k.map_ = std::shared_ptr<xkb_keymap>(map, xkb_keymap_unref);
  if (group >= 0 && group < int(xkb_keymap_num_layouts(map))) k.group_ = group;
  const char* n = xkb_keymap_layout_get_name(map, xkb_layout_index_t(std::max(k.group_, 0)));
  k.name_ = n ? n : "without a name";
  if (k.group_ < 0 && xkb_keymap_num_layouts(map) > 1) k.name_ += " (one of several)";
  return k;
}

KeyLayout KeyLayout::FromText(const std::string& keymap, int group) {
  if (!Context()) return {};
  return From(xkb_keymap_new_from_string(Context(), keymap.c_str(), XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS), group);
}

KeyLayout KeyLayout::FromNames(const std::string& layout, const std::string& variant, int group) {
  if (!Context()) return {};
  xkb_rule_names n{};
  n.layout = layout.empty() ? nullptr : layout.c_str();
  n.variant = variant.empty() ? nullptr : variant.c_str();
  return From(xkb_keymap_new_from_names(Context(), &n, XKB_KEYMAP_COMPILE_NO_FLAGS), group);
}

KeyLayout KeyLayout::OfSession() {
  if (!Context()) return {};
  std::string text;
  int group = -1;
  if (AskWayland(&text, &group)) return FromText(text, g_group >= 0 ? g_group : group);
  xkb_keymap* map = AskX11(&group);
  return From(map, group);  // X11 always tells which one is in use
}

KeySpot KeyLayout::Find(char c) const {
  if (!map_) return {};
  const int groups = int(xkb_keymap_num_layouts(map_.get()));
  std::vector<int> order;
  if (group_ >= 0) order.push_back(group_);
  for (int g = 0; g < groups; ++g)
    if (g != group_) order.push_back(g);
  for (const int g : order)
    for (const bool shift : {false, true})
      for (int code = KEY_1; code <= KEY_YEN; ++code) {
        if (!Types(code)) continue;
        const uint32_t t = Typed(map_.get(), g, code, shift);
        if (t && t < 128 && toupper(int(t)) == c) return {true, uint16_t(code), shift};
      }
  return {};
}

std::wstring KeyLayout::Label(uint16_t code) const {
  const uint32_t c = map_ && Types(code) ? Typed(map_.get(), std::max(group_, 0), code, false) : 0;
  if (c <= ' ' || c == 0x7F) return L"";
  // The upper case of letters beyond ASCII as XKB has it, whatever the locale. (The German sharp s has none.)
  const uint32_t large = xkb_keysym_to_utf32(xkb_keysym_to_upper(xkb_utf32_to_keysym(c)));
  return std::wstring(1, wchar_t(large && c != 0xDF ? large : c));
}

KeySpot FindLetter(char c) { return Now().Find(c); }
std::wstring KeyLabel(uint16_t code) { return Now().Label(code); }
void SetLayoutGroup(int group) {
  g_group = group;
  g_askedAt = -1e9;
}
