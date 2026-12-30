// SPDX-License-Identifier: MIT
// GNOME on Wayland: our extension inside GNOME Shell (linux/gnome-extension/) draws, this side tells it what over D-Bus.
#pragma once
#include "desktop.h"

class GnomeDesktop : public NoDesktop {  // TODO: step 3 of the plan. Then a Desktop of its own
 public:
  const char* Name() const override { return "gnome"; }
  bool Start(DesktopHost& host) override;
};
