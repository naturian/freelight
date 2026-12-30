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

bool GnomeShell() {
  QDBusConnectionInterface* bus = QDBusConnection::sessionBus().interface();
  return bus && bus->isServiceRegistered("org.gnome.Shell");
}
}  // namespace

std::unique_ptr<Desktop> StartDesktop(DesktopHost& host) {
  const char* only = getenv("FREELIGHT_DESKTOP");
  const auto want = [only](const char* name, bool here) { return only && *only ? !strcmp(only, name) : here; };
  const bool wayland = Set("WAYLAND_DISPLAY") || Set("WAYLAND_SOCKET"), shell = wayland && GnomeShell();
  const char* names = getenv("XDG_CURRENT_DESKTOP");  // "ubuntu:GNOME"
  std::vector<std::unique_ptr<Desktop>> all;
  if (want("kde", wayland && !shell)) all.push_back(std::make_unique<LayerDesktop>());
  // GNOME Shell may come a moment later than we. But Budgie and Phosh call themselves GNOME as well, and have a layer shell instead: so
  // that is tried first. (GNOME Shell has none.)
  if (want("gnome", shell || (wayland && names && strstr(names, "GNOME")))) all.push_back(std::make_unique<GnomeDesktop>());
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
