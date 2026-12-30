// SPDX-License-Identifier: MIT
// X11Desktop, inside: a live picture of what is below our windows. For the magnifier, and without a compositor for everything: then our
// window is not transparent but shows a copy of what it covers.
//
// XComposite keeps each window whole in memory while it is covered ("redirected"; still drawn by the server itself), and XDamage says
// where it has changed. All of it stays inside the X server. Only while it is needed, for it costs memory and time.
#pragma once
#include <memory>
#include <utility>

#include "desktop_x11_link.h"

namespace x11 {
class Under {
 public:
  void Start(Link* link) { x_ = link; }
  // tops: all there are, from the lowest up, without ours. need: which part of the desktop is of interest. composited: somebody else draws
  // the desktop, so the wallpaper is not to be had from the root window. True: the picture may be another one now.
  // The first call has to come before our own windows cover anything.
  bool Update(const std::vector<Top>& tops, const QRect& need, bool composited);
  void Clear();
  bool Empty() const { return list_.empty() && !root_; }
  void Forget(XID w);  // it was unmapped or has gone: what we have of it is not its picture any more
  // One of them has been drawn on. True: it was; where, on the map of the desktop, comes from TakeChanged.
  bool Handle(const XEvent& e);
  QRegion TakeChanged() { return std::exchange(changed_, QRegion()); }
  void Draw(Picture to, const QRect& part);  // this part of the desktop, at the upper left corner of to

 private:
  struct Window {
    Top top;
    Pixmap map = 0;
    Picture picture = 0;
    XID damage = 0;
    XserverRegion shape = 0;  // if it is not a rectangle
    unsigned long from = 0, to = 0;  // the requests that made it
  };
  void Make(Window& w);
  void Drop(Window& w);
  void MakeRoot(bool composited);
  void DropRoot();

  Link* x_ = nullptr;
  std::vector<Window> list_;  // from the lowest up
  QRegion changed_;
  // What is below all windows.
  Picture root_ = 0;
  XID back_ = 0;
  Pixmap backMap_ = 0;
};
}  // namespace x11
