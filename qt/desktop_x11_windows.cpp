// SPDX-License-Identifier: MIT
#include <unistd.h>

#include <functional>
#include <utility>

#include "desktop_x11_windows.h"

namespace x11 {
namespace {
constexpr uint32_t kEverywhere = ~0u;
const char* const kAbout[] = {"WM_CLASS", "_NET_WM_STATE", "_NET_WM_WINDOW_TYPE", "_NET_WM_DESKTOP", "_NET_WM_PID", "_NET_WM_STRUT_PARTIAL", "_NET_WM_STRUT"};
const char* const kOfRoot[] = {"_NET_CLIENT_LIST_STACKING", "_NET_CLIENT_LIST", "_NET_ACTIVE_WINDOW", "_NET_CURRENT_DESKTOP", "_NET_SUPPORTING_WM_CHECK"};
}  // namespace

void Windows::Start(Link* link) {
  *this = Windows();
  link_ = link;
}

void Windows::Handle(const XEvent& e) {
  if (!link_) return;
  if (e.type == PropertyNotify) {
    const auto one = [&](const char* const* names, size_t n) {
      for (size_t i = 0; i < n; ++i)
        if (e.xproperty.atom == link_->A(names[i])) return true;
      return false;
    };
    if (e.xproperty.window == link_->root) {
      rootStale_ |= one(kOfRoot, std::size(kOfRoot));
      return;
    }
    const auto it = all_.find(e.xproperty.window);
    if (it == all_.end()) return;
    if (one(kAbout, std::size(kAbout))) it->second.fresh = false, changed_ = true;
    else if (e.xproperty.atom == link_->A("_NET_WM_NAME")) it->second.titled = false, changed_ |= it->first == active_;
    return;
  }
  if (e.type != ConfigureNotify && e.type != MapNotify && e.type != UnmapNotify && e.type != ReparentNotify && e.type != DestroyNotify) return;
  if (e.type == DestroyNotify && e.xdestroywindow.window == manager_) rootStale_ = true;
  // All of these say first to whom they were sent. What we hear about the frames at the root is not about a program.
  const auto it = all_.find(e.xany.window);
  if (it != all_.end()) it->second.fresh = false, changed_ = true;
}

void Windows::Look() {
  if (!link_ || (!rootStale_ && !changed_)) return;
  Link& x = *link_;
  if (std::exchange(rootStale_, false)) {
    const auto stacking = x.Ask(x.root, kOfRoot[0]), list = x.Ask(x.root, kOfRoot[1]), active = x.Ask(x.root, kOfRoot[2]),
               desktop = x.Ask(x.root, kOfRoot[3]), check = x.Ask(x.root, kOfRoot[4]);
    std::vector<uint32_t> s = x.Numbers(stacking), l = x.Numbers(list);
    const auto first = [](const std::vector<uint32_t>& v) { return v.empty() ? 0u : v[0]; };
    active_ = first(x.Numbers(active));
    desktop_ = first(x.Numbers(desktop));
    // What a window manager wrote there stays when it goes; its own small window does not.
    const XID manager = first(x.Numbers(check));
    if (manager && manager != manager_) XSelectInput(x.d, manager, StructureNotifyMask);
    const bool alive = manager && first(x.Numbers(manager, "_NET_SUPPORTING_WM_CHECK")) == manager;
    manager_ = alive ? manager : 0;
    ordered_ = !s.empty();
    if (!ordered_) s.swap(l);
    if (!alive) s.clear();
    sees_ = alive;
    order_.assign(s.begin(), s.end());
    std::map<XID, Client> now;
    for (const XID w : order_) {
      const auto it = all_.find(w);
      if (it != all_.end()) now[w] = it->second;
      else now[w], XSelectInput(x.d, w, PropertyChangeMask | StructureNotifyMask);  // before it is asked for anything
    }
    all_.swap(now);
  }
  changed_ = false;
  std::vector<XID> stale;
  for (auto& c : all_)
    if (!c.second.fresh) stale.push_back(c.first);
  if (!stale.empty()) LookAt(stale);
  const auto front = all_.find(active_);
  if (front != all_.end() && !front->second.titled) front->second.info.title = x.Text(active_, "_NET_WM_NAME"), front->second.titled = true;

  out_.clear();
  frames_.clear();
  std::vector<Strut> struts;
  for (auto i = order_.rbegin(); i != order_.rend(); ++i) {
    const Client& c = all_[*i];
    frames_.insert(*i);
    if (c.frame) frames_.insert(c.frame);
    const bool here = c.desktop == kEverywhere || c.desktop == desktop_;
    if (here && c.shown) struts.insert(struts.end(), c.struts.begin(), c.struts.end());
    if (!here || !c.program || !c.shown || c.hidden) continue;
    WindowInfo w = c.info;
    w.focused = *i == active_;
    if (!w.focused) w.title.clear();
    // Without an order the one with the keyboard is at least in front of the others.
    out_.insert(!ordered_ && w.focused ? out_.begin() : out_.end(), std::move(w));
  }
  const auto same = [](const Strut& a, const Strut& b) { return a.edge == b.edge && a.size == b.size && a.from == b.from && a.to == b.to; };
  if (struts.size() != struts_.size() || !std::equal(struts.begin(), struts.end(), struts_.begin(), same)) strutsChanged_ = true;
  struts_ = std::move(struts);
}

void Windows::LookAt(const std::vector<XID>& stale) {
  Link& x = *link_;
  struct Asked {
    xcb_get_property_cookie_t about[std::size(kAbout)];
    xcb_get_window_attributes_cookie_t attributes;
    xcb_get_geometry_cookie_t size;
    xcb_translate_coordinates_cookie_t place;
  };
  std::vector<Asked> asked;
  for (const XID id : stale) {
    const auto w = xcb_window_t(id);
    Asked a;
    for (size_t i = 0; i < std::size(kAbout); ++i) a.about[i] = x.Ask(id, kAbout[i], 256);
    a.attributes = xcb_get_window_attributes(x.c, w);
    a.size = xcb_get_geometry(x.c, w);
    a.place = xcb_translate_coordinates(x.c, w, xcb_window_t(x.root), 0, 0);
    asked.push_back(a);
  }
  std::map<XID, XID> climb;  // the window -> where we are on the way up to the root
  for (size_t i = 0; i < stale.size(); ++i) {
    Client& c = all_[stale[i]];
    const Asked& a = asked[i];
    WindowInfo& w = c.info;
    w.app = x.ClassOf(a.about[0]);
    w.fullscreen = c.hidden = false;
    for (const uint32_t s : x.Numbers(a.about[1])) {
      w.fullscreen |= s == x.A("_NET_WM_STATE_FULLSCREEN");
      c.hidden |= s == x.A("_NET_WM_STATE_HIDDEN");
    }
    const std::vector<uint32_t> type = x.Numbers(a.about[2]);
    c.program = true;
    for (const char* no : {"DESKTOP", "DOCK", "TOOLBAR", "MENU", "SPLASH", "DROPDOWN_MENU", "POPUP_MENU", "TOOLTIP", "NOTIFICATION", "COMBO", "DND"})
      if (!type.empty() && type[0] == x.A((std::string("_NET_WM_WINDOW_TYPE_") + no).c_str())) c.program = false;
    const std::vector<uint32_t> desktop = x.Numbers(a.about[3]), pid = x.Numbers(a.about[4]);
    c.desktop = desktop.empty() ? kEverywhere : desktop[0];
    w.pid = pid.empty() ? 0 : int(pid[0]);
    w.own = w.pid == int(getpid());
    const std::vector<uint32_t> partial = x.Numbers(a.about[5]), whole = x.Numbers(a.about[6]);
    c.struts = StrutsOf(partial.size() >= 12 ? partial : whole, x.desktop);
    auto* at = xcb_get_window_attributes_reply(x.c, a.attributes, nullptr);
    c.shown = at && at->map_state == XCB_MAP_STATE_VIEWABLE;
    free(at);
    if (auto* g = xcb_get_geometry_reply(x.c, a.size, nullptr)) {
      w.w = g->width, w.h = g->height;
      free(g);
    }
    if (auto* p = xcb_translate_coordinates_reply(x.c, a.place, nullptr)) {
      w.x = p->dst_x, w.y = p->dst_y;
      free(p);
    }
    c.fresh = true;
    climb[stale[i]] = stale[i];
  }
  for (int step = 0; step < 6 && !climb.empty(); ++step) {
    std::vector<std::pair<XID, xcb_query_tree_cookie_t>> q;
    for (const auto& i : climb) q.push_back({i.first, xcb_query_tree(x.c, xcb_window_t(i.second))});
    for (const auto& i : q) {
      auto* r = xcb_query_tree_reply(x.c, i.second, nullptr);
      const XID up = r ? r->parent : 0;
      free(r);
      if (up && up != x.root) {
        climb[i.first] = up;
        continue;
      }
      all_[i.first].frame = up ? climb[i.first] : 0;
      climb.erase(i.first);
    }
  }
}

// -------------------------------------------------------------------------- screens and settings
std::vector<DisplayBox> ScreensOf(Link& x) {
  std::vector<DisplayBox> out;
  int n = 0;
  XRRMonitorInfo* m = x.randr >= 0 ? XRRGetMonitors(x.d, x.root, True, &n) : nullptr;
  bool main = false;
  std::vector<xcb_get_atom_name_cookie_t> names;
  for (int i = 0; m && i < n; ++i) names.push_back(xcb_get_atom_name(x.c, xcb_atom_t(m[i].name)));
  for (int i = 0; m && i < n; ++i) {
    DisplayBox b;
    b.x = m[i].x, b.y = m[i].y, b.w = m[i].width, b.h = m[i].height;
    b.main = m[i].primary && !main;
    main |= b.main;
    if (auto* r = xcb_get_atom_name_reply(x.c, names[size_t(i)], nullptr)) {
      b.builtin = BuiltinConnector(std::string(xcb_get_atom_name_name(r), size_t(xcb_get_atom_name_name_length(r))));
      free(r);
    }
    if (b.w > 0 && b.h > 0) out.push_back(b);
  }
  if (m) XRRFreeMonitors(m);
  if (out.empty()) out.push_back({0, 0, double(x.desktop.width()), double(x.desktop.height())});
  if (!main) out[0].main = true;  // nobody has chosen one: then the panels are on the first, too
  return out;
}

double UnitOf(Link& x) { return UnitOf(x.Text(x.Ask(x.root, "RESOURCE_MANAGER", 65536))); }

std::vector<QRect> AreasOf(Link& x) {
  std::vector<QRect> out;
  const std::vector<uint32_t> now = x.Numbers(x.root, "_NET_CURRENT_DESKTOP");
  const std::vector<uint32_t> v = x.Numbers(x.root, ("_GTK_WORKAREAS_D" + std::to_string(now.empty() ? 0 : now[0])).c_str());
  for (size_t i = 0; i + 3 < v.size(); i += 4) out.push_back(QRect(int(v[i]), int(v[i + 1]), int(v[i + 2]), int(v[i + 3])));
  return out;
}

bool AnimationsOf(Link& x) {
  const XID who = XGetSelectionOwner(x.d, x.A(("_XSETTINGS_S" + std::to_string(x.screen)).c_str()));
  int on = 1;
  if (who) XSetting(x.Text(x.Ask(who, "_XSETTINGS_SETTINGS", 65536)), "Gtk/EnableAnimations", &on);
  return on != 0;
}
}  // namespace x11
