// SPDX-License-Identifier: MIT
#include "windows_qt.h"

namespace {
std::string Lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = char(c + 32);
  return s;
}

// Windows belong together by their program. One whose program is not known stands for itself.
int Owner(const std::vector<WindowInfo>& windows, size_t i) { return windows[i].pid > 0 ? windows[i].pid : -int(i) - 2; }

int Front(const std::vector<WindowInfo>& windows) {
  for (size_t i = 0; i < windows.size(); ++i)
    if (windows[i].focused) return int(i);
  return -1;
}
}  // namespace

bool ShowsSlides(const std::string& app) {
  const std::string a = Lower(app);
  for (const char* part : {"libreoffice", "soffice", "openoffice", "onlyoffice", "pdfpc", "powerpnt"})
    if (a.find(part) != std::string::npos) return true;
  return a == "wpp";  // WPS Office
}

bool BuiltinConnector(const std::string& name) {
  const std::string n = Lower(name);
  for (const char* begin : {"edp", "lvds", "dsi"})
    if (n.compare(0, strlen(begin), begin) == 0) return true;
  return false;
}

std::vector<WindowBox> Boxes(const std::vector<WindowInfo>& windows, const std::vector<DisplayBox>& places) {
  std::vector<WindowBox> out;
  for (size_t i = 0; i < windows.size(); ++i) {
    const WindowInfo& w = windows[i];
    WindowBox b;
    b.x = w.x, b.y = w.y, b.w = w.w, b.h = w.h;
    b.pid = Owner(windows, i);
    b.program = true;
    b.own = w.own;
    b.shows = ShowsSlides(w.app);
    b.normal = !w.fullscreen;
    const int at = DisplayAt(places, w.x + w.w / 2, w.y + w.h / 2);
    if (w.fullscreen && at >= 0) {
      const DisplayBox& p = places[size_t(at)];
      if (b.w < p.w || b.h < p.h) b.x = p.x, b.y = p.y, b.w = p.w, b.h = p.h;
    }
    out.push_back(b);
  }
  return out;
}

ShowState FindShow(const std::vector<WindowInfo>& windows, const std::vector<DisplayBox>& places) {
  const int front = Front(windows);
  return FindShow(Boxes(windows, places), places, front < 0 ? -1 : Owner(windows, size_t(front)));
}

int ShownOn(const std::vector<WindowInfo>& windows, const std::vector<DisplayBox>& places, int place) {
  return place < 0 || size_t(place) >= places.size() ? -1 : FillsScreen(Boxes(windows, places), places[size_t(place)]);
}

ShowApp InFront(const std::vector<WindowInfo>& windows) {
  const int i = Front(windows);
  return i < 0 ? ShowApp::Other : ShowAppOf(windows[size_t(i)].app, windows[size_t(i)].title);
}
