// SPDX-License-Identifier: MIT
#include "tray_qt.h"

#include <QtCore/QTimer>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusConnectionInterface>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusPendingReply>
#include <QtDBus/QDBusServiceWatcher>
#include <QtDBus/QDBusVariant>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>

static void Resources() { Q_INIT_RESOURCE(freelight); }  // from a library they do not come by themselves

namespace {
const QString kWatcher = "org.kde.StatusNotifierWatcher";

QString Text(const std::wstring& t) { return QString::fromStdWString(t); }
// An & in a menu marks a key.
QString Label(const std::wstring& t) { return Text(t).replace('&', "&&"); }

// The menu as a list first, to see whether anything in it has changed: it is filled anew while the tray may be showing it.
struct Item {
  std::wstring text;  // empty: a line
  std::function<void()> what;
  int checked = -1;  // 0, 1, or -1: nothing to check
  std::vector<Item> sub;
};

// A menu is as wide as its longest line, so a text goes over several.
void AddText(std::vector<Item>& to, const std::wstring& text) {
  constexpr size_t kMost = 50;
  for (size_t at = 0; at < text.size();) {
    size_t end = std::min(text.find(L'\n', at), text.size());
    if (end - at > kMost)
      if (const size_t gap = text.rfind(L' ', at + kMost); gap != std::wstring::npos && gap > at) end = gap;
    to.push_back({text.substr(at, end - at), nullptr});
    at = end + 1;
  }
}

// What holding or pressing the highlight button shows.
Item EffectMenu(QtUiHost* h, const std::wstring& title, Effect* field) {
  Item m{title, [] {}};
  for (Effect e : EffectChoices(true))
    m.sub.push_back({EffectName(e), [h, field, e] {
      *field = e;
      h->PrefsChanged();
    }, *field == e});
  return m;
}

std::vector<Item> Items(QtUiHost* h) {
  std::vector<Item> m;
  Settings& s = h->Prefs();
  m.push_back({h->StatusLine(), nullptr});
  AddText(m, h->Message());
  for (const Note& n : h->Notes())
    if (n.todo) {
      m.push_back({Tr(L"Something does not work yet…", L"Etwas geht noch nicht …"), [h] { ShowSettingsWindow(h); }});
      break;
    }

  m.push_back({});
  const bool one = h->RemoteConnected(SPOTLIGHT_1), two = h->RemoteConnected(SPOTLIGHT_2) || !one;
  const std::wstring p1 = one && two ? L"Spotlight 1: " : L"", p2 = one && two ? L"Spotlight 2: " : L"";
  if (two) {
    m.push_back(EffectMenu(h, p2 + Tr(L"Hold lightly", L"Leicht halten"), &s.keys[SPOTLIGHT_2].light));
    m.push_back(EffectMenu(h, p2 + Tr(L"Press hard", L"Fest drücken"), &s.keys[SPOTLIGHT_2].second));
  }
  if (one) m.push_back(EffectMenu(h, p1 + Tr(L"Hold", L"Halten"), &s.keys[SPOTLIGHT_1].light));
  if (s.laserKnown)
    m.push_back({Tr(L"Real laser", L"Echter Laser"), [h] {
      Settings& p = h->Prefs();
      p.physicalLaser = !p.physicalLaser;
      h->PrefsChanged();
    }, s.physicalLaser});

  m.push_back({});
  m.push_back({Tr(L"Clear drawing", L"Zeichnung löschen"), h->HasInk() ? std::function<void()>([h] { h->ClearInk(); }) : nullptr});
  m.push_back({h->TimerRunning() ? Tr(L"Stop the timer (", L"Timer stoppen (") + h->TimerLine() + L")" : std::wstring(Tr(L"Start the timer", L"Timer starten")),
               [h] { h->ToggleTimer(); }});
  m.push_back({Tr(L"Breathing exercise", L"Durchatmen"), [h] { h->ToggleBreath(); }, h->BreathMs() >= 0});
  m.push_back({Tr(L"Pause effects", L"Effekte pausieren"), [h] { h->TogglePause(); }, s.paused});

  m.push_back({});
  m.push_back({Tr(L"Settings…", L"Einstellungen …"), [h] { ShowSettingsWindow(h); }});
  m.push_back({Tr(L"Start at login", L"Beim Anmelden starten"), [h] {
    h->SetAutostartPref(!h->Autostart());
    RefreshSettingsWindow();
  }, h->Autostart()});

  m.push_back({});
  m.push_back({Tr(L"Quit Freelight", L"Freelight beenden"), [h] { h->Quit(); }});
  return m;
}

std::wstring Shape(const std::vector<Item>& items) {
  std::wstring t;
  for (const Item& i : items) {
    t += i.text + L"|" + std::to_wstring(i.checked) + (i.what ? L"+" : L"-") + L"\n";
    if (!i.sub.empty()) t += L"{" + Shape(i.sub) + L"}";
  }
  return t;
}

void Put(QMenu* m, const std::vector<Item>& items) {
  for (const Item& i : items) {
    if (i.text.empty()) {
      m->addSeparator();
    } else if (!i.sub.empty()) {
      Put(m->addMenu(Label(i.text)), i.sub);
    } else {
      QAction* a = m->addAction(Label(i.text));
      a->setEnabled(bool(i.what));
      a->setCheckable(i.checked >= 0);
      a->setChecked(i.checked == 1);
      // After the menu has closed: what follows may fill it anew, open a window or end the app.
      if (i.what) QObject::connect(a, &QAction::triggered, qApp, [what = i.what] { what(); }, Qt::QueuedConnection);
    }
  }
}
}  // namespace

QIcon AppIcon(bool attention) {
  Resources();
  static const QImage large(":/freelight.png");
  QIcon icon;
  for (const int s : {16, 22, 24, 32, 44, 48, 64, 128, 256}) {
    QImage i = large.scaled(s, s, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (attention) {  // a red dot with a gap around it
      QPainter p(&i);
      p.setRenderHint(QPainter::Antialiasing);
      p.setPen(Qt::NoPen);
      const double r = s * 0.18;
      const QPointF c(s - r, r);
      p.setCompositionMode(QPainter::CompositionMode_Clear);
      p.setBrush(Qt::black);
      p.drawEllipse(c, r * 1.3, r * 1.3);
      p.setCompositionMode(QPainter::CompositionMode_SourceOver);
      p.setBrush(QColor(0xE5, 0x39, 0x35));
      p.drawEllipse(c, r, r);
    }
    icon.addPixmap(QPixmap::fromImage(i));
  }
  return icon;
}

void Tray::Start() {
  QDBusConnection bus = QDBusConnection::sessionBus();
  auto* w = new QDBusServiceWatcher(kWatcher, bus, QDBusServiceWatcher::WatchForRegistration, this);
  connect(w, &QDBusServiceWatcher::serviceRegistered, this, &Tray::Look);
  bus.connect(kWatcher, "/StatusNotifierWatcher", kWatcher, "StatusNotifierHostRegistered", this, SLOT(Look()));
  Look();
  // X11 also knows an older kind of tray. Only once nothing of the new kind has come: Qt remembers what it finds.
  if (QGuiApplication::platformName() == "xcb")
    QTimer::singleShot(15000, this, [this] {
      if (!icon_ && QSystemTrayIcon::isSystemTrayAvailable()) Make();
    });
}

void Tray::Look() {
  if (icon_) return;
  QDBusMessage m = QDBusMessage::createMethodCall(kWatcher, "/StatusNotifierWatcher", "org.freedesktop.DBus.Properties", "Get");
  m << kWatcher << "IsStatusNotifierHostRegistered";
  m.setAutoStartService(false);
  auto* w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), this);
  connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
    w->deleteLater();
    const QDBusPendingReply<QDBusVariant> r = *w;
    if (!icon_ && r.isValid() && r.value().variant().toBool()) Make();
  });
}

void Tray::Make() {
  menu_ = std::make_unique<QMenu>();
  connect(menu_.get(), &QMenu::aboutToShow, this, [this] { Fill(menu_.get()); });
  icon_ = std::make_unique<QSystemTrayIcon>();
  connect(icon_.get(), &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason why) {
    if (why != QSystemTrayIcon::Context) ShowSettingsWindow(host_);
  });
  Refresh();
  icon_->setContextMenu(menu_.get());
  icon_->show();
  Log("tray: there is one");
  RefreshSettingsWindow();  // it offers to quit as long as there is none
}

void Tray::Fill(QMenu* menu) {
  const std::vector<Item> items = Items(host_);
  const std::wstring shape = Shape(items);
  if (menu == menu_.get() && shape == filled_) return;
  filled_ = shape;
  qDeleteAll(menu->findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly));
  menu->clear();
  Put(menu, items);
}

// The tray of KDE and GNOME fetches the menu ahead of time, so it is always kept as it should be.
void Tray::Refresh() {
  if (!icon_) return;
  const std::vector<Note> all = host_->Notes();
  const bool attention = std::any_of(all.begin(), all.end(), [](const Note& n) { return n.todo; });
  if (int(attention) != attention_) icon_->setIcon(AppIcon(attention));
  attention_ = attention;
  icon_->setToolTip(Text(L"Freelight – " + (host_->TimerRunning() ? host_->TimerLine() + L" · " : L"") + host_->StatusLine()));
  Fill(menu_.get());
}
