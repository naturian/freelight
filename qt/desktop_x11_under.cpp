// SPDX-License-Identifier: MIT
#include <algorithm>
#include <functional>

#include "desktop_x11_under.h"

namespace x11 {
// ---- what is below all windows
void Under::MakeRoot(bool composited) {
  if (root_) return;
  Display* d = x_->d;
  XRenderPictureAttributes a{};
  if (composited) {
    // The compositor draws the wallpaper by itself, from the pixmap that is agreed upon. Mostly the desktop is a window anyway.
    const std::vector<uint32_t> map = x_->Numbers(x_->root, "_XROOTPMAP_ID");
    if (map.empty() || !map[0]) return;
    a.repeat = RepeatNormal;
    root_ = XRenderCreatePicture(d, map[0], XRenderFindVisualFormat(d, x_->plain), CPRepeat, &a);
    return;
  }
  // The root window cannot be redirected, and to draw from it is not possible where we cover it. But a window that takes its background
  // from it can: as large as the desktop, below everything, never on the screen because it is redirected by hand.
  XSetWindowAttributes s{};
  s.override_redirect = True;
  s.background_pixmap = ParentRelative;
  back_ = XCreateWindow(d, x_->root, 0, 0, unsigned(x_->desktop.width()), unsigned(x_->desktop.height()), 0, x_->depth, InputOutput, x_->plain,
                        CWOverrideRedirect | CWBackPixmap, &s);
  x_->ours.insert(back_);
  XRectangle nothing{0, 0, 0, 0};
  XShapeCombineRectangles(d, back_, ShapeInput, 0, 0, &nothing, 0, ShapeSet, Unsorted);
  XCompositeRedirectWindow(d, back_, CompositeRedirectManual);
  XLowerWindow(d, back_);
  XMapWindow(d, back_);
  backMap_ = XCompositeNameWindowPixmap(d, back_);
  root_ = XRenderCreatePicture(d, backMap_, XRenderFindVisualFormat(d, x_->plain), 0, nullptr);
}

void Under::DropRoot() {
  if (root_) XRenderFreePicture(x_->d, root_);
  if (backMap_) XFreePixmap(x_->d, backMap_);
  if (back_) XDestroyWindow(x_->d, back_), x_->ours.erase(back_);
  root_ = back_ = backMap_ = 0;
}

// ---- the windows
void Under::Make(Window& w) {
  Display* d = x_->d;
  XVisualInfo want{};
  want.visualid = w.top.visual;
  int n = 0;
  XVisualInfo* v = XGetVisualInfo(d, VisualIDMask, &want, &n);  // knows it without asking
  XRenderPictFormat* format = n > 0 ? XRenderFindVisualFormat(d, v[0].visual) : nullptr;
  if (v) XFree(v);
  w.from = x_->NextSerial();
  if (format) {
    XCompositeRedirectWindow(d, w.top.w, CompositeRedirectAutomatic);
    w.map = XCompositeNameWindowPixmap(d, w.top.w);
    w.picture = XRenderCreatePicture(d, w.map, format, 0, nullptr);
    w.damage = XDamageCreate(d, w.top.w, XDamageReportBoundingBox);
    Bool bounding = False, clip = False;
    int x, y;
    unsigned cx, cy;
    XShapeQueryExtents(d, w.top.w, &bounding, &x, &y, &cx, &cy, &clip, &x, &y, &cx, &cy);  // waits, so all of the above is done
    if (bounding) {
      w.shape = XFixesCreateRegionFromWindow(d, w.top.w, WindowRegionBounding);
      XFixesTranslateRegion(d, w.shape, w.top.at.x() + w.top.border, w.top.at.y() + w.top.border);
    }
  }
  w.to = x_->NextSerial();
}

void Under::Drop(Window& w) {
  Display* d = x_->d;
  if (!w.map) return;
  if (w.shape) XFixesDestroyRegion(d, w.shape);
  XRenderFreePicture(d, w.picture);
  XFreePixmap(d, w.map);
  XDamageDestroy(d, w.damage);
  XCompositeUnredirectWindow(d, w.top.w, CompositeRedirectAutomatic);
  w.map = 0;
}

bool Under::Update(const std::vector<Top>& tops, const QRect& need, bool composited) {
  if (!x_->below) return false;
  std::vector<Window> now;
  bool changed = Empty(), covered = false;
  std::vector<bool> kept(list_.size());
  x_->failed.clear();
  // From the uppermost down to the first one that covers everything.
  for (auto t = tops.rbegin(); t != tops.rend() && !covered; ++t) {
    if (!t->shown || t->input || !t->at.intersects(need)) continue;
    Window w;
    w.top = *t;
    for (size_t i = 0; i < list_.size(); ++i) {
      const Window& old = list_[i];
      if (kept[i] || old.top.w != t->w || old.top.at.size() != t->at.size() || old.top.border != t->border) continue;
      if (old.shape && old.top.at != t->at) continue;
      kept[i] = true;
      changed |= old.top.at != t->at;
      w.map = old.map, w.picture = old.picture, w.damage = old.damage, w.shape = old.shape;
    }
    if (!w.map) Make(w), changed = true;
    covered = w.map && !w.shape && t->depth != 32 && t->at.contains(need);
    now.push_back(w);
  }
  std::reverse(now.begin(), now.end());
  for (size_t i = 0; i < list_.size(); ++i)
    if (!kept[i]) Drop(list_[i]), changed = true;
  changed |= now.size() != list_.size();
  for (size_t i = 0; i < now.size() && !changed; ++i) changed = now[i].top.w != list_[i].top.w;
  list_.swap(now);
  if (!covered && !root_) MakeRoot(composited), changed |= root_ != 0;
  if (changed) {
    // One that was closed a moment ago has no picture. (If it only was not on the screen yet, an event tells when it is.)
    XSync(x_->d, False);
    list_.erase(std::remove_if(list_.begin(), list_.end(), [this](Window& w) {
      if (w.map && !(w.from && x_->Failed(w.from, w.to))) return false;
      Drop(w);
      return true;
    }), list_.end());
  }
  return changed;
}

void Under::Clear() {
  if (!x_ || !x_->d) return;
  for (Window& w : list_) Drop(w);
  list_.clear();
  DropRoot();
  changed_ = QRegion();
}

void Under::Forget(XID id) {
  const auto it = std::find_if(list_.begin(), list_.end(), [id](const Window& w) { return w.top.w == id; });
  if (it == list_.end()) return;
  Drop(*it);
  list_.erase(it);
}

bool Under::Handle(const XEvent& e) {
  if (x_->damage < 0 || e.type != x_->damage + XDamageNotify) return false;
  const auto& n = reinterpret_cast<const XDamageNotifyEvent&>(e);
  for (const Window& w : list_) {
    if (w.damage != n.damage) continue;
    XDamageSubtract(x_->d, n.damage, 0, 0);  // now, before we draw: what comes after it is told again
    changed_ += QRect(n.area.x, n.area.y, n.area.width, n.area.height).translated(w.top.at.topLeft() + QPoint(w.top.border, w.top.border));
    break;
  }
  return true;
}

void Under::Draw(Picture to, const QRect& r) {
  Display* d = x_->d;
  const XRenderColor black{0, 0, 0, 0xFFFF};
  XRenderFillRectangle(d, PictOpSrc, to, &black, 0, 0, unsigned(r.width()), unsigned(r.height()));
  if (root_) XRenderComposite(d, PictOpSrc, root_, 0, to, r.x(), r.y(), 0, 0, 0, 0, unsigned(r.width()), unsigned(r.height()));
  for (const Window& w : list_) {
    if (!w.top.at.intersects(r)) continue;
    if (w.shape) XFixesSetPictureClipRegion(d, to, -r.x(), -r.y(), w.shape);
    XRenderComposite(d, PictOpOver, w.picture, 0, to, r.x() - w.top.at.x(), r.y() - w.top.at.y(), 0, 0, 0, 0, unsigned(r.width()), unsigned(r.height()));
    if (w.shape) XFixesSetPictureClipRegion(d, to, 0, 0, 0);
  }
}
}  // namespace x11
