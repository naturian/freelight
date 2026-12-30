// SPDX-License-Identifier: MIT
#include "seat_qt.h"

#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusConnectionInterface>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusObjectPath>
#include <QtDBus/QDBusReply>
#include <QtDBus/QDBusVariant>

#include "../src/common.h"

namespace {
const QString kLogind = "org.freedesktop.login1", kManager = "org.freedesktop.login1.Manager", kSession = "org.freedesktop.login1.Session",
              kProperties = "org.freedesktop.DBus.Properties";
constexpr int kLimit = 1000;  // ms

QDBusMessage Ask(const QString& path, const QString& interface, const QString& what, const QVariantList& with) {
  QDBusMessage m = QDBusMessage::createMethodCall(kLogind, path, interface, what);
  m.setArguments(with);
  return QDBusConnection::systemBus().call(m, QDBus::Block, kLimit);
}

// An app started by the desktop often belongs to the user and not to a session. Then it is the one the user looks at.
QString OurSession() {
  const QString id = qEnvironmentVariable("XDG_SESSION_ID");
  if (!id.isEmpty()) {
    const QDBusReply<QDBusObjectPath> r = Ask("/org/freedesktop/login1", kManager, "GetSession", {id});
    if (r.isValid()) return r.value().path();
  }
  const QDBusReply<QDBusVariant> r = Ask("/org/freedesktop/login1/user/self", kProperties, "Get", {"org.freedesktop.login1.User", "Display"});
  if (!r.isValid()) return {};
  const QDBusArgument a = r.value().variant().value<QDBusArgument>();
  QString name;
  QDBusObjectPath path;
  if (a.currentType() != QDBusArgument::StructureType) return {};
  a.beginStructure();
  a >> name >> path;
  a.endStructure();
  return name.isEmpty() ? QString() : path.path();
}
}  // namespace

void SeatWatch::Start() {
  QDBusConnection system = QDBusConnection::systemBus(), session = QDBusConnection::sessionBus();
  for (const char* saver : {"org.freedesktop.ScreenSaver", "org.gnome.ScreenSaver", "org.cinnamon.ScreenSaver", "org.mate.ScreenSaver",
                            "org.xfce.ScreenSaver"})
    session.connect("", "", saver, "ActiveChanged", this, SLOT(Saver(bool)));
  if (!system.isConnected() || !system.interface()->isServiceRegistered(kLogind)) return Log("seat: no logind");
  system.connect(kLogind, "/org/freedesktop/login1", kManager, "PrepareForSleep", this, SLOT(PrepareForSleep(bool)));
  const QString path = OurSession();
  if (path.isEmpty()) return Log("seat: our session is not known, another user is not noticed");
  system.connect(kLogind, path, kSession, "Lock", this, SLOT(Lock()));
  system.connect(kLogind, path, kProperties, "PropertiesChanged", this, SLOT(Changed(QString, QVariantMap, QStringList)));
  Log("seat: %s", qPrintable(path));
}

void SeatWatch::PrepareForSleep(bool begins) {
  if (sleep) sleep(begins);
}
void SeatWatch::Lock() {
  if (locked) locked();
}
void SeatWatch::Saver(bool on) {
  if (on) Lock();
}
void SeatWatch::Changed(const QString& interface, const QVariantMap& now, const QStringList&) {
  if (interface != kSession) return;
  if (now.value("LockedHint").toBool()) Lock();
  const auto it = now.find("Active");
  if (it == now.end() || it->toBool() == ours_) return;
  ours_ = it->toBool();
  if (active) active(ours_);
}
