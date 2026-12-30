// SPDX-License-Identifier: MIT
// Linux: from what a desktop knows of the windows of others to the rules in src/rules.h, the same for
// X11, KDE and GNOME. Plain C++, no system calls.
#pragma once
#include "../linux/keys_linux.h"
#include "../src/rules.h"

// A window of a program: no panel, no desktop, no menu, nothing that is minimized or on another virtual desktop.
struct WindowInfo {
  std::string app;    // the class of the window on X11, its "app id" on Wayland
  std::string title;  // may stay empty; only needed of the one with the keyboard (Google Slides in a browser)
  double x = 0, y = 0, w = 0, h = 0;  // on the same map as Desktop::Screens
  int pid = 0;              // 0 = not known
  bool focused = false;     // it has the keyboard
  bool fullscreen = false;  // it says so itself. Being as large as the screen is not enough
  bool own = false;         // of Freelight
};

// Programs whose full-screen window is a show, in front or not: LibreOffice Impress and the like.
bool ShowsSlides(const std::string& app);
// Is it the screen of a laptop? By the name of its connector: "eDP-1", "LVDS-1".
bool BuiltinConnector(const std::string& name);

// For the rules. A full-screen window fills the place it is on, even if it is on the smaller one of two screens
// that show the same.
std::vector<WindowBox> Boxes(const std::vector<WindowInfo>& windows, const std::vector<DisplayBox>& places);

// windows from front to back, places from OnePerPlace.
ShowState FindShow(const std::vector<WindowInfo>& windows, const std::vector<DisplayBox>& places);
// The window that is seen on this place because it fills it: an index, or -1. (Whose picture the magnifier needs.)
int ShownOn(const std::vector<WindowInfo>& windows, const std::vector<DisplayBox>& places, int place);
// The program with the keyboard, for its own shortcuts.
ShowApp InFront(const std::vector<WindowInfo>& windows);
