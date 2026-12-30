// SPDX-License-Identifier: MIT
// TODO: step 5 of the plan. Until then a window that only says what is going on.
#include "settings_qt.h"

#include <QtWidgets/QLabel>

namespace {
QLabel* g_window = nullptr;
QtUiHost* g_host = nullptr;
}  // namespace

void ShowSettingsWindow(QtUiHost* host) {
  g_host = host;
  if (!g_window) {
    g_window = new QLabel;
    g_window->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(g_window, &QObject::destroyed, [] { g_window = nullptr; });
    g_window->setWindowTitle("Freelight");
    g_window->setWordWrap(true);
    g_window->setMargin(24);
    g_window->resize(560, 300);
  }
  RefreshSettingsWindow();
  g_window->show();
  g_window->raise();
  g_window->activateWindow();
}

void RefreshSettingsWindow() {
  if (!g_window) return;
  std::wstring t = g_host->StatusLine();
  for (const Note& n : g_host->Notes()) t += L"\n\n" + n.text + (n.commands.empty() ? L"" : L"\n" + n.commands);
  g_window->setText(QString::fromStdWString(t));
}
void RepaintSettingsWindow() {}
void CloseSettingsWindow() { delete g_window; }
bool SettingsWindowOpen() { return g_window && g_window->isVisible(); }
