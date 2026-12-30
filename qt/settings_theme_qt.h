// SPDX-License-Identifier: MIT
// Linux: light or dark, and the accent colour, where Qt does not take them from the desktop by itself: on GNOME and the like, before
// Qt 6.5 always. KDE has a theme for Qt that does it, and so may others; then nothing happens here.
#pragma once
#include <QtGui/QPalette>

class QString;

// Sets the palette of the app, now and whenever the user changes it. To be called before the first window; once is enough.
void FollowTheme();

QPalette ThemePalette(bool dark, const QColor& accent);
QColor YaruAccent(const QString& gtkTheme);  // Ubuntu has the accent in the name of its theme. Invalid: another theme
