// SPDX-License-Identifier: MIT
#include "desktop.h"

#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusConnectionInterface>

#include "desktop_gnome.h"
#include "desktop_layer.h"
#include "desktop_x11.h"
#include "kwin.h"

namespace {
bool Set(const char* name) {
  const char* v = getenv(name);
  return v && *v;
}

bool Gnome() {
  QDBusConnectionInterface* bus = QDBusConnection::sessionBus().interface();
  if (bus && bus->isServiceRegistered("org.gnome.Shell")) return true;
  const char* names = getenv("XDG_CURRENT_DESKTOP");  // "ubuntu:GNOME". The shell itself may come a moment later
  return names && strstr(names, "GNOME");
}
}  // namespace

std::unique_ptr<Desktop> StartDesktop(DesktopHost& host) {
  const char* only = getenv("FREELIGHT_DESKTOP");
  const auto want = [only](const char* name, bool here) { return only && *only ? !strcmp(only, name) : here; };
  const bool wayland = Set("WAYLAND_DISPLAY") || Set("WAYLAND_SOCKET"), gnome = wayland && Gnome();
  std::vector<std::unique_ptr<Desktop>> all;
  if (want("gnome", gnome)) all.push_back(std::make_unique<GnomeDesktop>());
  if (want("kde", wayland && !gnome)) all.push_back(std::make_unique<LayerDesktop>());
  // Not on Wayland: a window through Xwayland does not follow the pointer over a Wayland program.
  if (want("x11", !wayland && Set("DISPLAY"))) all.push_back(std::make_unique<X11Desktop>());
  for (auto& d : all) {
    if (d->Start(host)) {
      Log("desktop: %s", d->Name());
      return std::move(d);
    }
    Log("desktop: %s does not work here", d->Name());
  }
  auto none = std::make_unique<NoDesktop>();
  none->Start(host);
  Log("desktop: no way to draw, %s", wayland ? "Wayland" : Set("DISPLAY") ? "X11" : "no display");
  return none;
}

void CleanUpDesktops() { kwin::CleanUp(); }
