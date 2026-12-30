// SPDX-License-Identifier: MIT
// X11 with any window manager: a click-through window for each place, with and without a compositor. Our own connection.
#pragma once
#include "desktop.h"

class X11Desktop : public NoDesktop {  // TODO: step 6 of the plan. Then a Desktop of its own
 public:
  const char* Name() const override { return "x11"; }
  bool Start(DesktopHost& host) override;
};
