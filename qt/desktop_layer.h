// SPDX-License-Identifier: MIT
// Wayland compositors with zwlr_layer_shell_v1: KDE Plasma, and with less Sway and others. Our own connection, one surface on the
// layer "overlay" for each place. What only KDE can do is in kwin.*.
#pragma once
#include "desktop.h"

class LayerDesktop : public NoDesktop {  // TODO: step 4 of the plan. Then a Desktop of its own
 public:
  const char* Name() const override { return "kde"; }
  bool Start(DesktopHost& host) override;  // false: the compositor has no layer shell
};
