// SPDX-License-Identifier: MIT
// Linux: the icon in the tray with the menu of the other systems. It is only made once there is a tray: at login we may be faster
// than it, and Qt asks only once whether there is one. Plain GNOME has none: there Freelight is started again for its settings.
#pragma once
#include <QtCore/QObject>
#include <QtGui/QIcon>
#include <QtWidgets/QMenu>
#include <QtWidgets/QSystemTrayIcon>

#include <memory>

#include "settings_qt.h"

QIcon AppIcon(bool attention = false);

class Tray : public QObject {
  Q_OBJECT
 public:
  explicit Tray(QtUiHost* host) : host_(host) {}
  void Start();
  void Refresh();  // status or settings have changed
  bool Shown() const { return bool(icon_); }
  void Fill(QMenu* menu);  // for the tests, too

 private slots:
  void Look();  // is there a tray now?

 private:
  void Make();
  QtUiHost* host_;
  std::unique_ptr<QMenu> menu_;
  std::unique_ptr<QSystemTrayIcon> icon_;  // goes before its menu
  std::wstring filled_;  // what is in the menu
  int attention_ = -1;
};
