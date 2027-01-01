// SPDX-License-Identifier: MIT
// The settings window on Linux, without a desktop: uses every control and looks at what arrives in settings.ini, and whether every
// option is there that src/options.h has. Works in a home folder of its own.
//   test_qt_settings [folder]     also writes pictures of all pages there
//     LOOK=name   part of their names        FONT="Noto Sans" SIZE=10    another font
//     SCREEN=1366x700                        a small screen
//     COLOURS=adwaita|breeze|style           the palette. style: as the style has it (-style on the command line)
//   SHOW=1 test_qt_settings       on a real (or nested) desktop, with a made-up Spotlight 2; says what is chosen
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QPointer>
#include <QtCore/QTemporaryDir>
#include <QtGui/QAccessible>
#include <QtGui/QClipboard>
#include <QtGui/QPainter>
#include <QtGui/QWindow>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QStyle>
#include <stdlib.h>

#include <map>
#include <set>

#include "../linux/input_linux.h"
#include "../linux/layout_linux.h"
#include "../qt/notes_qt.h"
#include "../qt/settings_chord_qt.h"
#include "../qt/settings_theme_qt.h"
#include "../qt/settings_views_qt.h"

#include <linux/input-event-codes.h>  // after common.h

static int g_bad = 0;
#define CHECK(...) \
  do { \
    if (!(__VA_ARGS__)) printf("FAILED line %d: %s\n", __LINE__, #__VA_ARGS__), ++g_bad; \
  } while (0)

// What a mouse does, by way of the window: so that Qt knows which of its buttons are down.
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow* window, const QPointF& local, const QPointF& global, Qt::MouseButtons state, Qt::MouseButton button,
                                      QEvent::Type type, Qt::KeyboardModifiers mods, int timestamp);

struct FakeHost : QtUiHost {
  Settings s;
  LPARAM now = 0;
  bool there[MODEL_COUNT] = {true, true};
  bool speed = true, pressure = true, timer = false, start = false, esc = true, tray = true, shows = true, lens = true, typing = false, moving = true;
  double breath = -1;
  int escapes = 0, changes = 0, resets = 0, quits = 0;
  std::vector<Note> notes;
  Effect tried = Effect::None, shown = Effect::None;
  Settings& Prefs() override { return s; }
  void PrefsChanged() override {
    ++changes;
    RefreshSettingsWindow();  // like the real app
  }
  std::wstring StatusLine() override {
    if (there[0] && there[1])
      return Tr(L"Spotlight 2 (battery 85%) · Spotlight 1 (battery 40%, charging)", L"Spotlight 2 (Akku 85 %) · Spotlight 1 (Akku 40 %, lädt)");
    if (there[0]) return Tr(L"Spotlight 2 · Bluetooth · battery 85%", L"Spotlight 2 · Bluetooth · Akku 85 %");
    if (there[1]) return Tr(L"Spotlight 1 · USB receiver · battery 40%", L"Spotlight 1 · USB-Empfänger · Akku 40 %");
    return Tr(L"Looking for your Spotlight… press a button on it", L"Suche deinen Spotlight … drück eine Taste daran");
  }
  int StatusLevel() override { return !there[0] && !there[1] ? 0 : s.paused ? 2 : 1; }
  void TryEffect(Effect e) override { tried = e; }
  bool CanTry(Effect e) override { return e == Effect::Magnifier ? lens : shows; }
  bool LensAlwaysLive() override { return live; }
  bool live = false;
  void Escape() override { ++escapes, tried = Effect::None; }
  bool EscEnds() override { return esc; }
  void Preview(Effect e) override { shown = e; }
  bool HasActionButton(Model m) override { return there[0] && m == SPOTLIGHT_2; }
  bool HasPointerSpeed() override { return there[0] && speed; }
  bool HasPressure(Model m) override { return there[0] && m == SPOTLIGHT_2 && pressure; }
  LPARAM RemoteButtons(Model) override { return now; }
  bool RemoteConnected(Model m) override { return there[m]; }
  bool AnimationsOn() override { return moving; }
  bool Typing() override { return typing; }
  std::wstring TimerLine() override {
    return timer ? Tr(L"12:34 left", L"Noch 12:34") : s.timerOn ? Tr(L"Waiting for the first Next", L"Wartet auf das erste „Weiter“") : Tr(L"Not running", L"Läuft gerade nicht");
  }
  bool TimerRunning() override { return timer; }
  void ToggleTimer() override { timer = !timer; }
  double BreathMs() override { return breath; }
  void ToggleBreath() override { breath = breath < 0 ? 6200 : -1; }
  void ResetSettings() override {
    ++resets;
    s = Settings();
  }
  void ReplaceSettings(const Settings& n) override {
    ++replaced;
    s = n;
  }
  int replaced = 0;
  bool Autostart() override { return start; }
  void SetAutostartPref(bool on) override { start = on; }
  bool HasTray() override { return tray; }
  std::vector<Note> Notes() override { return notes; }
  std::wstring Message() override { return L""; }
  bool HasInk() override { return false; }
  void ClearInk() override {}
  void TogglePause() override {}
  void Quit() override { ++quits; }
};

static FakeHost host;
static QPointer<QWidget> win;

static void Spin(int ms = 0) {
  const double end = NowMs() + ms;
  do {
    QCoreApplication::sendPostedEvents();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  } while (NowMs() < end);
}
static void Open() {
  ShowSettingsWindow(&host);
  win = nullptr;
  for (QWidget* w : QApplication::topLevelWidgets())
    if (w->isVisible() && !w->parentWidget() && w->findChild<QWidget*>("status")) win = w;
  CHECK(win);
  Spin();
}
static QWidget* Page() { return win->findChild<QScrollArea*>()->widget(); }
static QWidget* Get(const QString& id) {
  for (QWidget* w : win->findChildren<QWidget*>(id))
    if (w->isVisibleTo(win)) return w;  // the ones of the page before are hidden
  return nullptr;
}
static bool Has(const wchar_t* text) {
  for (QLabel* l : Page()->findChildren<QLabel*>())
    if (l->text().contains(Qs(text))) return true;
  return false;
}
static void Mouse(QWidget* w, QPoint at, QEvent::Type type, Qt::MouseButtons held) {
  const QPoint p = w->mapTo(w->window(), at);
  if (type == QEvent::MouseMove) QCursor::setPos(w->window()->mapToGlobal(p));  // the platform asks there when a tooltip has gone
  qt_handleMouseEvent(w->window()->windowHandle(), p, w->window()->mapToGlobal(p), held, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type, {},
                      int(NowMs()));
  QCoreApplication::sendPostedEvents();
}
static void Click(QWidget* w, QPoint at) {
  Mouse(w, at, QEvent::MouseMove, {});
  Mouse(w, at, QEvent::MouseButtonPress, Qt::LeftButton);
  Mouse(w, at, QEvent::MouseButtonRelease, {});
  Spin();
}
// Uses a control the way the user does.
#define Use(...) UseAt(__LINE__, __VA_ARGS__)
static void UseAt(int line, QWidget* w, int value = 0) {
  if (!w || !w->isEnabled()) {
    printf("FAILED line %d: the control %s\n", line, w ? "cannot be used" : "is missing");
    ++g_bad;
    return;
  }
  if (auto* s = dynamic_cast<QSlider*>(w)) {
    s->setValue(value);
  } else if (auto* c = dynamic_cast<QComboBox*>(w)) {
    const int i = c->findData(value);
    c->setCurrentIndex(i);
    emit c->activated(i);
  } else if (auto* g = dynamic_cast<Segments*>(w)) {
    g->At(value)->click();
  } else if (auto* b = dynamic_cast<QAbstractButton*>(w)) {
    if (!dynamic_cast<Switch*>(w) || b->isChecked() != bool(value)) b->click();
  }
  Spin();
}
static void Pane(int p) { Use(Get("pane." + QString::number(p))); }
static void Type(int key, uint16_t code, Qt::KeyboardModifiers mods = {}, const QString& text = "", bool repeat = false, uint nativeMods = 0) {
  QWidget* to = QApplication::focusWidget() ? QApplication::focusWidget() : win.data();
  for (const auto type : {QEvent::ShortcutOverride, QEvent::KeyPress, QEvent::KeyRelease}) {
    if (type == QEvent::KeyRelease && repeat) break;
    if (!to) break;
    QPointer<QWidget> still = to;
    QKeyEvent e(type, key, mods, quint32(code + 8), 0, nativeMods, text, repeat);
    e.setAccepted(type != QEvent::ShortcutOverride);
    QCoreApplication::sendEvent(to, &e);
    if (!still) to = win;
  }
  Spin();
}

// settings.ini as "Section/Key" -> value.
static std::map<std::string, std::string> Ini() {
  host.s.Save();
  std::map<std::string, std::string> out;
  std::string sec;
  QFile f(Qs(Settings::Path()));
  CHECK(f.open(QIODevice::ReadOnly));
  for (const QByteArray& raw : f.readAll().split('\n')) {
    const std::string l = raw.trimmed().toStdString();
    const size_t eq = l.find('=');
    if (l.size() > 2 && l.front() == '[' && l.back() == ']') sec = l.substr(1, l.size() - 2);
    else if (eq != std::string::npos) out[sec + "/" + l.substr(0, eq)] = l.substr(eq + 1);
  }
  return out;
}

static bool Control(QWidget* w) {
  return !w->objectName().isEmpty() && w->isVisibleTo(win) &&
         (dynamic_cast<QAbstractButton*>(w) || dynamic_cast<QSlider*>(w) || dynamic_cast<QComboBox*>(w) || dynamic_cast<Segments*>(w));
}

// Every control of every page: all of its values, one after the other. Notes which keys of settings.ini it changes, and whether the
// app was told.
static void AllControls() {
  std::map<std::string, std::set<std::string>> by;  // ini key -> controls
  host = FakeHost();
  host.s.alarmAt = 600;
  RefreshSettingsWindow();
  const std::map<std::string, std::string> all = Ini();
  CHECK(all.size() > 75);
  auto page = [&] {
    QStringList ids;
    for (QWidget* w : Page()->findChildren<QWidget*>())
      if (Control(w)) ids << w->objectName();
    for (const QString& id : ids) {
      if (id == "key" || id == "model" || id.startsWith("fx.") || id == "reset" || id == "savefile" || id == "loadfile") continue;  // where we are, not a setting
      std::vector<int> values = {0};
      QWidget* v = Get(id);
      CHECK(v && !v->accessibleName().isEmpty());
      if (!v) continue;
      if (auto* s = dynamic_cast<QSlider*>(v)) {
        values = {s->minimum(), s->maximum(), (s->minimum() + s->maximum()) / 2};
      } else if (auto* g = dynamic_cast<Segments*>(v)) {
        values.clear();
        for (int i = 0; i < g->Count(); ++i) values.push_back(i);
      } else if (auto* c = dynamic_cast<QComboBox*>(v)) {
        values.clear();
        for (int i = 0; i < c->count(); ++i)
          if (c->itemData(i).isValid() && c->itemData(i).toInt() != int(KeyAction::Custom)) values.push_back(c->itemData(i).toInt());
        CHECK(values.size() > 20);
      } else if (auto* b = dynamic_cast<Switch*>(v)) {
        values = {!b->isChecked(), b->isChecked()};
      }
      for (const int value : values) {
        const Settings kept = host.s;
        const auto before = Ini();
        host.changes = 0;
        QWidget* c = Get(id);
        Use(c, value);
        const auto after = Ini();
        for (const auto& e : after)
          if (before.at(e.first) != e.second) {
            by[e.first].insert(id.toStdString());
            CHECK(host.changes == 1);
          }
        // What was chosen is what the control shows afterwards, and what Sanitize leaves alone.
        const Settings raw = host.s;
        host.s.Sanitize();
        CHECK(Ini() == after);
        host.s = raw;
        QWidget* n = Get(id);
        if (auto* s = dynamic_cast<QSlider*>(n)) CHECK(s->value() == value);
        if (auto* m = dynamic_cast<QComboBox*>(n)) CHECK(m->currentData().toInt() == value);
        if (auto* g = dynamic_cast<Segments*>(n)) CHECK(g->Chosen() == value);
        if (auto* b = dynamic_cast<Switch*>(n)) CHECK(b->isChecked() == bool(value));
        if (auto* t = dynamic_cast<Choice*>(n)) CHECK(t->isChecked());
        if (id == "reseteffect" || id.startsWith("act.")) host.s = kept, RefreshSettingsWindow();
      }
    }
  };
  for (Model m : {SPOTLIGHT_2, SPOTLIGHT_1}) {
    Pane(PANE_BUTTONS);
    Use(Get("model"), m == SPOTLIGHT_1 ? 0 : 1);
    CHECK(host.s.model == m);
    by["Behaviour/SettingsRemote"].insert("model");
    for (int k = 0; k < (m == SPOTLIGHT_1 ? 2 : 3); ++k) {
      Use(Get("key"), k);
      page();
    }
  }
  Pane(PANE_EFFECTS);
  for (Effect e : EffectChoices(false)) {
    Use(Get(QString("fx.") + EffectKey(e)));
    page();
    if (HasRatio(host.s, e)) page();  // angular now: its slider has come
  }
  for (int p : {PANE_POINTER, PANE_TALK, PANE_GENERAL, PANE_HELP}) {
    const auto before = Ini();
    Pane(p);
    CHECK(host.s.pane == p);
    if (Ini() != before) by["Behaviour/SettingsTab"].insert("tabs");
    page();
  }
  // The keys of settings.ini that no control changes, and why.
  std::set<std::string> left;
  for (const auto& e : all)
    if (!by.count(e.first)) left.insert(e.first);
  std::set<std::string> known = {
      "Buttons/HardPressCid", "Buttons/LightPressFromMotion",                           // not on Windows either
      "Behaviour/Welcomed", "Talk/ClockX", "Talk/ClockY",                               // the first start; dragging the clock
      "Spotlight1/HardPress", "Spotlight1/Action", "Spotlight1/ActionDouble"};          // it has no such buttons
  for (const auto& e : all)  // the own keys: only a key press sets them, see OwnKey
    if (e.first.size() > 3 && e.first.substr(e.first.size() - 3) == "Key") known.insert(e.first);
  CHECK(left == known);
  for (const auto& l : left)
    if (!known.count(l)) printf("  no control changes %s\n", l.c_str());
  for (const auto& k : known)
    if (!left.count(k)) printf("  not expected to change: %s\n", k.c_str());
  printf("%d keys in settings.ini, %d changed by controls, %d known to be left out\n", int(all.size()), int(by.size()), int(left.size()));
}

// Every option of src/options.h is on its page, with its words, limits and choices. Windows and the Mac build theirs from the same.
static void AllOptions() {
  host = FakeHost();
  RefreshSettingsWindow();
  int n = 0;
  const auto slider = [&](const SliderOption& o, bool scaled = false) {
    ++n;
    QSlider* found = nullptr;
    for (QSlider* s : Page()->findChildren<QSlider*>())
      if (s->accessibleName() == Qs(o.label)) found = s;
    CHECK(found && Has(o.label) && found->minimum() == o.min && found->maximum() == o.max);
    CHECK(found && found->singleStep() == (o.step ? o.step : std::max(1, (o.max - o.min) / 40)));
    if (found && !scaled) CHECK(found->value() == host.s.*o.field && Has(o.text(host.s.*o.field).c_str()));
  };
  const auto toggle = [&](const ToggleOption& o) {
    ++n;
    QCheckBox* found = nullptr;  // newer Qt does not look for a class without Q_OBJECT
    for (QCheckBox* s : Page()->findChildren<QCheckBox*>())
      if (s->accessibleName() == Qs(o.label)) found = s;
    CHECK(found && Has(o.label) && Has(o.sub) && found->isChecked() == host.s.*o.field);
  };
  const auto names = [&](const char* id, const std::vector<std::wstring>& want) {
    ++n;
    auto* g = dynamic_cast<Segments*>(Get(id));
    CHECK(g && g->Count() == int(want.size()));
    for (int i = 0; g && i < g->Count(); ++i) CHECK(g->At(i)->text() == Qs(want[size_t(i)]) && g->At(i)->accessibleName().contains(Qs(want[size_t(i)])));
  };
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 0);
  names("pressure", PressureNames());
  Use(Get("model"), 1);
  for (int m : {0, 1}) {
    Use(Get("model"), m);
    const Model model = m ? SPOTLIGHT_2 : SPOTLIGHT_1;
    for (int g = 0; g < (m ? int(G_COUNT) : int(G_ACTION)); ++g) {
      Use(Get("key"), g <= G_TAP2 ? 0 : g < G_ACTION ? 1 : 2);
      auto* c = dynamic_cast<QComboBox*>(Get("act." + QString::number(g)));
      CHECK(c);
      if (!c) continue;
      const auto want = ActionChoices(Gesture(g), host.s.keys[model].act[g]);
      size_t at = 0;
      for (int i = 0; i < c->count(); ++i) {
        if (!c->itemData(i).isValid()) continue;  // a line
        CHECK(at < want.size() && c->itemData(i).toInt() == int(want[at]) && c->itemText(i) == Qs(ActionLabel(Gesture(g), want[at])));
        ++at;
      }
      CHECK(at == want.size());
      ++n;
    }
    Use(Get("key"), 0);
    for (const char* id : {"light.", "second."})
      for (Effect e : EffectChoices(true)) CHECK(bool(Get(QString(id) + EffectKey(e))) == (m == 1 || id[0] == 'l'));
  }
  Pane(PANE_EFFECTS);
  for (Effect e : EffectChoices(false)) {
    Use(Get(QString("fx.") + EffectKey(e)));
    for (const SliderOption& o : EffectSliders(e)) slider(o);
    for (const ToggleOption& o : EffectToggles(e)) toggle(o);
    for (uint32_t c : EffectColors(e).colors) CHECK(Get(QString::asprintf("color.%06X", c)) && ++n);
    CHECK(Has(EffectNote(host.s, e)) && Has(EffectUse(host.s, e, -1).c_str()) && Get("try") && Get("reseteffect"));
  }
  Use(Get("fx.magnifier"));
  CHECK(Has(Tr(L"Live picture", L"Livebild")));
  host.live = true;  // GNOME and X11: nothing to choose
  Use(Get("fx.laser"));
  Use(Get("fx.magnifier"));
  CHECK(!Has(Tr(L"Live picture", L"Livebild")));
  host.live = false;
  Pane(PANE_POINTER);
  slider(SpeedSlider());
  names("steady", SteadyNames());
  CHECK(Has(SteadyName()) && Has(SteadySub()) && Get("steady")->y() + Get("steady")->parentWidget()->y() < Get("movement.0")->parentWidget()->y());
  for (const ToggleOption& o : MovementToggles()) toggle(o);
  for (const ToggleOption& o : RunningToggles()) toggle(o);
  Pane(PANE_TALK);
  toggle(TimerToggle());
  for (const SliderOption& o : TimerSliders()) slider(o);
  names("ownScreen", OwnScreenNames());
  CHECK(Get("timer") && Get("breath"));
  Pane(PANE_GENERAL);
  names("haptics", VibrateNames());
  slider(StrengthSlider());
  names("step", StepNames());
  slider({Tr(L"Alarm at a time of day", L"Alarm zu einer Uhrzeit"), 0, kAlarmSteps, nullptr, AlarmText, Effect::None, 1}, true);
  toggle(BatteryToggle());
  toggle(PauseToggle());
  CHECK(Get("autostart") && Get("reset") && !Get("quit"));
  for (int m : {0, 1}) {
    host.there[0] = m, host.there[1] = !m;
    Pane(PANE_HELP);
    RefreshSettingsWindow();
    for (const auto& l : ButtonList(host.s.keys[m ? SPOTLIGHT_2 : SPOTLIGHT_1], !m, LinuxActionText)) CHECK(Has(l.first.c_str()) && Has(l.second.c_str()));
    CHECK(Has(L"Esc auf der Tastatur"));
    host.esc = false;
    RefreshSettingsWindow();
    Pane(PANE_GENERAL), Pane(PANE_HELP);
    CHECK(!Has(L"Esc auf der Tastatur") && Has(L"Highlight"));
    host.esc = true;
    Pane(PANE_GENERAL), Pane(PANE_HELP);
    CHECK(Has(L"Feierabend Software (naturian)") && Has(L"github.com/naturian/freelight") && Has(L"Limelight von raganapa, ") &&
          Has(L"https://github.com/raganapa/limelight"));
  }
  Spin();
  printf("%d options are there\n", n);
}

static QPushButton* Answer(const QString& text) {
  for (QMessageBox* b : win->findChildren<QMessageBox*>())
    for (QPushButton* p : b->findChildren<QPushButton*>())
      if (p->text() == text) return p;
  return nullptr;
}

static void Buttons() {
  host = FakeHost();
  Pane(PANE_TALK);
  Use(Get("timer"));
  CHECK(host.timer && Has(L"Noch 12:34") && dynamic_cast<QPushButton*>(Get("timer"))->text() == "Stoppen");
  Use(Get("breath"));
  CHECK(host.breath > 0 && Has(L"Einatmen"));
  host.breath = 14000;
  RepaintSettingsWindow();
  CHECK(Has(L"Ausatmen"));
  Use(Get("breath"));
  CHECK(host.breath < 0 && Has(L"Vor dem Vortrag zur Ruhe kommen"));
  Pane(PANE_EFFECTS);
  Use(Get("fx.laser"));
  Use(Get("try"));
  CHECK(host.tried == Effect::Laser);
  Pane(PANE_GENERAL);
  Use(Get("autostart"), 1);
  CHECK(host.start && dynamic_cast<Switch*>(Get("autostart"))->isChecked());
  // A click beside the switch counts, too: on the text of its row.
  const bool was = host.s.batteryAlarm;
  QWidget* row = Get("battery")->parentWidget();
  Click(row, {20, row->height() / 2});
  CHECK(host.s.batteryAlarm == !was);
  Click(Get("battery"), {5, 5});
  CHECK(host.s.batteryAlarm == was);
  Pane(PANE_HELP);
  CHECK(!Get("log"));
  // The factory reset asks first, Return does not do it, Esc cancels.
  Pane(PANE_GENERAL);
  Use(Get("reset"));
  CHECK(host.resets == 0 && Answer("Zurücksetzen") && Answer("Abbrechen") && Answer("Abbrechen")->isDefault() && !Answer("Zurücksetzen")->autoDefault());
  Use(Answer("Abbrechen"));
  CHECK(host.resets == 0 && !Answer("Abbrechen"));
  Use(Get("reset"));
  QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, {});
  QCoreApplication::sendEvent(Answer("Abbrechen")->window(), &esc);
  Spin();
  CHECK(host.resets == 0 && !Answer("Abbrechen") && SettingsWindowOpen());
  Use(Get("reset"));
  Use(Answer("Zurücksetzen"));
  CHECK(host.resets == 1 && !Answer("Abbrechen"));
  // The window may go while it is open.
  Use(Get("reset"));
  CloseSettingsWindow();
  Spin();
  CHECK(!win && host.resets == 1);
  Open();
}

static QFileDialog* Chooser() { return win->findChild<QFileDialog*>(); }
static void Choose(const QString& file) {
  QFileDialog* d = Chooser();
  CHECK(d);
  if (!d) return;
  auto* name = d->findChild<QLineEdit*>("fileNameEdit");  // selectFile would leave it alone while it has the keyboard
  CHECK(name);
  if (!name) return;
  name->setText(file);
  QMetaObject::invokeMethod(d, "accept");
  Spin();
}

// To another computer and back.
static void SettingsFile() {
  QTemporaryDir dir;
  host = FakeHost();
  Pane(PANE_GENERAL);
  const QString file = dir.filePath(Qs(L"Für Köln.ini"));
  host.s.spotRadius = 333;
  Use(Get("savefile"));
  CHECK(Chooser() && Chooser()->acceptMode() == QFileDialog::AcceptSave && Chooser()->selectedFiles().value(0).endsWith("/Freelight-Einstellungen.ini"));
  Choose(file);
  CHECK(QFile::exists(file) && !Chooser() && win->findChildren<QMessageBox*>().isEmpty());
  host.s = Settings();
  host.s.paused = true;
  host.s.pane = PANE_GENERAL;
  Use(Get("loadfile"));
  Chooser()->close();  // cancelled
  Spin();
  CHECK(host.replaced == 0 && !Chooser());
  Use(Get("loadfile"));
  Choose(file);
  CHECK(host.replaced == 1 && host.s.spotRadius == 333 && host.s.paused && host.s.pane == PANE_GENERAL && Answer("OK"));
  Use(Answer("OK"));
  CHECK(!Answer("OK"));
  QFile other(dir.filePath("other.ini"));
  CHECK(other.open(QIODevice::WriteOnly) && other.write("[Something]\nElse=1\n") > 0);
  other.close();
  Use(Get("loadfile"));
  Choose(other.fileName());
  CHECK(host.replaced == 1 && Answer("OK"));
  Use(Answer("OK"));
  // The window may go while the dialog is open.
  Use(Get("loadfile"));
  CloseSettingsWindow();
  Spin();
  CHECK(!win);
  host = FakeHost();
  Open();
}

static void Rows() {
  host = FakeHost();
  host.there[1] = false;  // only the Spotlight 2
  Pane(PANE_GENERAL);
  CHECK(!Get("strength") && Get("step"));
  Pane(PANE_BUTTONS);
  Use(Get("key"), 0);
  CHECK(!Get("model") && Get("light.spotlight") && Get("second.laser") && Get("pressure"));
  CHECK(dynamic_cast<Segments*>(Get("key"))->Count() == 3);
  host.pressure = false;
  RefreshSettingsWindow();
  CHECK(!Get("pressure"));
  Use(Get("key"), 2);
  CHECK(Get("act.8") && Get("act.9") && Has(L"Echter Laser"));
  host.there[0] = false, host.there[1] = true;  // it goes, a Spotlight 1 comes
  RefreshSettingsWindow();
  CHECK(!Get("model") && !Get("second.laser") && !Get("pressure") && dynamic_cast<Segments*>(Get("key"))->Count() == 2);
  CHECK(dynamic_cast<Tile*>(Get("light.spotlight"))->isChecked() && Has(L"Wechselt, was Halten zeigt"));
  Pane(PANE_GENERAL);
  CHECK(Get("strength") && !Get("step") && !Has(L"Nur Spotlight 1"));
  Pane(PANE_POINTER);
  CHECK(!Get("speed"));  // no way to set it
  host.there[1] = false;  // none
  RefreshSettingsWindow();
  CHECK(Get("speed") && !Get("speed")->isEnabled());
  Pane(PANE_BUTTONS);
  CHECK(Get("model") && !Get("act.0")->isEnabled() && Get("light.draw")->isEnabled());
  host.there[0] = host.there[1] = true;  // both: a list to choose from
  RefreshSettingsWindow();
  auto* list = dynamic_cast<QComboBox*>(Get("model"));
  CHECK(list && list->count() == 2 && list->itemText(0) == "Spotlight 1" && list->itemText(1) == "Spotlight 2");
  for (const int i : {1, 0, 1}) {
    Use(Get("model"), i);
    list = dynamic_cast<QComboBox*>(Get("model"));
    CHECK(list && list->currentIndex() == i && host.s.model == (i ? SPOTLIGHT_2 : SPOTLIGHT_1) && !Get("second.laser") == !i);
  }
  QPointer<QWidget> still = list;  // one goes while the list is open: the list stays until it is closed
  list->showPopup();
  host.there[1] = false;
  RefreshSettingsWindow();
  CHECK(still && Get("model") == still);
  list->hidePopup();
  Spin();
  CHECK(!Get("model") && host.s.model == SPOTLIGHT_2);
}

// What the desktop cannot do, and what to do about it.
static void Notes() {
  host = FakeHost();
  int on = 0;
  host.notes = {{Note::General, L"Etwas fehlt.", true, L"sudo one\nsudo two\n"}, notes::ExtensionOff(), notes::NoWindows(),
                notes::TimerByHand(), notes::PagingUnseen(), notes::LensNeedsPackage()};
  host.notes[1].press = [&on] { ++on; };
  host.lens = false;
  RefreshSettingsWindow();
  // Everywhere what can be done about it, the rest on its page.
  for (int p = 0; p < PANE_COUNT; ++p) {
    Pane(p);
    CHECK(Has(L"Etwas geht noch nicht") && Has(L"Etwas fehlt.") && Get("copy.0") && Get("note.1") && Has(L"sudo two"));
    CHECK(Has(notes::NoWindows().text.c_str()) == (p == PANE_GENERAL));
    CHECK(Has(notes::TimerByHand().text.c_str()) == (p == PANE_TALK) && !Has(L"Sobald eine Präsentation läuft"));
  }
  Use(Get("copy.0"));
  CHECK(QGuiApplication::clipboard()->text() == "sudo one\nsudo two\n" && dynamic_cast<QPushButton*>(Get("copy.0"))->text() == "Kopiert");
  Use(Get("note.1"));
  CHECK(on == 1);
  Pane(PANE_TALK);
  host.s.timerOn = true;
  RefreshSettingsWindow();
  CHECK(!Get("timerOn")->isEnabled() && Get("timer")->isEnabled() && !Has(L"Wartet auf das erste"));
  Pane(PANE_EFFECTS);
  Use(Get("fx.draw"));
  CHECK(Has(notes::PagingUnseen().text.c_str()) && !Has(notes::LensNeedsPackage().text.c_str()) && Get("try")->isEnabled());
  Use(Get("fx.magnifier"));
  CHECK(!Has(notes::PagingUnseen().text.c_str()) && Has(notes::LensNeedsPackage().text.c_str()) && !Get("try")->isEnabled() &&
        Has(L"Dieser Effekt lässt sich hier nicht zeigen"));
  host.notes = {notes::NoDrawing()};
  Pane(PANE_GENERAL);
  CHECK(Has(L"Auf diesem Desktop") && !Has(L"Etwas geht noch nicht") && Has(notes::NoDrawing().text.c_str()));
  host.notes.clear();
  host.tray = false;
  RefreshSettingsWindow();
  CHECK(!Has(L"Auf diesem Desktop") && Get("quit"));
  Use(Get("quit"));
  CHECK(host.quits == 1);
}

// What is said where the pointer rests: of the widget there, or of what it stands in.
static QString TipAt(const char* id) {
  QWidget* w = Get(id);
  while (w && w->toolTip().isEmpty()) w = w->parentWidget();
  return w ? w->toolTip() : QString();
}
static void Tooltips() {
  const bool german = g_german;
  for (int l = 0; l < 2; ++l) {
    g_german = l;
    std::vector<std::wstring> all = {VibrateTip(), ModelTip(), RemoteTip(), TryTip(), TryTip(false), ResetEffectTip(), TimerTip(false), FileSaveTip(),
                                     FileLoadTip(), FactoryTip(), TipOf(&Settings::spotRatio), TipOf(&Settings::lensRatio), TipOf(&Settings::pointerSpeed),
                                     TipOf(&Settings::steady), TipOf(&Settings::remind1), TipOf(&Settings::remind2), TipOf(&Settings::pressure),
                                     TipOf(&Settings::clearInkOnSlide)};
    for (Effect e : EffectChoices(false)) all.push_back(TipOf(e));
    for (Effect e : EffectChoices(false))
      for (uint32_t c : EffectColors(e).colors) all.push_back(ColorName(c));
    for (const std::wstring& t : all) CHECK(!t.empty() && t.size() <= 75 && t.back() != L'.');
  }
  g_german = german;
  Pane(PANE_BUTTONS);
  CHECK(TipAt("light.spotlight").isEmpty() && TipAt("second.none").isEmpty());  // their demos say it
  CHECK(TipAt("pressure") == Qs(TipOf(&Settings::pressure)) && TipAt("remote") == Qs(RemoteTip()) && TipAt("act.0").isEmpty());
  Pane(PANE_EFFECTS);
  Use(Get("fx.laser"));
  CHECK(TipAt("fx.laser") == Qs(TipOf(Effect::Laser)));
  CHECK(TipAt("color.FF2E2E") == Qs(ColorName(0xFF2E2E)) && TipAt("reseteffect") == Qs(ResetEffectTip()) && TipAt("slider.0").isEmpty());
  Use(Get("fx.draw"));
  CHECK(TipAt("toggle") == Qs(TipOf(&Settings::clearInkOnSlide)));
  Pane(PANE_POINTER);
  CHECK(TipAt("speed") == Qs(TipOf(&Settings::pointerSpeed)) && TipAt("steady") == Qs(TipOf(&Settings::steady)) && TipAt("movement.0").isEmpty());
  Pane(PANE_TALK);
  CHECK(TipAt("timer.0").isEmpty() && TipAt("timer.1") == Qs(TipOf(&Settings::remind1)) && TipAt("timer") == Qs(TimerTip(false)));
  Use(Get("timer"));
  CHECK(TipAt("timer").isEmpty());
  Use(Get("timer"));
  Pane(PANE_GENERAL);
  CHECK(TipAt("haptics") == Qs(VibrateTip()) && TipAt("savefile") == Qs(FileSaveTip()) && TipAt("loadfile") == Qs(FileLoadTip()) &&
        TipAt("reset") == Qs(FactoryTip()));
}

static void Dragging() {
  host = FakeHost();
  host.there[1] = false;
  Pane(PANE_EFFECTS);
  Use(Get("fx.laser"));
  CHECK(!Get("form"));
  Use(Get("fx.magnifier"));
  CHECK(!Get("ratio"));
  Use(Get("form"), 1);
  Spin();
  CHECK(host.s.lensForm == int(Form::Angular) && Get("ratio") && Has(L"2:1") && host.s.spotForm == int(Form::Round));
  Use(Get("reseteffect"));
  Spin();
  CHECK(host.s.lensForm == int(Form::Round) && !Get("ratio"));
  Use(Get("fx.spotlight"));
  QPointer<QWidget> s = Get("slider.0");
  const int y = s->height() / 2;
  Mouse(s, {s->width() / 2, y}, QEvent::MouseButtonPress, Qt::LeftButton);
  CHECK(host.shown == Effect::Spotlight && std::abs(host.s.spotRadius - 290) < 12);  // it goes where it was clicked
  host.notes = {{Note::General, L"Etwas fehlt.", true}};  // something else changes meanwhile: the slider must stay
  Mouse(s, {s->width() - 1, y}, QEvent::MouseMove, Qt::LeftButton);
  CHECK(host.s.spotRadius == 500 && Get("slider.0") == s && Has(L"500 px") && !Has(L"Etwas fehlt."));
  Spin(300);
  CHECK(host.shown == Effect::Spotlight);  // still held
  Mouse(s, {0, y}, QEvent::MouseMove, Qt::LeftButton);
  Mouse(s, {0, y}, QEvent::MouseButtonRelease, {});
  CHECK(host.shown == Effect::None && host.s.spotRadius == 80);
  Spin();
  CHECK(Has(L"Etwas fehlt.") && Get("slider.0") != s);
  // Should the end of the drag get lost, the preview ends by itself: no button of the mouse is down.
  emit static_cast<QSlider*>(Get("slider.0"))->sliderPressed();
  CHECK(host.shown == Effect::Spotlight);
  Spin(300);
  CHECK(host.shown == Effect::None);
  emit static_cast<QSlider*>(Get("slider.0"))->sliderReleased();
  // The window closes in the middle of it.
  Mouse(Get("slider.0"), {40, y}, QEvent::MouseButtonPress, Qt::LeftButton);
  CHECK(host.shown == Effect::Spotlight);
  CloseSettingsWindow();
  CHECK(host.shown == Effect::None && !SettingsWindowOpen());
  Spin();
  Open();
  Mouse(win, {1, 1}, QEvent::MouseButtonRelease, {});
  // The arrow keys move it in the steps of the Windows app, and a screen reader hears the value as it is written there.
  host.s.spotRadius = 333;
  host.notes.clear();
  RefreshSettingsWindow();
  Get("slider.0")->setFocus();
  Type(Qt::Key_Right, KEY_RIGHT);
  CHECK(host.s.spotRadius == 343 && Get("slider.0")->accessibleDescription() == "343 px");
  Type(Qt::Key_Left, KEY_LEFT);
  CHECK(host.s.spotRadius == 333);
  QWheelEvent wheel({5, 5}, {5, 5}, {}, {0, 120}, {}, {}, Qt::NoScrollPhase, false);
  QCoreApplication::sendEvent(Get("slider.0"), &wheel);
  CHECK(host.s.spotRadius == 333);  // the wheel moves the page
}

static void OpenList() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 1);
  auto* c = static_cast<Menu*>(Get("act.2"));
  c->showPopup();
  Spin();
  host.notes = {{Note::General, L"Etwas fehlt.", true}};  // meanwhile the page would look different
  RefreshSettingsWindow();
  CHECK(Get("act.2") == c && !Has(L"Etwas fehlt."));
  c->hidePopup();
  Spin();
  CHECK(Has(L"Etwas fehlt.") && Get("act.2") != c);
  Use(Get("act.2"), int(KeyAction::Mute));
  CHECK(host.s.keys[SPOTLIGHT_2].act[G_BACK] == KeyAction::Mute && static_cast<QComboBox*>(Get("act.2"))->currentText() == "Ton aus/an");
}

static RemoteView* Remote() { return static_cast<RemoteView*>(Get("remote")); }
static void Move(QWidget* w, QPoint at = {4, 4}) { Mouse(w, at, QEvent::MouseMove, {}); }
static void Away() {  // the mouse is where nothing has a demo
  Move(Get("status"));
}
static void Press(Model m, int press, KeyAction a = KeyAction::Default, Effect e = Effect::None) {
  demo::What w;
  w.model = m;
  w.press = press;
  w.action = a;
  w.effect = e;
  SettingsWindowPressed(w);
}
static bool Shows(int press, KeyAction a = KeyAction::Default, Effect e = Effect::None, uint16_t chord = 0) {
  const demo::What& w = Remote()->Shown();
  const bool good = w.model == host.s.model && w.press == press && w.action == a && w.effect == e && w.chord == chord;
  if (!good) printf("  it shows press %d, action %d, effect %d, key %X\n", w.press, int(w.action), int(w.effect), w.chord);
  return good;
}
static bool ShowsNothing() { return !Remote()->Shown(); }

static QPoint PartOf(RemoteView* r, int part) {
  std::vector<QPoint> on;
  for (int y = 0; y < r->height(); ++y)
    for (int x = 0; x < r->width(); ++x)
      if (r->PartAt(QPointF(x, y)) == part) on.push_back({x, y});
  return on[on.size() / 2];
}

// What the mouse or the keyboard is on: how it is pressed, and what that does.
static void Demos() {
  host = FakeHost();
  host.s.keys[0].act[G_NEXT] = KeyAction::Mute;
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 0);
  Away();
  Spin(400);
  CHECK(ShowsNothing());
  Move(Get("second.draw"));
  Spin(20);
  CHECK(ShowsNothing());  // not at once
  Spin(200);
  CHECK(Shows(demo::kHard, KeyAction::Default, Effect::Draw) && Remote()->accessibleDescription().contains("Highlight fest drücken"));
  Move(Get("second.draw")->parentWidget()->parentWidget(), {2, 2});  // beside the tiles: what is set now
  Spin(200);
  CHECK(Shows(demo::kHard, KeyAction::Default, host.s.keys[0].second));
  Click(Get("light.magnifier"), {4, 4});  // chosen: it goes on, also if the page is another one now
  Spin(200);
  CHECK(host.s.keys[0].light == Effect::Magnifier && Shows(demo::kLight, KeyAction::Default, Effect::Magnifier));
  Move(Get("pressure"));
  Spin(200);
  CHECK(Shows(demo::kHard, KeyAction::Default, host.s.keys[0].second));
  Move(Get("act.0")->parentWidget()->parentWidget());  // the whole row
  Spin(200);
  CHECK(Shows(G_TAP) && Get("act.0")->accessibleDescription() == "Klickt, wo der Mauszeiger steht.");
  // The real button comes first, and says what it is.
  host.now = BTN_HARD;
  RepaintSettingsWindow();
  CHECK(ShowsNothing() && Remote()->accessibleName().contains("Fester Druck"));
  host.now = 0;
  RepaintSettingsWindow();
  Spin(200);
  CHECK(Shows(G_TAP));
  // The buttons of the drawing, each for itself.
  RemoteView* r = Remote();
  const std::pair<int, demo::What> parts[] = {{0, {SPOTLIGHT_2, demo::kLight, KeyAction::Default, Effect::Magnifier}},
                                              {1, {SPOTLIGHT_2, G_BACK}}, {2, {SPOTLIGHT_2, G_NEXT, KeyAction::Mute}}, {3, {SPOTLIGHT_2, G_ACTION}}};
  for (const auto& part : parts) {
    Move(r, PartOf(r, part.first));
    Spin(200);
    CHECK(r->Shown() == part.second);
  }
  Move(r, {3, 3});
  Spin(150);
  CHECK(!ShowsNothing());  // it may only be on its way to the next one
  Spin(250);
  CHECK(ShowsNothing());
  // It moves, and without animations it does not, and is there at once.
  Move(Get("act.1"));
  Spin(700);
  const QImage one = Remote()->grab().toImage();
  Spin(100);
  const QImage two = Remote()->grab().toImage();
  Spin(300);
  CHECK(one != two || two != Remote()->grab().toImage());
  // Three times, then it rests.
  host.s.keys[0].act[G_TAP] = KeyAction::Nothing;
  RefreshSettingsWindow();
  Move(Get("act.0"));
  Spin(200);
  CHECK(Shows(G_TAP, KeyAction::Nothing));
  const demo::What w = Remote()->Shown();
  Spin(int(3 * demo::Length(w, host.s)));
  const QImage rests = Remote()->grab().toImage();
  Spin(200);
  CHECK(rests == Remote()->grab().toImage());
  Remote()->Show(w, demo::Still(w, host.s));
  CHECK(rests == Remote()->grab().toImage());
  host.s.keys[0].act[G_TAP] = KeyAction::Default;
  RefreshSettingsWindow();
  Away();
  Spin(400);
  host.moving = false;
  Move(Get("act.0"));
  Spin(40);
  CHECK(Shows(G_TAP));
  const QImage still = Remote()->grab().toImage();
  Spin(300);
  CHECK(still == Remote()->grab().toImage());
  Away();
  Spin(40);
  CHECK(ShowsNothing());
  host.moving = true;
  // The keyboard: it leads until the mouse moves again.
  Use(Get("key"), 2);
  Move(Get("act.9"));
  Get("act.9")->setFocus();
  Spin(200);
  CHECK(Shows(G_ACTION2, host.s.keys[0].act[G_ACTION2]));
  Type(Qt::Key_Backtab, KEY_TAB, Qt::ShiftModifier);
  Spin(200);
  CHECK(win->focusWidget() == Get("act.8") && Shows(G_ACTION));
  Move(Get("act.9"), {6, 6});
  Spin(200);
  CHECK(Shows(G_ACTION2, host.s.keys[0].act[G_ACTION2]));
  for (QLabel* l : Page()->findChildren<QLabel*>())
    if (l->text() == "Echter Laser") Move(l);
  Spin(200);
  CHECK(Shows(demo::kLaserHold));
  // Another page, and back: nothing is left of it.
  Pane(PANE_EFFECTS);
  Move(Get("fx.laser"));
  Spin(200);
  Away();
  Pane(PANE_BUTTONS);
  Spin(200);
  CHECK(ShowsNothing());
  // A Spotlight 1 has its own.
  Use(Get("model"), 0);
  Use(Get("key"), 0);
  Move(Get("light.laser"));
  Spin(200);
  CHECK(host.s.model == SPOTLIGHT_1 && Shows(demo::kLight, KeyAction::Default, Effect::Laser));
  Away();
  Spin(400);
  CHECK(ShowsNothing());
}

// The page changes under a mouse that rests, and the mouse and the keyboard take turns.
static void DemosAtRest() {
  host = FakeHost();
  KeyPrefs& k = host.s.keys[SPOTLIGHT_2];
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 0);
  Away();
  Spin(400);
  // A click on the drawing brings another page.
  const QPointer<RemoteView> before = Remote();
  Click(before, PartOf(before, 1));
  Spin(600);
  CHECK(!before && static_cast<Segments*>(Get("key"))->Chosen() == 1 && Shows(G_BACK));
  Use(Get("key"), 0);
  for (const bool moving : {true, false}) {
    host.moving = moving;
    Move(Get("light.laser"));
    Spin(200);
    const QPointer<QWidget> page = Page();
    host.pressure = !host.pressure;  // the remote has told what it can do
    RefreshSettingsWindow();
    CHECK(Shows(demo::kLight, KeyAction::Default, Effect::Laser));
    Spin(600);
    CHECK(!page && Shows(demo::kLight, KeyAction::Default, Effect::Laser));
    Away();
    Spin(400);
  }
  host.moving = true;
  // The wheel moves the page along under it.
  const QSize size = win->size();
  win->resize(size.width(), 330);
  Spin(50);
  Move(Get("light.laser"));
  Spin(200);
  CHECK(Shows(demo::kLight, KeyAction::Default, Effect::Laser));
  const QPoint at = Get("light.laser")->mapTo(win, QPoint(4, 4));
  for (int i = 0; i < 20 && !Get("second.laser")->rect().contains(Get("second.laser")->mapFrom(win, at)); ++i) {
    QWidget* on = win->findChild<QScrollArea*>()->viewport();
    QWheelEvent e(on->mapFrom(win, at), win->mapToGlobal(at), {}, {0, -40}, Qt::NoButton, {}, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(on, &e);
  }
  Spin(400);
  CHECK(Shows(demo::kHard, KeyAction::Default, Effect::Laser));
  QEvent gone(QEvent::Leave);
  QCoreApplication::sendEvent(win->windowHandle(), &gone);
  Spin(400);
  CHECK(ShowsNothing());
  win->resize(size);
  Spin(50);
  // The keyboard was used once. A click ends that, and the ring goes with it.
  Get("light.laser")->setFocus();
  Type(Qt::Key_Tab, KEY_TAB, {}, "\t");
  Spin(200);
  CHECK(win->testAttribute(Qt::WA_KeyboardFocusChange) && !ShowsNothing());
  Click(Get("light.laser"), {4, 4});
  Spin(200);
  CHECK(k.light == Effect::Laser && win->focusWidget() == Get("light.laser") && Shows(demo::kLight, KeyAction::Default, Effect::Laser));
  Away();
  Spin(500);
  CHECK(ShowsNothing() && !win->testAttribute(Qt::WA_KeyboardFocusChange));
  // The real laser cannot be set, but has a demo, so the keyboard gets there as well.
  Use(Get("key"), 2);
  Get("act.9")->setFocus();
  Type(Qt::Key_Tab, KEY_TAB, {}, "\t");
  Spin(200);
  QWidget* laser = Get("laser");
  CHECK(laser && win->focusWidget() == laser && Shows(demo::kLaserHold));
  if (!laser) return;
  CHECK(laser->accessibleName() == "Halten: Echter Laser" && !laser->accessibleDescription().isEmpty());
  QWidget* row = laser->parentWidget()->parentWidget();
  const QImage ring = row->grab().toImage();
  Move(Get("act.8"));  // the mouse moves: it leads, but the ring stays for the next key
  Spin(200);
  CHECK(Shows(G_ACTION) && row->grab().toImage() == ring);
  Away();
  Spin(500);
  CHECK(Shows(demo::kLaserHold));
  Click(Get("status"), {4, 4});
  Spin(500);
  CHECK(ShowsNothing() && row->grab().toImage() != ring);
}

static void OpenListDemos() {
  host = FakeHost();
  KeyPrefs& k = host.s.keys[SPOTLIGHT_2];
  k.act[G_NEXT] = KeyAction::Custom;
  k.chord[G_NEXT] = CHORD_CTRL | VK_OEM_PLUS;
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 1);
  Away();
  auto* c = static_cast<Menu*>(Get("act.5"));
  CHECK(Get("act.5")->accessibleDescription() == "Drückt Strg + +.");  // as it is called in the list
  const QSize closed = c->size();
  c->showPopup();
  Spin(200);
  CHECK(Shows(G_NEXT, KeyAction::Custom, Effect::None, CHORD_CTRL | VK_OEM_PLUS));
  // Every entry has a picture, no two the same; and the chosen one is marked.
  std::vector<QImage> all;
  for (int i = 0; i < c->count(); ++i) {
    if (!c->itemData(i).isValid()) continue;
    const QImage now = c->itemIcon(i).pixmap(c->iconSize()).toImage();
    CHECK(!now.isNull() && std::find(all.begin(), all.end(), now) == all.end());
    all.push_back(now);
  }
  CHECK(all.size() > 24);
  // Over the entries, with the mouse and with the keyboard.
  const auto over = [&](KeyAction a) {
    const QModelIndex i = c->model()->index(c->findData(int(a)), 0);
    c->view()->scrollTo(i);
    Move(c->view()->viewport(), {20, c->view()->visualRect(i).center().y()});
    Spin(200);
  };
  QWidget* picture = nullptr;  // the one beside the list
  for (QWidget* w : c->parentWidget()->findChildren<QWidget*>())
    if (dynamic_cast<PictureView*>(w)) picture = w;
  const QImage before = picture->grab().toImage();
  over(KeyAction::BlackScreen);
  CHECK(Shows(G_NEXT, KeyAction::BlackScreen));
  const QImage black = picture->grab().toImage();
  RefreshSettingsWindow();  // the status of the remote is looked at every few seconds
  CHECK(black != before && picture->grab().toImage() == black && Shows(G_NEXT, KeyAction::BlackScreen));
  over(KeyAction::Mute);
  CHECK(Shows(G_NEXT, KeyAction::Mute));
  over(KeyAction::Custom);
  CHECK(Shows(G_NEXT, KeyAction::Custom));  // another key
  c->view()->setCurrentIndex(c->model()->index(c->findData(int(KeyAction::FirstSlide)), 0));
  Spin(200);
  CHECK(Shows(G_NEXT, KeyAction::FirstSlide));
  Press(SPOTLIGHT_2, G_BACK);  // a real press meanwhile
  CHECK(Shows(G_BACK));
  c->hidePopup();
  Spin();
  CHECK(picture->grab().toImage() == before);
  CHECK(k.act[G_NEXT] == KeyAction::Custom && c->size() == closed && c->itemIcon(0).isNull() && !dynamic_cast<QComboBox*>(Get("act.5"))->view()->isVisible());
  Pane(PANE_TALK);
  Pane(PANE_BUTTONS);
  Away();
  // Chosen, and the page is built again.
  Use(Get("key"), 1);
  static_cast<Menu*>(Get("act.5"))->showPopup();
  Spin(150);
  Use(Get("act.5"), int(KeyAction::Mute));
  static_cast<Menu*>(Get("act.5"))->hidePopup();
  Spin(400);
  CHECK(k.act[G_NEXT] == KeyAction::Mute && ShowsNothing() && Get("act.5")->accessibleDescription() == "Ton aus. Nochmal drücken: Ton an.");
}

// A real press shows what is set for it, for three seconds.
static void RealPress() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 0);
  Away();
  Spin(400);
  Press(SPOTLIGHT_1, G_NEXT);  // the other remote
  CHECK(ShowsNothing());
  // On another page: nothing there, and nothing that turns up when this one is opened.
  Pane(PANE_TALK);
  Press(SPOTLIGHT_2, G_TAP);
  Pane(PANE_BUTTONS);
  Away();
  CHECK(ShowsNothing());
  Press(SPOTLIGHT_2, G_TAP);
  CHECK(Shows(G_TAP));
  Pane(PANE_TALK);
  Pane(PANE_BUTTONS);
  Away();
  CHECK(ShowsNothing());
  Press(SPOTLIGHT_2, G_TAP);
  Use(Get("model"), 0);  // nor with the other remote, or after that
  CHECK(ShowsNothing());
  Use(Get("model"), 1);
  Away();
  Spin(20);
  CHECK(ShowsNothing());

  host.now = BTN_NEXT;
  RepaintSettingsWindow();
  Press(SPOTLIGHT_2, G_NEXT);
  double from = NowMs();
  CHECK(Shows(G_NEXT) && Remote()->accessibleName().contains("Weiter"));
  host.now = 0;
  RepaintSettingsWindow();
  Move(Get("light.draw"));  // the mouse has to wait
  Spin(900);
  CHECK(Shows(G_NEXT));
  Away();
  Press(SPOTLIGHT_2, demo::kHard, KeyAction::Default, Effect::Magnifier);  // the next one takes over at once
  from = NowMs();
  host.now = BTN_HARD;
  CHECK(Shows(demo::kHard, KeyAction::Default, Effect::Magnifier));
  Spin(3300);
  CHECK(!ShowsNothing());  // held for longer: until a moment after
  host.now = 0;
  RepaintSettingsWindow();
  Spin(700);
  CHECK(!ShowsNothing());
  Spin(600);
  CHECK(ShowsNothing());
  Press(SPOTLIGHT_2, G_BACK2, KeyAction::FirstSlide);
  from = NowMs();
  while (!ShowsNothing() && NowMs() < from + 5000) Spin(10);
  CHECK(NowMs() - from > 2950 && NowMs() - from < 3600);
  // Its remote goes in the middle of it.
  Press(SPOTLIGHT_2, G_BACK);
  host.there[0] = false;
  RefreshSettingsWindow();
  CHECK(ShowsNothing());
  host.there[0] = true;
  CloseSettingsWindow();
  Press(SPOTLIGHT_2, G_BACK);  // and without the window
  Spin();
  Open();
}

// Everything that can be shown, with both remotes: what the small screen shows stays in there, and nothing else is cut off.
static void AllDemos() {
  int n = 0;
  for (const int de : {1, 0})
    for (const Model m : {SPOTLIGHT_2, SPOTLIGHT_1}) {
      g_german = de;
      host = FakeHost();
      RemoteView v(&host, m, 0);
      const QSize size = v.sizeHint();
      v.resize(size + QSize(0, 120));
      const QRect screen = v.Screen().toAlignedRect();
      const auto paint = [&](const demo::What& w, const demo::Frame& f) {
        QImage i(v.size(), QImage::Format_RGB32);
        i.fill(Qt::gray);
        v.Show(w, f);
        v.render(&i, {}, {}, {});
        return i;
      };
      const auto without = [](QImage i, const QRect& r) {
        QPainter(&i).fillRect(r, Qt::black);
        return i;
      };
      for (int g = 0; g <= demo::kLaserHold; ++g)
        for (int a = 0; a < (g < G_COUNT ? int(KeyAction::Count) : int(Effect::Count)); ++a) {
          demo::What w;
          w.model = m;
          w.press = g;
          if (g < G_COUNT) w.action = KeyAction(a);
          else w.effect = Effect(a);
          if (w.action == KeyAction::Custom) w.chord = CHORD_CTRL | CHORD_ALT | CHORD_SHIFT | VK_ADD;
          const double length = demo::Length(w, host.s);
          for (const double at : {-1., 0.3 * length, 0.55 * length}) {
            const demo::Frame f = at < 0 ? demo::Still(w, host.s) : demo::At(w, host.s, at);
            demo::Frame none = f;
            none.shapes.clear();
            const QImage full = paint(w, f), empty = paint(w, none);
            const bool inside = without(full, screen) == without(empty, screen), something = full != empty;
            // Below what it asks for there is nothing.
            const QImage below = full.copy(0, size.height(), full.width(), 120);
            QImage blank(below.size(), below.format());
            blank.fill(Qt::gray);
            if (!inside || !something || below != blank) {
              printf("FAILED Spotlight %d, press %d, %s %d, at %.0f: %s\n", m == SPOTLIGHT_1 ? 1 : 2, g, g < G_COUNT ? "action" : "effect", a, at, !inside ? "outside" : !something ? "nothing" : "too long");
              ++g_bad;
            }
            ++n;
          }
        }
    }
  g_german = 1;
  printf("%d pictures of demos\n", n);
}

static void OwnKey() {
  // What is chosen is what is sent, for every key that can be sent.
  int n = 0;
  for (int vk = 1; vk < 0xFF; ++vk)
    for (int mods = 0; mods < 0x800; mods += 0x100) {
      const uint16_t chord = uint16_t(vk | mods);
      const LinuxKey k = KeyToPress(chord, ShowApp::Other, FindLetter);
      if (k.kind != LinuxKey::Code) continue;
      const Qt::KeyboardModifiers m = (mods & CHORD_CTRL ? Qt::ControlModifier : Qt::NoModifier) | (mods & CHORD_ALT ? Qt::AltModifier : Qt::NoModifier) |
                                      (mods & CHORD_SHIFT ? Qt::ShiftModifier : Qt::NoModifier);
      uint16_t back = 0;
      const ChordResult r = ChordFromKey(k.code, 0, m, false, &back);
      if (chord == VK_ESCAPE) {
        CHECK(r == ChordResult::Cancel);
        continue;
      }
      CHECK(r == ChordResult::Ok && back == chord);
      const std::wstring name = LinuxChordName(chord);
      CHECK(name.find(L"Taste") == std::wstring::npos && !name.empty() && name.back() != L' ');
      CHECK((name.find(L"Strg") != std::wstring::npos) == bool(mods & CHORD_CTRL) && (name.find(L"Alt") != std::wstring::npos) == bool(mods & CHORD_ALT) &&
            (name.find(L"Umschalt") != std::wstring::npos) == bool(mods & CHORD_SHIFT));
      ++n;
    }
  CHECK(n > 8 * 70);
  printf("%d key combinations there and back\n", n);
  CHECK(LinuxChordName(CHORD_CTRL | CHORD_SHIFT | VK_F5) == L"Strg + Umschalt + F5" && LinuxChordName(CHORD_CTRL | VK_ADD) == L"Strg + Ziffernblock +");
  CHECK(LinuxChordName(CHORD_CTRL | VK_OEM_PLUS) == L"Strg + +" && LinuxChordName(VK_PRIOR) == L"Bild auf");
  uint16_t c = 0;
  CHECK(ChordFromKey(KEY_KP4, Qt::Key_4, Qt::KeypadModifier, false, &c) == ChordResult::Ok && c == '4');
  CHECK(ChordFromKey(KEY_KP4, Qt::Key_Left, Qt::KeypadModifier, false, &c) == ChordResult::Ok && c == VK_LEFT);  // without Num Lock
  CHECK(ChordFromKey(KEY_Q, Qt::Key_At, {}, true, &c) == ChordResult::Unknown);                                  // AltGr
  CHECK(ChordFromKey(KEY_CAPSLOCK, Qt::Key_Control, {}, false, &c) == ChordResult::Waiting);                     // given another meaning
  CHECK(ChordFromKey(KEY_BRIGHTNESSUP, Qt::Key_MonBrightnessUp, {}, false, &c) == ChordResult::Unknown);

  host = FakeHost();
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Use(Get("key"), 1);
  KeyPrefs& k = host.s.keys[SPOTLIGHT_2];
  const auto wait = [] { Use(Get("act.5"), int(KeyAction::Custom)); };  // next, short
  wait();
  CHECK(!Get("act.5") && Get("act.5.key") && win->focusWidget() == Get("act.5.key") && k.act[G_NEXT] == KeyAction::Default);
  Type(Qt::Key_Control, KEY_LEFTCTRL);
  Type(Qt::Key_F5, KEY_F5, Qt::ControlModifier | Qt::ShiftModifier, "", true);  // still held from before
  CHECK(Get("act.5.key"));
  Type(Qt::Key_F5, KEY_F5, Qt::MetaModifier);
  CHECK(Get("act.5.key") && Has(L"Die Super-Taste kann Freelight nicht senden") && win->focusWidget() == Get("act.5.key"));
  Type(Qt::Key_At, KEY_Q, {}, "@", false, 0x80);
  CHECK(Get("act.5.key") && Has(L"Diese Taste kann Freelight nicht senden"));
  Type(Qt::Key_F5, KEY_F5, Qt::ControlModifier | Qt::ShiftModifier);
  CHECK(k.act[G_NEXT] == KeyAction::Custom && k.chord[G_NEXT] == (CHORD_CTRL | CHORD_SHIFT | VK_F5));
  CHECK(static_cast<QComboBox*>(Get("act.5"))->currentText() == "Strg + Umschalt + F5" && win->focusWidget() == Get("act.5"));
  // Tab, the arrow keys and Ctrl+W are keys like any other while one is awaited.
  wait();
  Type(Qt::Key_Tab, KEY_TAB, {}, "\t");
  CHECK(k.chord[G_NEXT] == VK_TAB);
  wait();
  Type(Qt::Key_W, KEY_W, Qt::ControlModifier);
  Type(Qt::Key_W, KEY_W, Qt::ControlModifier, "", true);  // held a little longer
  CHECK(k.chord[G_NEXT] == (CHORD_CTRL | 'W') && SettingsWindowOpen());
  wait();
  Type(Qt::Key_Escape, KEY_ESC);  // given up, and the window stays
  Type(Qt::Key_Escape, KEY_ESC, {}, "", true);
  CHECK(k.chord[G_NEXT] == (CHORD_CTRL | 'W') && Get("act.5") && SettingsWindowOpen());
  wait();
  Pane(PANE_TALK);  // another page: no longer waiting
  Pane(PANE_BUTTONS);
  CHECK(Get("act.5"));
  wait();
  Get("key")->findChild<QAbstractButton*>()->setFocus();  // the keyboard is needed elsewhere
  Spin();
  CHECK(Get("act.5"));
  wait();
  host.there[0] = false;  // its remote has gone
  RefreshSettingsWindow();
  CHECK(!Get("act.5.key") && host.s.keys[1].act[G_NEXT] == KeyAction::Default);
  host.there[0] = true;
  Pane(PANE_HELP);
}

static void Keyboard() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  Use(Get("model"), 1);
  Type(Qt::Key_Tab, KEY_TAB, Qt::ControlModifier);
  CHECK(host.s.pane == PANE_EFFECTS);
  Type(Qt::Key_Backtab, KEY_TAB, Qt::ControlModifier | Qt::ShiftModifier);
  CHECK(host.s.pane == PANE_BUTTONS);
  // Along a row with the arrow keys: the pages, and the tiles.
  Get("pane.0")->setFocus();
  Type(Qt::Key_Right, KEY_RIGHT);
  CHECK(host.s.pane == PANE_EFFECTS && win->focusWidget() == Get("pane.1"));
  Type(Qt::Key_Left, KEY_LEFT);
  CHECK(host.s.pane == PANE_BUTTONS);
  Use(Get("key"), 0);
  Get("light.spotlight")->setFocus();
  Type(Qt::Key_Right, KEY_RIGHT);
  CHECK(host.s.keys[0].light == Effect::Magnifier && win->focusWidget() == Get("light.magnifier"));
  // Every control can be reached with Tab.
  std::set<QWidget*> reached;
  Get("pane.0")->setFocus();
  for (int i = 0; i < 40; ++i) {
    Type(Qt::Key_Tab, KEY_TAB, {}, "\t");
    if (win->focusWidget()) reached.insert(win->focusWidget());
  }
  for (const char* id : {"act.0", "act.1"}) CHECK(reached.count(Get(id)));
  const auto has = [&](QWidget* row) {  // of a row only the chosen one: the arrow keys go to the others
    int n = 0;
    for (QAbstractButton* b : row->findChildren<QAbstractButton*>())
      if (reached.count(b)) n += b->isChecked() ? 1 : 100;
    return n == 1;
  };
  CHECK(has(Get("key")) && has(Get("pressure")) && reached.count(Get("model")) && has(Get("light.spotlight")->parentWidget()));
  // The picture: a click on a button shows its settings.
  auto* r = static_cast<RemoteView*>(Get("remote"));
  std::vector<QPoint> spot[3];
  for (int y = 0; y < r->height(); ++y)
    for (int x = 0; x < r->width(); ++x)
      if (const int k = r->KeyAt(QPointF(x, y)); k >= 0) spot[k].push_back({x, y});
  CHECK(spot[0].size() > 100 && spot[1].size() > 100 && spot[2].size() > 100);
  Click(r, spot[1][spot[1].size() / 2]);
  CHECK(static_cast<Segments*>(Get("key"))->Chosen() == 1 && Get("act.2"));
  // The remote's own keys are for the slides, also when a slider has the keyboard.
  Pane(PANE_POINTER);
  Get("speed")->setFocus();
  host.now = BTN_NEXT;
  Type(Qt::Key_Right, KEY_RIGHT);
  CHECK(host.s.pointerSpeed == 4);
  host.now = 0;
  Type(Qt::Key_Right, KEY_RIGHT);
  CHECK(host.s.pointerSpeed == 5);
  // Neither is what Freelight sends for a button of the remote: first slide, end the show, an own key.
  host.typing = true;
  Type(Qt::Key_Home, KEY_HOME);
  Type(Qt::Key_Escape, KEY_ESC);
  Type(Qt::Key_Q, KEY_Q, Qt::ControlModifier);
  Type(Qt::Key_Tab, KEY_TAB, Qt::ControlModifier);
  CHECK(host.s.pointerSpeed == 5 && SettingsWindowOpen() && host.quits == 0 && host.s.pane == PANE_POINTER);
  Pane(PANE_BUTTONS);
  Use(Get("key"), 1);
  const QPointer<QComboBox> list = static_cast<QComboBox*>(Get("act.2"));
  list->showPopup();
  Spin();
  list->view()->setFocus();
  for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
    QKeyEvent e(type, Qt::Key_Escape, {}, KEY_ESC + 8, 0, 0);
    QCoreApplication::sendEvent(list->view(), &e);
  }
  Spin();
  CHECK(list && list->view()->isVisible());
  host.typing = false;
  list->hidePopup();
  Spin();
  host.now = BTN_SOFT;
  Pane(PANE_BUTTONS);
  RepaintSettingsWindow();
  CHECK(Get("remote")->accessibleName().contains("Leichter Druck: gedrückt"));
  host.now = 0;
  host.escapes = 0;
  Type(Qt::Key_Escape, KEY_ESC);  // ends an effect that was switched on here, and the window stays
  CHECK(win && host.escapes == 1 && SettingsWindowOpen());
  Type(Qt::Key_W, KEY_W, Qt::ControlModifier);
  CHECK(!win && host.escapes == 1);
  Open();
  // Where Esc cannot be heard outside, nothing could end the effect once the window has gone.
  host.esc = false;
  Pane(PANE_EFFECTS);
  Use(Get("try"));
  CHECK(host.tried != Effect::None && !Get("try")->toolTip().contains("Esc"));
  CloseSettingsWindow();
  Spin();
  CHECK(host.tried == Effect::None && !SettingsWindowOpen());
  Open();
  Type(Qt::Key_Q, KEY_Q, Qt::ControlModifier);
  CHECK(host.quits == 1 && SettingsWindowOpen());
}

// What a screen reader gets to know of every control on every page.
static void Reader() {
  host = FakeHost();
  int n = 0;
  for (int p = 0; p < PANE_COUNT; ++p) {
    Pane(p);
    for (QWidget* w : win->findChildren<QWidget*>()) {
      if (!w->isVisibleTo(win) || !(w->focusPolicy() & Qt::ClickFocus) || w->focusProxy()) continue;
      if (!dynamic_cast<QAbstractButton*>(w) && !dynamic_cast<QSlider*>(w) && !dynamic_cast<QComboBox*>(w)) continue;
      QAccessibleInterface* a = QAccessible::queryAccessibleInterface(w);
      const QString name = a ? a->text(QAccessible::Name) : "";
      bool good = !name.isEmpty();
      if (dynamic_cast<Choice*>(w)) good &= a->role() == QAccessible::RadioButton;
      if (dynamic_cast<Switch*>(w)) good &= a->role() == QAccessible::CheckBox;
      if (dynamic_cast<QSlider*>(w)) good &= !a->text(QAccessible::Description).isEmpty();
      if (dynamic_cast<QComboBox*>(w)) good &= !a->text(QAccessible::Value).isEmpty();
      if (!good) printf("  %s is not explained: \"%s\"\n", qPrintable(w->objectName()), qPrintable(name));
      CHECK(good);
      ++n;
    }
  }
  CHECK(n > 60);
}

// A slider that is dragged asks for this with every step, and the status of the remote every few seconds: it must not hold up the
// spotlight, which moves on the same thread.
static void Quick() {
  host = FakeHost();
  for (int p = 0; p < PANE_COUNT; ++p) {
    double t = NowMs();
    Pane(p);
    const double built = NowMs() - t;
    t = NowMs();
    for (int i = 0; i < 100; ++i) RefreshSettingsWindow();
    const double again = (NowMs() - t) / 100;
    if (getenv("TIMES")) printf("page %d: %.1f ms, looked at again: %.2f ms\n", p, built, again);
    CHECK(again < 5);
  }
}

// A page that was replaced is gone, and so is a closed window.
static void Leaks() {
  host = FakeHost();
  Pane(PANE_BUTTONS);
  const QPointer<QWidget> page = Page();
  Pane(PANE_TALK);
  CHECK(!page);
  const qsizetype before = QApplication::allWidgets().size();
  for (int i = 0; i < 4; ++i) {
    CloseSettingsWindow();
    Spin();
    CHECK(!win);
    Open();
  }
  CHECK(QApplication::allWidgets().size() == before);
}

static void Theme() {
  CHECK(YaruAccent("Yaru") == QColor(0xE9, 0x54, 0x20) && YaruAccent("Yaru-dark") == QColor(0xE9, 0x54, 0x20));
  CHECK(YaruAccent("Yaru-purple-dark") == QColor(0x77, 0x64, 0xD8) && !YaruAccent("Adwaita").isValid() && !YaruAccent("Yaru-new").isValid());
  // The user changes to dark while the window is open: everything in it follows.
  host = FakeHost();
  Pane(PANE_TALK);
  const QPalette kept = QApplication::palette();
  const QColor was = Page()->findChildren<QLabel*>()[1]->palette().color(QPalette::WindowText);
  QApplication::setPalette(ThemePalette(true, QColor()));
  Spin();
  CHECK(Tint(win).dark && Page()->findChildren<QLabel*>()[1]->palette().color(QPalette::WindowText) != was && Get("timer"));
  // A larger font: the window grows with it.
  const QFont font = QApplication::font();
  const int small = Get("ownScreen")->width();
  QFont big = font;
  big.setPointSizeF(font.pointSizeF() * 1.6);
  QApplication::setFont(big);
  Spin();
  CHECK(Get("ownScreen")->width() > small * 1.4);
  QApplication::setFont(font);
  QApplication::setPalette(kept);
  Spin();
  CHECK(Get("ownScreen")->width() == small && !Tint(win).dark);
}

// Texts that do not fit, and things that lie on top of each other.
static void Fits(const QString& name) {
  Spin();
  std::vector<std::pair<QRect, QString>> all;
  auto* area = win->findChild<QScrollArea*>();
  if (area->horizontalScrollBar()->isVisible()) printf("FAILED %s: too wide\n", qPrintable(name)), ++g_bad;
  for (QWidget* w : win->findChildren<QWidget*>()) {
    if (!w->isVisibleTo(win) || w->window() != win || dynamic_cast<QScrollBar*>(w)) continue;
    QString what;
    if (auto* l = qobject_cast<QLabel*>(w)) {
      what = l->text();
      if (what.isEmpty() || dynamic_cast<RemoteView*>(w)) continue;
      const int need = l->wordWrap() ? l->heightForWidth(l->width()) : l->sizeHint().height();
      const int wide = l->wordWrap() || dynamic_cast<Recorder*>(w) || dynamic_cast<Elided*>(w) ? l->minimumSizeHint().width() : l->sizeHint().width();
      if (need > l->height() + 1 || wide > l->width() + 1)
        printf("FAILED %s: \"%s\" is cut off (%dx%d, needs %dx%d)\n", qPrintable(name), qPrintable(what), l->width(), l->height(), wide, need), ++g_bad;
    } else if (qobject_cast<QAbstractButton*>(w) || qobject_cast<QComboBox*>(w)) {
      what = w->objectName() + w->accessibleName();
      const QSize hint = w->minimumSizeHint().boundedTo(w->sizeHint());
      if (hint.width() > w->width() || hint.height() > w->height())
        printf("FAILED %s: \"%s\" is %dx%d, needs %dx%d\n", qPrintable(name), qPrintable(what), w->width(), w->height(), hint.width(), hint.height()), ++g_bad;
    } else {
      continue;
    }
    if (w->parentWidget() && !w->parentWidget()->rect().adjusted(-1, -1, 1, 1).contains(w->geometry()))
      printf("FAILED %s: \"%s\" sticks out\n", qPrintable(name), qPrintable(what)), ++g_bad;
    all.push_back({QRect(w->mapTo(win, QPoint()), w->size()), what});
  }
  for (size_t i = 0; i < all.size(); ++i)
    for (size_t j = i + 1; j < all.size(); ++j) {
      const QRect r = all[i].first & all[j].first;
      const bool footer = r.top() > win->height() - 60 || r.bottom() < area->y();  // the page scrolls below them
      if (!footer && r.width() > 3 && r.height() > 3)
        printf("FAILED %s: \"%s\" and \"%s\" overlap\n", qPrintable(name), qPrintable(all[i].second), qPrintable(all[j].second)), ++g_bad;
    }
}

static void Shot(const char* dir, const QString& name) {
  RepaintSettingsWindow();
  QWidget* page = Page();
  RefreshSettingsWindow();
  if (Page() != page) printf("FAILED %s: built again\n", qPrintable(name)), ++g_bad;  // although nothing has changed
  Fits(name);
  if (!dir) return;
  const QPixmap p = win->grab();
  CHECK(p.save(QString(dir) + "/" + name + ".png"));
}

// Some demos at their most telling moment, in one picture.
static void DemoSheet(const QString& file) {
  const Model one = SPOTLIGHT_1, two = SPOTLIGHT_2;
  const demo::What all[] = {{two, demo::kLight, KeyAction::Default, Effect::Spotlight}, {one, demo::kLight, KeyAction::Default, Effect::Laser},
                            {two, demo::kHard, KeyAction::Default, Effect::Draw}, {two, demo::kLaserHold}, {two, G_BACK_HOLD, KeyAction::MoveScroll},
                            {one, G_NEXT_HOLD, KeyAction::MovePan}, {two, G_NEXT_HOLD, KeyAction::MoveVolume}, {two, G_ACTION, KeyAction::RestartTimer},
                            {two, G_ACTION2, KeyAction::Breathe}, {one, G_TAP2, KeyAction::HoldMagnifier}, {two, G_ACTION}, {two, G_TAP, KeyAction::ClearDrawing},
                            {two, G_NEXT2, KeyAction::Custom, Effect::None, false, CHORD_CTRL | CHORD_SHIFT | VK_OEM_PLUS}, {two, G_NEXT, KeyAction::BlackScreen}};
  QPixmap sheet;
  QPainter p;
  int x = 0;
  for (const demo::What& w : all) {
    RemoteView v(&host, w.model, 0);
    v.resize(v.sizeHint());
    if (sheet.isNull()) sheet = QPixmap(v.width() * 7, v.height() * 2), sheet.fill(Tint(&v).card), p.begin(&sheet);
    v.Show(w, demo::At(w, host.s, demo::Length(w, host.s) * 0.4));
    v.render(&p, {x % 7 * v.width(), x / 7 * v.height()}, {}, {});
    ++x;
  }
  p.end();
  CHECK(sheet.save(file));
}

static QPalette Colours(bool dark) {
  if (qgetenv("COLOURS") != "breeze") return ThemePalette(dark, QColor());
  // The colour schemes "Breeze Light" and "Breeze Dark" of KDE.
  const QColor window = dark ? QColor(0x2A, 0x2E, 0x32) : QColor(0xEF, 0xF0, 0xF1), text = dark ? QColor(0xFC, 0xFC, 0xFC) : QColor(0x23, 0x26, 0x29);
  QPalette p(dark ? QColor(0x31, 0x36, 0x3B) : QColor(0xFC, 0xFC, 0xFC), window);
  for (const auto r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) p.setColor(r, text);
  p.setColor(QPalette::Base, dark ? QColor(0x1B, 0x1E, 0x20) : QColor(Qt::white));
  p.setColor(QPalette::Highlight, QColor(0x3D, 0xAE, 0xE9));
  p.setColor(QPalette::HighlightedText, dark ? QColor(0xFC, 0xFC, 0xFC) : QColor(Qt::white));
  p.setColor(QPalette::Link, dark ? QColor(0x1D, 0x99, 0xF3) : QColor(0x29, 0x80, 0xB9));
  for (const auto r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) p.setColor(QPalette::Disabled, r, dark ? QColor(0x7A, 0x7C, 0x7D) : QColor(0xA0, 0xA2, 0xA3));
  return p;
}

static void Pictures(const char* dir) {
  const char* panes[] = {"tasten", "effekte", "zeiger", "vortrag", "allgemein", "hilfe"};
  const char* remotes[] = {"s2", "s1", "beide", "keiner"};
  const QString look = getenv("LOOK") ? QString("-") + getenv("LOOK") : QString();
  for (int de = 1; de >= 0; --de)
    for (int dark = 0; dark < 2; ++dark)
      for (int r = 0; r < 4; ++r) {
        if (dark && !dir) continue;  // only another look
        g_german = de;
        CloseSettingsWindow();
        Spin();
        if (dir && qgetenv("COLOURS") != "style") QApplication::setPalette(Colours(dark));
        else if (dark) continue;
        host = FakeHost();
        host.there[0] = r == 0 || r == 2;
        host.there[1] = r == 1 || r == 2;
        host.now = r == 0 ? LPARAM(dark ? BTN_HARD : BTN_SOFT) : r == 1 ? LPARAM(BTN_NEXT) : 0;
        host.start = host.s.timerOn = true;
        host.s.alarmAt = 890;
        Open();
        const QString end = look + "-" + remotes[r] + (de ? "-de" : "-en") + (dark ? "-dunkel" : "-hell");
        for (int p = 0; p < PANE_COUNT; ++p) {
          Pane(p);
          if (p == PANE_BUTTONS) {
            for (int k = 0; k < (host.s.model == SPOTLIGHT_1 || r == 1 ? 2 : 3); ++k) {
              Use(Get("key"), k);
              if (k == 1 && host.there[0]) {
                host.s.keys[0].act[G_BACK2] = KeyAction::LastSlide;
                host.s.keys[0].act[G_NEXT_HOLD] = KeyAction::Custom;
                host.s.keys[0].chord[G_NEXT_HOLD] = CHORD_CTRL | CHORD_SHIFT | VK_F5;
                RefreshSettingsWindow();
                if (r == 0) Use(Get("act.6"), int(KeyAction::Custom));
              }
              Shot(dir, QString("1-tasten%1").arg(k + 1) + end);
              if (dir && r < 2) {  // the mouse is on something, and a real press
                host.now = 0;
                Move(k == 0 ? Get(r ? "light.laser" : "second.magnifier") : Get(k == 1 ? "act.4" : "act.9"));
                Spin(1900);
                CHECK(Remote()->Shown().press == (k == 0 ? int(r ? demo::kLight : demo::kHard) : k == 1 ? 4 : 9));
                Shot(dir, QString("1-tasten%1-demo").arg(k + 1) + end);
                Away();
                host.now = k == 0 ? LPARAM(BTN_HARD) : LPARAM(BTN_NEXT);
                if (k == 0) Press(r ? SPOTLIGHT_1 : SPOTLIGHT_2, r ? demo::kLight : demo::kHard, KeyAction::Default, Effect::Spotlight);
                else Press(r ? SPOTLIGHT_1 : SPOTLIGHT_2, G_NEXT, KeyAction::NextSlide);
                Spin(900);
                Shot(dir, QString("1-tasten%1-echt").arg(k + 1) + end);
                Press(r ? SPOTLIGHT_2 : SPOTLIGHT_1, G_NEXT);  // the other remote: ends it, else it would still be there in the next picture
                host.now = 0;
                RefreshSettingsWindow();
                if (k == 2) {  // with the keyboard
                  Get("act.9")->setFocus();
                  Type(Qt::Key_Tab, KEY_TAB, {}, "\t");
                  Spin(1100);
                  CHECK(Remote()->Shown().press == demo::kLaserHold);
                  Shot(dir, "1-tasten3-laser" + end);
                  Click(Get("status"), {4, 4});
                }
              }
              if (dir && k == 0 && r == 0) {
                auto* list = static_cast<QComboBox*>(Get("act.1"));
                list->showPopup();
                Spin(300);
                CHECK(list->view()->window()->grab().save(QString(dir) + "/9-liste" + end + ".png"));
                list->hidePopup();
                Spin(300);
              }
              if (k == 1 && r == 0) Type(Qt::Key_Escape, KEY_ESC);
            }
            Use(Get("key"), 0);
          } else if (p == PANE_EFFECTS) {
            for (Effect e : EffectChoices(false)) {
              Use(Get(QString("fx.") + EffectKey(e)));
              Shot(dir, QString("2-effekte-") + EffectKey(e) + end);
            }
          } else {
            if (p == PANE_TALK && r == 0) host.breath = 6200, host.timer = true, RefreshSettingsWindow();
            Shot(dir, QString::number(p + 1) + "-" + panes[p] + end);
            host.breath = -1, host.timer = false;
            if (dir && p == PANE_GENERAL && r == 2) {
              Use(Get("reset"));
              for (QMessageBox* b : win->findChildren<QMessageBox*>()) {
                CHECK(b->grab().save(QString(dir) + "/8-frage" + end + ".png"));
                b->close();
              }
              Spin();
            }
          }
        }
        if (r) continue;
        if (dir) DemoSheet(QString(dir) + "/1-demos" + end + ".png");
        // What does not work here: without the rule, on GNOME without the extension, on Sway, on KDE without a package.
        const LinuxInput::Unlock how = LinuxInput::HowToUnlock("/usr/share/freelight/70-freelight.rules", {});
        const Note rule{Note::General, how.why, true, how.commands};
        const std::pair<const char*, std::vector<Note>> cases[] = {{"regel", {rule, notes::ExtensionOff()}},
                                                                   {"gnome", {notes::ExtensionMissing(), notes::TimerByHand()}},
                                                                   {"sway", {notes::NoWindows(), notes::TimerByHand(), notes::PagingUnseen()}},
                                                                   {"kde", {notes::LensNeedsPackage(), notes::PagingUnseen()}}};
        host.tray = false;
        for (const auto& c : cases) {
          host.notes = c.second;
          for (Note& n : host.notes) n.press = [] {};
          host.shows = host.lens = false;
          Pane(PANE_GENERAL);
          RefreshSettingsWindow();
          Shot(dir, QString("7-") + c.first + "-allgemein" + end);
          Pane(c.first[0] == 'k' ? PANE_EFFECTS : c.first[0] == 'r' ? PANE_BUTTONS : PANE_TALK);
          if (c.first[0] == 'k') {
            host.shows = true;
            for (const char* fx : {"magnifier", "draw"}) Use(Get(QString("fx.") + fx)), Shot(dir, QString("7-kde-") + fx + end);
          } else {
            Shot(dir, QString("7-") + c.first + "-seite" + end);
          }
        }
      }
}

int main(int argc, char** argv) {
  setbuf(stdout, nullptr);
  char dir[] = "/tmp/freelight-settings-XXXXXX";
  if (!mkdtemp(dir)) return 1;
  for (const char* v : {"HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"}) setenv(v, dir, 1);
  if (getenv("SHOW")) {
    QApplication a(argc, argv);
    struct : FakeHost {
      void PrefsChanged() override {
        const KeyPrefs& k = s.keys[SPOTLIGHT_2];
        printf("next: %s, size %d, page %d\n", Narrow(LinuxActionText(k, G_NEXT)).c_str(), s.spotRadius, s.pane);
        FakeHost::PrefsChanged();
      }
      void Preview(Effect e) override { printf("preview: %s\n", EffectKey(e)); }
      void Quit() override { QCoreApplication::quit(); }
    } live;
    live.there[SPOTLIGHT_1] = false;
    ShowSettingsWindow(&live);
    const int code = a.exec();
    CloseSettingsWindow();
    QDir(dir).removeRecursively();
    return code;
  }
  // A screen of an ordinary size, without its bar. SCREEN=1366x700: another one.
  int width = 1920, height = 1040;
  if (const char* v = getenv("SCREEN")) sscanf(v, "%dx%d", &width, &height);
  const std::string screen = std::string(dir) + "/screen.json";
  if (FILE* f = fopen(screen.c_str(), "w")) {
    fprintf(f, "{\"screens\":[{\"name\":\"test\",\"x\":0,\"y\":0,\"width\":%d,\"height\":%d,\"logicalDpi\":96,\"dpr\":1}]}", width, height);
    fclose(f);
  }
  setenv("QT_QPA_PLATFORM", ("offscreen:configfile=" + screen).c_str(), 1);
  QApplication a(argc, argv);
  QApplication::setQuitOnLastWindowClosed(false);
  if (const QByteArray f = qgetenv("FONT"); !f.isEmpty()) QApplication::setFont(QFont(QString::fromUtf8(f), qEnvironmentVariableIntValue("SIZE")));
  g_german = 1;
  Open();
  if (argc < 2 || a.arguments().size() < 2) {
    AllControls();
    AllOptions();
    Buttons();
    SettingsFile();
    Rows();
    Notes();
    Tooltips();
    Dragging();
    OpenList();
    Demos();
    DemosAtRest();
    OpenListDemos();
    RealPress();
    AllDemos();
    OwnKey();
    Keyboard();
    Reader();
    Quick();
    Leaks();
    Theme();
  }
  Pictures(a.arguments().size() > 1 ? qPrintable(a.arguments()[1]) : nullptr);
  CloseSettingsWindow();
  Spin();
  CHECK(!win);
  QDir(dir).removeRecursively();
  printf("%s (%d failures)\n", g_bad ? "FAILED" : "PASSED", g_bad);
  return g_bad ? 1 : 0;
}
