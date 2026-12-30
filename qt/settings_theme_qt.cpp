// SPDX-License-Identifier: MIT
#include "settings_theme_qt.h"

#include <QtCore/QHash>
#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusVariant>
#include <QtWidgets/QApplication>
#include <QtWidgets/QStyle>

namespace {
const QString kPortal = "org.freedesktop.portal.Desktop", kPath = "/org/freedesktop/portal/desktop", kSettings = "org.freedesktop.portal.Settings",
              kLook = "org.freedesktop.appearance", kGnome = "org.gnome.desktop.interface";

QVariant Bare(QVariant v) {
  while (v.canConvert<QDBusVariant>() && v.userType() == qMetaTypeId<QDBusVariant>()) v = v.value<QDBusVariant>().variant();
  return v;
}
QDBusMessage Question(const QString& space, const QString& key, bool start) {
  QDBusMessage m = QDBusMessage::createMethodCall(kPortal, kPath, kSettings, "Read");
  m << space << key;
  m.setAutoStartService(start);
  return m;
}
QVariant Answer(const QDBusMessage& r) {
  return r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty() ? Bare(r.arguments().first()) : QVariant();
}
// Only of a portal that runs already, and not for long: everything else stands still meanwhile.
QVariant Ask(const QString& space, const QString& key) {
  return Answer(QDBusConnection::sessionBus().call(Question(space, key, false), QDBus::Block, 200));
}

QColor Accent(const QVariant& v) {  // three numbers from 0 to 1, or others for "none"
  if (v.userType() != qMetaTypeId<QDBusArgument>()) return {};
  const auto a = v.value<QDBusArgument>();
  if (a.currentSignature() != "(ddd)") return {};
  double r = -1, g = -1, b = -1;
  a.beginStructure();
  a >> r >> g >> b;
  a.endStructure();
  const auto ok = [](double c) { return c >= 0 && c <= 1; };
  return ok(r) && ok(g) && ok(b) ? QColor::fromRgbF(float(r), float(g), float(b)) : QColor();
}

class Theme : public QObject {
  Q_OBJECT
 public:
  explicit Theme(QObject* parent) : QObject(parent) {
    // Nobody else has chosen colours: they are still those the style has by itself.
    const QPalette now = QApplication::palette(), own = QApplication::style()->standardPalette();
    for (const auto role : {QPalette::Window, QPalette::Base, QPalette::Text, QPalette::Highlight})
      if (now.color(role) != own.color(role)) return;
    QDBusConnection::sessionBus().connect(kPortal, kPath, kSettings, "SettingChanged", this, SLOT(Changed(QString, QString, QDBusVariant)));
    if (const QVariant scheme = Ask(kLook, "color-scheme"); scheme.isValid()) {
      Take(scheme);
      return;
    }
    // Right after the login nobody may have needed the portal yet. Then this starts it, and the colours come a moment later.
    // Without one it stays as Qt has it.
    auto* w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(Question(kLook, "color-scheme", true)), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
      w->deleteLater();
      if (const QVariant scheme = Answer(w->reply()); scheme.isValid()) Take(scheme);
    });
  }

 private slots:
  void Changed(const QString& space, const QString& key, const QDBusVariant& value) {
    const QVariant v = Bare(value.variant());
    if (space == kLook && key == "color-scheme") dark_ = v.toUInt() == 1;
    else if (space == kLook && key == "accent-color") accent_ = Accent(v);
    else if (const QColor c = space == kGnome && key == "gtk-theme" ? YaruAccent(v.toString()) : QColor(); c.isValid()) accent_ = c;
    else return;
    QApplication::setPalette(ThemePalette(dark_, accent_));
  }

 private:
  void Take(const QVariant& scheme) {
    dark_ = scheme.toUInt() == 1;
    accent_ = Accent(Ask(kLook, "accent-color"));
    if (!accent_.isValid()) accent_ = YaruAccent(Ask(kGnome, "gtk-theme").toString());
    QApplication::setPalette(ThemePalette(dark_, accent_));
  }
  bool dark_ = false;
  QColor accent_;
};
}  // namespace

void FollowTheme() {
  static bool done = false;
  if (std::exchange(done, true) || !QApplication::style() || QApplication::style()->name().compare("fusion", Qt::CaseInsensitive)) return;
  new Theme(qApp);
}

// The colours of libadwaita, for the style that Qt brings along.
QPalette ThemePalette(bool dark, const QColor& wanted) {
  const QColor accent = wanted.isValid() ? wanted : QColor(0x35, 0x84, 0xE4);
  const QColor window = dark ? QColor(0x24, 0x24, 0x26) : QColor(0xFA, 0xFA, 0xFB), base = dark ? QColor(0x1D, 0x1D, 0x20) : QColor(Qt::white),
               text = dark ? QColor(Qt::white) : QColor(0x2E, 0x2E, 0x33), button = dark ? QColor(0x3A, 0x3A, 0x3E) : QColor(0xF2, 0xF2, 0xF4);
  QPalette p(button, window);
  for (const auto r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText}) p.setColor(r, text);
  p.setColor(QPalette::Base, base);
  p.setColor(QPalette::AlternateBase, dark ? QColor(0x2A, 0x2A, 0x2D) : QColor(0xF3, 0xF3, 0xF5));
  p.setColor(QPalette::ToolTipBase, dark ? QColor(0x38, 0x38, 0x3B) : QColor(Qt::white));
  p.setColor(QPalette::PlaceholderText, QColor(text.red(), text.green(), text.blue(), 128));
  p.setColor(QPalette::Highlight, accent);
  p.setColor(QPalette::HighlightedText, Qt::white);
  p.setColor(QPalette::Link, dark ? accent.lighter(135) : accent.darker(110));
  const QColor off(text.red(), text.green(), text.blue(), 110);
  for (const auto r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) p.setColor(QPalette::Disabled, r, off);
  p.setColor(QPalette::Disabled, QPalette::Highlight, dark ? QColor(0x55, 0x55, 0x5A) : QColor(0xC0, 0xC0, 0xC5));
  return p;
}

QColor YaruAccent(const QString& theme) {
  static const QHash<QString, uint> all = {{"", 0xE95420}, {"bark", 0x787859}, {"sage", 0x657B69}, {"olive", 0x4B8501}, {"viridian", 0x03875B},
                                           {"prussiangreen", 0x308280}, {"blue", 0x0073E5}, {"purple", 0x7764D8}, {"magenta", 0xB34CB3}, {"red", 0xDA3450}};
  if (!theme.startsWith("Yaru")) return {};
  QString name = theme.mid(4);
  if (name.endsWith("-dark")) name.chop(5);
  const auto i = all.find(name.mid(1));
  return i == all.end() ? QColor() : QColor::fromRgb(QRgb(*i));
}

#include "settings_theme_qt.moc"
