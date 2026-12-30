// SPDX-License-Identifier: MIT
// X11Desktop, inside: what the desktop looks like. The windows of the programs from what the window manager tells about them (EWMH), kept up to
// date by events and looked at only when somebody asks; the screens and their size; what the desktop has set.
#pragma once
#include "../src/rules.h"
#include "desktop_x11_rules.h"
#include "windows_qt.h"

#include "desktop_x11_link.h"

namespace x11 {
class Windows {
 public:
  void Start(Link* link);
  void Stop() { link_ = nullptr; }
  // An event that may be about one of them.
  void Handle(const XEvent& e);
  // A window manager is there that keeps the list. Else nobody can tell.
  bool Sees() { return Look(), sees_; }
  bool ManagerChanged() const { return rootStale_; }  // or something else at the root: worth asking the above again
  const std::vector<WindowInfo>& Get() { return Look(), out_; }  // from front to back
  // This window below the root belongs to a program that the window manager knows: it is one, or the frame around it.
  bool Known(XID top) { return Look(), frames_.count(top) != 0; }
  std::vector<Strut> Struts() { return Look(), struts_; }
  bool TakeStrutsChanged() { return std::exchange(strutsChanged_, false); }

 private:
  struct Client {
    WindowInfo info;
    XID frame = 0;
    bool program = false;  // no panel, no desktop, no menu
    bool shown = false, hidden = false;
    uint32_t desktop = ~0u;  // on all of them
    std::vector<Strut> struts;
    bool fresh = false, titled = false;
  };
  void Look();
  void LookAt(const std::vector<XID>& stale);

  Link* link_ = nullptr;
  bool rootStale_ = true, changed_ = true, sees_ = false, ordered_ = true, strutsChanged_ = false;
  XID active_ = 0, manager_ = 0;
  uint32_t desktop_ = 0;
  std::vector<XID> order_;  // from back to front
  std::map<XID, Client> all_;
  std::vector<WindowInfo> out_;
  std::set<XID> frames_;
  std::vector<Strut> struts_;
};

std::vector<DisplayBox> ScreensOf(Link& x);
double UnitOf(Link& x);
std::vector<QRect> AreasOf(Link& x);  // where windows may be, if the window manager says it for each screen
bool AnimationsOf(Link& x);
}  // namespace x11
