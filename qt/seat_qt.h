// SPDX-License-Identifier: MIT
// Linux: sleep, the locked screen, and another user who takes over the screen, from logind (org.freedesktop.login1) and from the
// screen savers of the desktops. Without them (no systemd or elogind) nothing is told.
#pragma once
#include <QtCore/QObject>
#include <QtCore/QVariantMap>
#include <QtDBus/QDBusConnection>

#include <functional>

class SeatWatch : public QObject {
  Q_OBJECT
 public:
  std::function<void(bool begins)> sleep;  // falls asleep, or is awake again
  std::function<void()> locked;            // the screen is locked. (Unlocking is not told: there is nothing to do)
  std::function<void(bool ours)> active;   // the screen shows our session, or that of another user
  void Start();

 private slots:
  void PrepareForSleep(bool begins);
  void Lock();
  void Saver(bool on);
  void Changed(const QString& interface, const QVariantMap& now, const QStringList& gone);

 private:
  bool ours_ = true;
};
