// SPDX-License-Identifier: MIT
// Laid out like mac/settings_mac.mm, with the widgets, the font and the colours of the user. Sizes are in units that grow with the
// font (Zoom), the rest is up to the layouts of Qt.
#include "settings_qt.h"

#include <QtCore/QPointer>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtGui/QFontDatabase>
#include <QtGui/QFontInfo>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtGui/QScreen>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QStyle>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <optional>
#include <tuple>
#include <utility>

#include "../src/talk.h"
#include "settings_chord_qt.h"
#include "settings_theme_qt.h"
#include "settings_views_qt.h"

namespace {

constexpr double kWidth = 740, kMargin = 20, kLeftCol = 186, kGap = 14, kPad = 14, kRow = 42, kPopUp = 230, kSlider = 270;

class Window : public QWidget {
 public:
  Window();

 protected:
  void closeEvent(QCloseEvent* e) override;
  void changeEvent(QEvent* e) override;
  void keyPressEvent(QKeyEvent* e) override;
  bool eventFilter(QObject* o, QEvent* e) override;
};

struct DemoSpot {  // while the mouse or the keyboard is on it, the drawn remote shows this
  QWidget* on;
  std::function<demo::What()> what;
};

struct Ui {
  QtUiHost* host = nullptr;
  Window* window = nullptr;
  QScrollArea* scroll = nullptr;
  QWidget* page = nullptr;
  std::vector<PaneTab*> tabs;
  SignView* dot = nullptr;
  Elided* status = nullptr;
  int pane = PANE_BUTTONS;
  Effect fx = Effect::Spotlight;  // effect shown in the Effects pane
  Model model = SPOTLIGHT_2;      // remote whose buttons are shown
  int key = 0;                    // button shown in the Buttons pane: highlight, back & next, action
  int capture = -1;               // gesture whose own key is being chosen: the next key press is it
  Model captureModel = SPOTLIGHT_2;
  std::wstring hint;              // why the last key was not taken
  std::vector<std::function<void()>> sync, live;  // puts the values into the widgets
  std::wstring shape;             // every text of the page: it is only built again when they differ
  bool applying = false;
  int busy = 0;                   // a slider is held or a list is open: nothing may be taken away
  bool stale = false;             // ... although something has changed
  QTimer* watch = nullptr;        // looks after the live preview
  uint32_t taken = 0;             // the key that was just chosen as an own key

  // The demo in the left column of the Buttons pane.
  RemoteView* remote = nullptr;   // on that page only
  std::vector<DemoSpot> spots;    // what lies inside of something else comes first
  QTimer* beat = nullptr;         // runs for as long as something moves
  demo::What demo;                // what is shown right now
  double demoStart = 0;
  demo::What demoNext;            // what the mouse or the keyboard is on, since demoSince
  double demoSince = 0;
  bool still = false;             // no animations
  demo::What told;                // what a button really pressed does, shown until then
  double toldUntil = 0;
  bool demoTold = false;          // the demo on show is that one
  demo::What menu;                // the entry the open list is on
  bool keysLead = false;          // the keyboard was used last: a mouse that rests does not count
  std::optional<QPoint> mouse;    // where it is in the window. Qt only tells the widgets when it moves, not when they do
};
Ui* g_ui = nullptr;
QSize g_first, g_size;  // the one we chose, and the user's, until Freelight ends

int Px(double v) { return qRound(v * Zoom(g_ui->window)); }
void Refresh();

void Later(std::function<void()> what) {
  QMetaObject::invokeMethod(g_ui->window, [what = std::move(what)] {
    if (g_ui) what();
  }, Qt::QueuedConnection);
}

// A setting was changed here.
void Changed() {
  g_ui->applying = true;  // the app will ask for a refresh, too
  g_ui->host->PrefsChanged();
  if (!g_ui) return;
  g_ui->applying = false;
  Refresh();
}

// The preview must not stay: besides the end of the drag this also looks whether the mouse is still down.
void EndPreview() {
  if (!g_ui->watch->isActive()) return;
  g_ui->watch->stop();
  g_ui->host->Preview(Effect::None);
}
void BeginPreview(Effect fx) {
  if (fx == Effect::None) return;
  g_ui->host->Preview(fx);
  g_ui->watch->start(200);
}

void Hold(bool on) {
  if (!g_ui) return;
  g_ui->busy = std::max(0, g_ui->busy + (on ? 1 : -1));
  if (!g_ui->busy && g_ui->stale) Later([] { Refresh(); });
}

QLabel* Label(const std::wstring& text, const QFont& font, const QColor& color) {
  auto* l = new QLabel(Qs(text));
  l->setTextFormat(Qt::PlainText);
  l->setWordWrap(true);
  l->setFont(font);
  QPalette p = l->palette();
  p.setColor(QPalette::WindowText, color);
  l->setPalette(p);
  return l;
}

// ---------------------------------------------------------------- demo
// data: that of an entry in the list of actions. KeyAction::Count is the own key that is set.
demo::What DemoOfAction(Model m, Gesture g, int data) {
  demo::What d;
  d.model = m;
  d.press = g;
  d.action = data == int(KeyAction::Count) ? KeyAction::Custom : KeyAction(data);
  if (data == int(KeyAction::Count)) d.chord = g_ui->host->Prefs().keys[m].chord[g];
  return d;
}
int ActionSet(Model m, Gesture g) {
  const KeyAction a = g_ui->host->Prefs().keys[m].act[g];
  return a == KeyAction::Custom ? int(KeyAction::Count) : int(a);
}
demo::What DemoOfEffect(Model m, int press, Effect e) {
  demo::What d;
  d.model = m;
  d.press = press;
  d.effect = e;
  return d;
}

bool Told() {
  const Ui& u = *g_ui;
  return u.told && u.remote && u.told.model == u.model && NowMs() < u.toldUntil;
}
demo::What DemoTarget() {
  Ui& u = *g_ui;
  if (Told()) return u.told;
  if (!u.remote || u.host->RemoteButtons(u.model)) return {};  // the real button lights up instead
  if (u.menu) return u.menu;
  const QWidget* focus = u.window->isActiveWindow() && u.window->testAttribute(Qt::WA_KeyboardFocusChange) ? u.window->focusWidget() : nullptr;
  const auto of = [&](const QWidget* w) {
    for (const DemoSpot& s : u.spots)
      if (w && (s.on == w || s.on->isAncestorOf(w)))
        if (const demo::What d = s.what()) return d;
    return demo::What();
  };
  if (u.mouse && (!focus || !u.keysLead))
    if (const demo::What d = of(u.window->childAt(*u.mouse))) return d;
  return of(focus);
}

// The desktop, or the style, says that the user wants no animations.
bool Still() {
  return !g_ui->host->AnimationsOn() || !g_ui->window->style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, g_ui->window);
}
constexpr int kDemoRuns = 3;  // then it rests on one picture

bool DemoMoves(double now) {
  const Ui& u = *g_ui;
  return u.demo && !u.still && !u.demoTold && now - u.demoStart < kDemoRuns * demo::Length(u.demo, u.host->Prefs());
}
void ShowDemo(double now) {
  Ui& u = *g_ui;
  if (!u.remote) return;
  const Settings& s = u.host->Prefs();
  const bool moves = DemoMoves(now);
  demo::Frame f;
  if (u.demo && u.demoTold) {  // the real remote is in the hand: here only what comes of it
    const demo::Take t = demo::Once(u.demo, s);
    f = u.still ? demo::Still(u.demo, s) : demo::At(u.demo, s, std::min(t.from + now - u.demoStart, t.to));
    f.buttons = 0;
    f.ring = -1;
    f.swayX = f.swayY = 0;
    f.upDown = f.around = f.laser = false;
  } else if (u.demo) {
    f = moves ? demo::At(u.demo, s, now - u.demoStart) : demo::Still(u.demo, s);
  }
  u.remote->Show(u.demo, f, u.demoTold, f.buzz > 0 && (moves || (u.demoTold && !u.still)) ? 1.6 * std::sin(std::fmod(now, 60) / 60 * 2 * M_PI) : 0);
}
void NewDemo(const demo::What& w, double now) {
  g_ui->demo = w;
  g_ui->demoStart = now;
}

// Shows what the mouse or the keyboard is on by now. Runs by itself for as long as something moves.
void DemoTick() {
  Ui& u = *g_ui;
  const double now = NowMs();
  if (u.demoTold) {
    const int press = u.told.press;
    const LPARAM hold = press == demo::kLight ? BTN_SOFT : press == demo::kHard ? BTN_HARD : press == G_BACK_HOLD ? BTN_BACK_HOLD
                        : press == G_NEXT_HOLD ? BTN_NEXT_HOLD : LPARAM(0);
    if (Told() && (u.host->RemoteButtons(u.model) & hold)) u.toldUntil = std::max(u.toldUntil, now + 1000);  // still held
    if (!Told()) {
      u.demoTold = false;
      u.demo = u.demoNext = u.told = demo::What();
    }
  }
  if (const demo::What want = DemoTarget(); want != u.demoNext) {
    u.demoNext = want;
    u.demoSince = now;
    u.still = Still();
  }
  // Not for everything the mouse passes on its way.
  const double wait = u.still || u.host->RemoteButtons(u.model) ? 0 : u.demoNext ? 120 : 300;
  if (u.demo != u.demoNext && now - u.demoSince >= wait) NewDemo(u.demoNext, now);
  ShowDemo(now);
  if (u.demo == u.demoNext && !DemoMoves(now) && !u.demoTold) u.beat->stop();
  else if (!u.beat->isActive()) u.beat->start(15);
}
// In a moment: Qt is still about to note where the mouse is.
void DemoSoon() {
  if (!g_ui->beat->isActive()) g_ui->beat->start(15);
}
void NoDemo() {
  Ui& u = *g_ui;
  u.demo = u.demoNext = u.told = u.menu = demo::What();
  u.demoTold = false;
}

// A row of settings. A click beside its switch counts, too.
class RowView : public QWidget {
 public:
  QPointer<QAbstractButton> toggles;
  QPointer<QWidget> rings;  // cannot show by itself that it has the keyboard

 protected:
  void paintEvent(QPaintEvent*) override {
    if (!rings || !rings->hasFocus() || !window()->testAttribute(Qt::WA_KeyboardFocusChange)) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(Tint(this).accent, 1.5));
    p.drawRoundedRect(QRectF(rect()).adjusted(Px(6), 2, -Px(6), -2), Px(6), Px(6));
  }
  void mouseReleaseEvent(QMouseEvent* e) override {
    if (toggles && toggles->isEnabled() && e->button() == Qt::LeftButton && rect().contains(e->pos())) toggles->click();
  }
};

// ---------------------------------------------------------------- one page
// Goes through a page from top to bottom. dry: only to see which texts it would have, which is all it takes to know whether the
// one that is shown still fits. No widgets are made then: whoever asks for one gets null.
class Page {
 public:
  explicit Page(bool only) : dry(only), t(g_ui->window) {
    if (dry) return;
    // In the middle of a wide window, instead of pulling labels and controls apart.
    view_ = new QWidget;
    auto* outer = new QHBoxLayout(view_);
    outer->setContentsMargins(Px(kMargin), Px(kMargin), Px(kMargin), Px(kMargin - 6));
    auto* column = new QWidget;
    column->setMaximumWidth(Px(kWidth * 1.15));
    outer->addStretch(1);
    outer->addWidget(column, 10000);
    outer->addStretch(1);
    col = new QVBoxLayout(column);
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(Px(kGap));
  }
  const bool dry;
  const Tint t;
  QWidget* view_ = nullptr;
  QVBoxLayout* col = nullptr;
  std::vector<std::function<void()>> sync, live;
  RemoteView* remote = nullptr;
  std::vector<DemoSpot> spots;
  std::wstring shape;

  QFont Body() const { return g_ui->window->font(); }
  void Section(const std::wstring& title) {
    Note(title);
    if (dry) return;
    QLabel* l = Label(title, Strong(g_ui->window), t.text);
    l->setContentsMargins(Px(kPad), col->count() ? Px(8) : 0, Px(kPad), 0);
    col->addWidget(l);
    col->addSpacing(-Px(6));  // it belongs to what follows
  }
  Card* Begin(int stretch = 0) {
    if (dry) return nullptr;
    auto* card = new Card;
    col->addWidget(card, stretch);
    rows_ = new QVBoxLayout(card);
    rows_->setContentsMargins(1, 1, 1, 1);
    rows_->setSpacing(0);
    line_ = false;
    return card;
  }
  void End() {
    if (!dry) rows_->addStretch(1);
  }

  // Label and explanation on the left, the control on the right.
  RowView* Row(const std::wstring& label, const std::wstring& sub, QWidget* control, const std::wstring& name, QLabel** subField = nullptr) {
    Note(label);
    if (!subField) Note(sub);  // else it changes by itself
    if (dry) return nullptr;
    auto* texts = new QVBoxLayout;
    texts->setSpacing(1);
    QLabel* l = Label(label, Body(), t.text);
    texts->addWidget(l);
    if (!sub.empty() || subField) {
      QLabel* s = Label(sub, Small(g_ui->window), t.soft);
      texts->addWidget(s);
      if (subField) *subField = s;
    }
    auto* v = new RowView;
    auto* row = new QHBoxLayout(v);
    row->setContentsMargins(Px(kPad), Px(7), Px(kPad), Px(7));
    row->setSpacing(Px(14));
    row->addLayout(texts, 1);
    row->setAlignment(texts, Qt::AlignVCenter);
    if (control) {
      row->addWidget(control, 0, Qt::AlignVCenter);
      Name(control, label, sub, name);
      if (auto* s = dynamic_cast<Switch*>(control)) v->toggles = s;
    }
    v->setMinimumHeight(Px(kRow));
    Add(v);
    return v;
  }
  QWidget* Wide(QWidget* w, double above, double below) {
    if (dry) return nullptr;
    auto* v = new QWidget;
    auto* row = new QHBoxLayout(v);
    row->setContentsMargins(Px(kPad), Px(above), Px(kPad), Px(below));
    row->addWidget(w);
    Add(v);
    return v;
  }
  QWidget* Headline(const std::wstring& text) {
    Note(text);
    if (dry) return nullptr;
    QLabel* l = Label(text, Strong(g_ui->window), t.text);
    l->setContentsMargins(Px(kPad), Px(11), Px(kPad), 0);
    Add(l);
    line_ = false;
    return l;
  }
  void Hint(const std::wstring& text) {
    Note(text);
    if (dry || text.empty()) return;
    QLabel* l = Label(text, Small(g_ui->window), t.soft);
    l->setContentsMargins(Px(kPad), line_ ? 0 : Px(6), Px(kPad), Px(10));
    rows_->addWidget(l);
  }
  QLabel* Info(const std::wstring& label, const std::wstring& text, double at) {
    Note(label);
    Note(text);
    if (dry) return nullptr;
    QLabel *l = Label(label, Body(), t.text), *r = Label(text, Body(), t.soft);
    l->setFixedWidth(Px(at) - Px(10));
    auto* v = new QWidget;
    auto* row = new QHBoxLayout(v);
    row->setContentsMargins(Px(kPad), Px(7), Px(kPad), Px(7));
    row->setSpacing(Px(10));
    row->addWidget(l, 0, Qt::AlignTop);
    row->addWidget(r, 1);
    Add(v);
    return r;
  }
  void Demo(QWidget* on, std::function<demo::What()> what) {
    if (on) spots.push_back({on, std::move(what)});
  }
  // A picture of what is set, beside the control.
  static std::pair<QWidget*, PictureView*> WithPicture(QWidget* control) {
    auto* box = new QWidget;
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(Px(12));
    auto* pic = new PictureView(g_ui->host->Prefs());
    row->addWidget(pic);
    row->addWidget(control);
    return {box, pic};
  }
  void Add(QWidget* w) {
    if (line_) {
      auto* v = new QHBoxLayout;
      v->setContentsMargins(Px(kPad), 0, Px(kPad), 0);
      v->addWidget(new Line);
      rows_->addLayout(v);
    }
    rows_->addWidget(w);
    line_ = true;
  }

  // ---- controls
  void Slide(const SliderOption& o, bool enabled, const std::wstring& name, const std::wstring& sub = L"",
             std::function<int()> get = nullptr, std::function<void(int)> set = nullptr) {
    Note(enabled ? L"on" : L"off");
    if (dry) return (void)Row(o.label, sub, nullptr, L"");
    Settings* s = &g_ui->host->Prefs();
    const auto field = o.field;
    if (!get) get = [s, field] { return s->*field; };
    if (!set) set = [s, field](int v) { s->*field = v; };
    const auto text = o.text;
    const Effect fx = o.preview;
    auto* box = new QWidget;
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(Px(10));
    auto* c = new Slider;
    c->setRange(o.min, o.max);
    c->setSingleStep(o.step ? o.step : std::max(1, (o.max - o.min) / 40));
    c->setPageStep(c->singleStep() * 5);
    c->setFixedWidth(Px(kSlider));
    c->setEnabled(enabled);
    QObject::connect(c, &QSlider::sliderPressed, c, [fx] {
      Hold(true);
      if (g_ui) BeginPreview(fx);
    });
    QObject::connect(c, &QSlider::sliderReleased, c, [] {
      if (g_ui) EndPreview();
      Hold(false);
    });
    QLabel* v = Label(L"", Digits(Body()), enabled ? t.soft : t.faint);
    v->setWordWrap(false);
    v->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    int w = Px(56);
    for (const int i : {o.min, o.max, (o.min + o.max) / 2}) w = std::max(w, v->fontMetrics().horizontalAdvance(Qs(text(i))) + 2);
    v->setFixedWidth(w);
    row->addWidget(c);
    row->addWidget(v);
    const std::wstring help = sub;
    auto show = [c, v, get, text, help] {
      const int now = get();
      const QSignalBlocker quiet(c);
      if (!c->isSliderDown()) c->setValue(now);
      const QString as = Qs(text(now));
      if (v->text() == as) return;
      v->setText(as);
      c->setAccessibleDescription(as + (help.empty() ? QString() : ". " + Qs(help)));  // the bare number may say little: "179"
    };
    QObject::connect(c, &QSlider::valueChanged, c, [get, set](int to) {
      if (!g_ui || to == get()) return;
      set(to);
      Changed();
    });
    Row(o.label, sub, box, L"");
    Name(c, o.label, sub, name);
    show();
    sync.push_back(show);
  }
  void Toggle(const std::wstring& label, const std::wstring& sub, const std::wstring& name, std::function<bool()> get,
              std::function<void(bool)> set, bool enabled = true) {
    Note(enabled ? L"on" : L"off");
    if (dry) return (void)Row(label, sub, nullptr, L"");
    auto* c = new Switch;
    c->setEnabled(enabled);
    Act(c, [c, set] { set(c->isChecked()); });
    auto show = [c, get] { c->setChecked(get()); };
    show();
    sync.push_back(show);
    Row(label, sub, c, name);
  }
  void Toggle(const ToggleOption& o, const std::wstring& name, bool enabled = true) {
    Settings* s = &g_ui->host->Prefs();
    const auto field = o.field;
    Toggle(o.label, o.sub, name, [s, field] { return s->*field; }, [s, field](bool on) {
      s->*field = on;
      Changed();
    }, enabled);
  }
  Segments* Choose(const std::vector<std::wstring>& names, const std::wstring& label, bool equal, std::function<int()> get,
                   std::function<void(int)> set, bool enabled = true) {
    for (const std::wstring& n : names) Note(n);
    Note(enabled ? L"on" : L"off");
    if (dry) return nullptr;
    auto* c = new Segments(names, label, equal);
    c->setEnabled(enabled);
    c->chosen = [set, get](int i) {
      if (g_ui && i != get()) set(i);
    };
    auto show = [c, get] { c->Choose(get()); };
    show();
    sync.push_back(show);
    return c;
  }
  // A plain list to choose from. The page stays as it is while it is open.
  Menu* List(const std::vector<std::wstring>& names, std::function<int()> get, std::function<void(int)> set) {
    for (const std::wstring& n : names) Note(n);
    if (dry) return nullptr;
    auto* c = new Menu;
    for (size_t i = 0; i < names.size(); ++i) c->addItem(Qs(names[i]), int(i));
    c->open = [](bool open) { Hold(open); };
    QObject::connect(c, &QComboBox::activated, c, [set, get](int i) {
      if (g_ui && i != get()) set(i);
    });
    auto show = [c, get] { c->setCurrentIndex(get()); };
    show();
    sync.push_back(show);
    return c;
  }
  QPushButton* Button(const std::wstring& title, std::function<void()> click) {
    Note(title);
    return dry ? nullptr : Push(title, std::move(click));
  }
  static QPushButton* Push(const std::wstring& title, std::function<void()> click) {
    auto* b = new QPushButton(Qs(title));
    b->setAutoDefault(false);
    b->setMinimumWidth(std::max(Px(80), b->sizeHint().width() + Px(12)));  // some styles leave no room beside the text
    Act(b, std::move(click));
    return b;
  }
  // press: what the demo of one shows, -1 = there is none.
  QWidget* Tiles(bool withNone, const std::wstring& label, const std::wstring& name, std::function<Effect()> get,
                 std::function<void(Effect)> set, int press = -1) {
    if (dry) return nullptr;
    auto* box = new QWidget;
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(Px(6));
    Settings* s = &g_ui->host->Prefs();
    for (const Effect e : EffectChoices(withNone)) {
      auto* c = new Tile(e);
      c->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
      Name(c, label.empty() ? c->text().toStdWString() : label + L": " + c->text().toStdWString(), L"", name + L"." + Widen(EffectKey(e)));
      auto show = [c, e, get, s] {
        if (get() == e) c->setChecked(true);
        c->Colours(s->laserColor, s->penColor);
      };
      Act(c, [set, get, e] {
        if (get() != e) set(e);
      });
      if (press >= 0) Demo(c, [m = g_ui->model, press, e] { return DemoOfEffect(m, press, e); });
      row->addWidget(c, 1);
      sync.push_back(show);
    }
    for (size_t i = sync.size() - EffectChoices(withNone).size(); i < sync.size(); ++i) sync[i]();  // now that they know each other
    return box;
  }
  void Swatches(const ColorOption& o, const std::wstring& name) {
    static const std::pair<uint32_t, std::pair<const wchar_t*, const wchar_t*>> names[] = {
        {0xFF2E2E, {L"Red", L"Rot"}},    {0xFF3B30, {L"Red", L"Rot"}},   {0x2EE65A, {L"Green", L"Grün"}}, {0x34C759, {L"Green", L"Grün"}},
        {0x2E9BFF, {L"Blue", L"Blau"}},  {0x0A84FF, {L"Blue", L"Blau"}}, {0xFFD52E, {L"Yellow", L"Gelb"}}, {0xFFCC00, {L"Yellow", L"Gelb"}},
        {0xFF2ED5, {L"Pink", L"Pink"}},  {0xFFFFFF, {L"White", L"Weiß"}}, {0x111111, {L"Black", L"Schwarz"}}};
    if (dry) return (void)Row(o.label, L"", nullptr, L"");
    Settings* s = &g_ui->host->Prefs();
    const auto field = o.field;
    auto* box = new QWidget;
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(Px(8));
    for (const uint32_t rgb : o.colors) {
      auto* c = new Swatch(rgb);
      std::wstring word;
      for (const auto& n : names)
        if (n.first == rgb) word = Tr(n.second.first, n.second.second);
      wchar_t id[16];
      swprintf(id, 16, L".%06X", unsigned(rgb));
      Name(c, o.label + (L": " + word), L"", name + id);
      c->setToolTip(Qs(word));
      auto show = [c, s, field, rgb] {
        if (s->*field == rgb) c->setChecked(true);
        else if (c->isChecked()) c->setAutoExclusive(false), c->setChecked(false), c->setAutoExclusive(true);  // one of settings.ini
      };
      Act(c, [s, field, rgb] {
        if (s->*field == rgb) return;
        s->*field = rgb;
        Changed();
      });
      row->addWidget(c);
      sync.push_back(show);
    }
    for (size_t i = sync.size() - o.colors.size(); i < sync.size(); ++i) sync[i]();
    Row(o.label, L"", box, L"");
  }

  static void Act(QAbstractButton* c, std::function<void()> what) {
    if (what) QObject::connect(c, &QAbstractButton::clicked, c, [what = std::move(what)] {
      if (g_ui) what();
    });
  }
  // For screen readers, and to find it again (after the page was built anew, and in the tests).
  static void Name(QWidget* v, const std::wstring& label, const std::wstring& help, const std::wstring& id) {
    if (!v || id.empty()) return;
    v->setObjectName(Qs(id));
    v->setAccessibleName(Qs(label));
    if (!help.empty()) v->setAccessibleDescription(Qs(help));
  }
  void Note(const std::wstring& text) { shape += text + L"\n"; }

 private:
  QVBoxLayout* rows_ = nullptr;
  bool line_ = false;
};

// ---------------------------------------------------------------- own key
void BeginCapture(Model m, Gesture g) {
  g_ui->captureModel = m;
  g_ui->capture = g;
  g_ui->hint.clear();
  Refresh();
}
void EndCapture() {
  if (g_ui->capture < 0) return;
  g_ui->capture = -1;
  g_ui->hint.clear();
  Refresh();
}
void OnChordKey(const QKeyEvent& e, bool altGr) {
  if (g_ui->capture < 0) return;
  uint16_t chord = 0;
  switch (ChordFromKey(KeyCode(e), e.key(), e.modifiers(), altGr, &chord)) {
    case ChordResult::Waiting: return;
    case ChordResult::Cancel:  // leave it as it was
      g_ui->taken = e.nativeScanCode();
      return EndCapture();
    case ChordResult::SuperKey:
      g_ui->hint = Tr(L"Freelight cannot send the Super key. Use Ctrl, Alt or Shift.",
                      L"Die Super-Taste kann Freelight nicht senden. Nimm Strg, Alt oder Umschalt.");
      return Refresh();
    case ChordResult::Unknown:
      g_ui->hint = Tr(L"Freelight cannot send this key. Try another one.", L"Diese Taste kann Freelight nicht senden. Nimm eine andere.");
      return Refresh();
    case ChordResult::Ok: break;
  }
  g_ui->taken = e.nativeScanCode();
  const Gesture g = Gesture(g_ui->capture);
  const bool there = g_ui->host->RemoteConnected(g_ui->captureModel);
  g_ui->capture = -1;
  g_ui->hint.clear();
  if (!there) return Refresh();
  KeyPrefs& k = g_ui->host->Prefs().keys[g_ui->captureModel];
  k.act[g] = KeyAction::Custom;
  k.chord[g] = chord;
  Changed();
}

// What a press does: a list of all actions.
void ActionRow(Page& p, const std::wstring& label, Gesture g, bool enabled) {
  const Model model = g_ui->model;
  KeyPrefs* k = &g_ui->host->Prefs().keys[model];
  const std::wstring name = L"act." + std::to_wstring(g);
  const auto now = [model, g] { return DemoOfAction(model, g, ActionSet(model, g)); };
  if (g_ui->capture == g) {
    p.Note(L"recorder");
    Recorder* r = p.dry ? nullptr : new Recorder;
    if (r) {
      r->setFixedWidth(Px(kPopUp));
      r->pressed = [](const QKeyEvent& e, bool altGr) {
        if (g_ui) OnChordKey(e, altGr);
      };
      r->left = [g] {
        if (!g_ui) return;
        Later([g] {
          if (g_ui->capture == g && !dynamic_cast<Recorder*>(g_ui->window->focusWidget())) EndCapture();
        });
      };
    }
    p.Demo(p.Row(label, g_ui->hint.empty() ? Tr(L"Esc: leave it as it was", L"Esc: so lassen, wie es war") : g_ui->hint, r, name + L".key"), now);
    if (r) r->setAccessibleName(Qs(label + L": ") + r->text());
    return;
  }
  p.Note(enabled ? L"on" : L"off");
  if (k->act[g] == KeyAction::Custom) p.Note(LinuxChordName(k->chord[g]));
  if (p.dry) return (void)p.Row(label, L"", nullptr, L"");
  auto* c = new Menu;
  const std::vector<KeyAction> actions = ActionChoices(g, k->act[g]);
  for (size_t i = 0; i < actions.size(); ++i) {
    if (i > 0 && ActionGroup(actions[i]) != ActionGroup(actions[i - 1])) c->insertSeparator(c->count());
    // The chosen key itself, and below it the way to another one.
    if (actions[i] == KeyAction::Custom && k->act[g] == KeyAction::Custom) c->addItem(Qs(LinuxChordName(k->chord[g])), int(KeyAction::Count));
    c->addItem(Qs(ActionLabel(g, actions[i])), int(actions[i]));
  }
  c->setMaxVisibleItems(24);
  c->setFixedSize(std::max(Px(kPopUp), c->minimumSizeHint().width()), c->sizeHint().height());
  const auto [box, pic] = Page::WithPicture(c);
  box->setEnabled(enabled);
  const auto entry = [c, model, g](int i) { return DemoOfAction(model, g, c->itemData(i).toInt()); };
  c->picture = [c, entry](QPainter& to, const QRectF& r, int i) { DrawPicture(to, r, entry(i), g_ui->host->Prefs(), Tint(c)); };
  auto show = [c, pic = pic, now, model, g] {
    c->setCurrentIndex(c->findData(ActionSet(model, g)));
    if (!g_ui->menu) pic->Set(now());
    c->setAccessibleDescription(Qs(demo::Says(now(), g_ui->host->Prefs())));
  };
  const auto look = [pic = pic](const demo::What& w) {  // the open list is on it
    if (!g_ui) return;
    pic->Set(g_ui->menu = w);
    DemoTick();
  };
  c->open = [look, show, now](bool open) {
    Hold(open);
    if (open) return look(now());
    if (!g_ui) return;
    g_ui->menu = demo::What();
    show();
    DemoSoon();
  };
  QObject::connect(c, &QComboBox::highlighted, c, [c, look, entry](int i) {
    if (g_ui && g_ui->menu && c->itemData(i).isValid()) look(entry(i));
  });
  QObject::connect(c, &QComboBox::activated, c, [c, k, g, model, show](int at) {
    if (!g_ui) return;
    const int to = c->itemData(at).toInt();
    if (to == int(KeyAction::Count) || KeyAction(to) == k->act[g]) {
      if (to != int(KeyAction::Custom)) return;  // set already
    }
    if (to == int(KeyAction::Custom)) {
      show();
      return BeginCapture(model, g);
    }
    k->act[g] = KeyAction(to);
    Changed();
  });
  show();
  p.sync.push_back(show);
  p.Demo(p.Row(label, L"", box, L""), now);
  Page::Name(c, label, L"", name);
}

// ---------------------------------------------------------------- what does not work here
void NoteRow(Page& p, const Note& n, size_t number) {
  p.Note(n.text + n.commands + n.button);
  if (p.dry) return;
  const std::wstring id = std::to_wstring(number);
  auto* v = new QWidget;
  auto* row = new QHBoxLayout(v);
  row->setContentsMargins(Px(kPad), Px(11), Px(kPad), Px(11));
  row->setSpacing(Px(14));
  auto* text = new QHBoxLayout;
  text->setSpacing(Px(12));
  auto* sign = new SignView(Px(18));
  sign->setFixedHeight(std::max(Px(18), QFontMetrics(p.Body()).height()));  // beside the first line
  sign->Set(n.todo ? Sign::Warn : Sign::Info);
  text->addWidget(sign, 0, Qt::AlignTop);
  auto* column = new QVBoxLayout;
  column->setSpacing(Px(9));
  column->addWidget(Label(n.text, p.Body(), p.t.text));
  text->addLayout(column, 1);
  row->addLayout(text, 1);
  row->setAlignment(text, Qt::AlignVCenter);
  if (!n.commands.empty()) {
    std::wstring lines = n.commands;
    while (!lines.empty() && lines.back() == L'\n') lines.pop_back();
    // Too long for one line. After a | the shell reads on in the next one, so what is seen can be typed as well.
    for (size_t at = 0; (at = lines.find(L" | ", at)) != std::wstring::npos;) lines.replace(at, 3, L" |\n    "), at += 3;
    QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (QFontInfo(fixed).pixelSize() < 0.85 * QFontInfo(p.Body()).pixelSize()) fixed.setPixelSize(qRound(0.9 * QFontInfo(p.Body()).pixelSize()));
    QLabel* c = Label(lines, fixed, p.t.text);
    c->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    c->setAutoFillBackground(true);
    QPalette own = c->palette();
    own.setColor(QPalette::Window, p.t.back);
    c->setPalette(own);
    c->setMargin(Px(9));
    Page::Name(c, Tr(L"Commands for the terminal", L"Befehle für das Terminal"), L"", L"commands." + id);
    column->addWidget(c);
    QPushButton* copy = Page::Push(Tr(L"Copy the commands", L"Befehle kopieren"), nullptr);
    Page::Name(copy, Tr(L"Copy the commands", L"Befehle kopieren"), L"", L"copy." + id);
    Page::Act(copy, [copy, text = Qs(n.commands)] {
      QGuiApplication::clipboard()->setText(text);
      copy->setText(Tr("Copied", "Kopiert"));
      QTimer::singleShot(2000, copy, [copy] { copy->setText(copy->accessibleName()); });
    });
    column->addWidget(copy, 0, Qt::AlignLeft);
  }
  if (!n.button.empty() && n.press) {
    QPushButton* b = Page::Push(n.button, n.press);
    Page::Name(b, n.button, n.text, L"note." + id);
    row->addWidget(b, 0, Qt::AlignVCenter);
  }
  p.Add(v);
}

// all: on the page General. Elsewhere only what the user can do something about, as with the permissions on the Mac.
void GeneralNotes(Page& p, bool all) {
  std::vector<Note> notes = g_ui->host->Notes();
  std::vector<std::pair<size_t, const Note*>> shown;
  bool todo = false;
  for (size_t i = 0; i < notes.size(); ++i) {
    if (notes[i].about != Note::General || (!all && !notes[i].todo)) continue;
    shown.push_back({i, &notes[i]});
    todo |= notes[i].todo;
  }
  if (shown.empty()) return;
  p.Section(todo ? Tr(L"Something does not work yet", L"Etwas geht noch nicht") : Tr(L"On this desktop", L"Auf diesem Desktop"));
  p.Begin();
  for (const auto& n : shown) NoteRow(p, *n.second, n.first);
  p.End();
}
std::wstring NoteAbout(Note::About about) {
  for (const Note& n : g_ui->host->Notes())
    if (n.about == about) return n.text;
  return L"";
}

// ---------------------------------------------------------------- the pages
void ButtonsPage(Page& p, bool single) {
  Ui& u = *g_ui;
  QtUiHost* h = u.host;
  Settings& s = h->Prefs();
  const Model model = u.model;
  const bool one = model == SPOTLIGHT_1, there = h->RemoteConnected(model);
  KeyPrefs* keys = &s.keys[model];
  const wchar_t* press = Tr(L"Press", L"Kurz drücken");
  const wchar_t* twice = Tr(L"Double-press", L"Doppelt drücken");
  const wchar_t* hold = Tr(L"Hold", L"Halten");

  QVBoxLayout *left = nullptr, *whole = p.col;
  if (!p.dry) {
    auto* both = new QHBoxLayout;
    both->setSpacing(Px(kGap));
    whole->addLayout(both, 1);
    left = new QVBoxLayout;
    left->setSpacing(Px(10));
    both->addLayout(left);
    p.col = new QVBoxLayout;
    both->addLayout(p.col, 1);
  }

  // Left: the remote, live.
  if (Menu* c = single ? nullptr : p.List({L"Spotlight 1", L"Spotlight 2"}, [] { return g_ui->model == SPOTLIGHT_1 ? 0 : 1; }, [&s](int i) {
        s.model = g_ui->model = i == 0 ? SPOTLIGHT_1 : SPOTLIGHT_2;
        g_ui->told = demo::What();
        Changed();
      })) {
    Page::Name(c, Tr(L"Remote to set up", L"Spotlight, den du einstellst"), L"", L"model");
    left->addWidget(c);
  }
  p.Note(std::to_wstring(u.key));
  if (!p.dry) {
    auto* card = new Card;
    left->addWidget(card, 1);
    auto* in = new QVBoxLayout(card);
    in->setContentsMargins(0, 0, 0, Px(10));
    auto* r = new RemoteView(h, model, u.key);
    r->picked = [](int k) {
      if (!g_ui || g_ui->key == k) return;
      g_ui->key = k;
      g_ui->capture = -1;
      Refresh();
    };
    r->setObjectName("remote");
    r->setToolTip(Tr("Click a button to set it up", "Klick auf eine Taste, um sie einzustellen"));
    in->addWidget(r);
    in->addStretch(1);
    p.live.push_back([r] { r->Look(); });
    p.sync.push_back([r] { r->Look(); });
    p.remote = r;
    p.Demo(r, [r, model, keys] {
      switch (g_ui->mouse ? r->PartAt(r->mapFrom(g_ui->window, *g_ui->mouse)) : -1) {
        case 0: return DemoOfEffect(model, demo::kLight, keys->light);
        case 1: return DemoOfAction(model, G_BACK, ActionSet(model, G_BACK));
        case 2: return DemoOfAction(model, G_NEXT, ActionSet(model, G_NEXT));
        case 3: return DemoOfAction(model, G_ACTION, ActionSet(model, G_ACTION));
        default: return demo::What();
      }
    });
  }

  // Right: what the chosen button does.
  p.Begin(1);
  std::vector<std::wstring> which = {L"Highlight", Tr(L"Back & Next", L"Zurück & Weiter")};
  if (!one) which.push_back(L"Action");  // the Spotlight 1 has no such button
  Segments* key = p.Choose(which, Tr(L"Button to set up", L"Taste, die du einstellst"), true, [] { return g_ui->key; }, [](int i) {
    g_ui->key = i;
    g_ui->capture = -1;
    Refresh();
  });
  Page::Name(key, Tr(L"Button to set up", L"Taste, die du einstellst"), L"", L"key");
  p.Wide(key, 12, 12);
  auto tiles = [&](const wchar_t* label, const wchar_t* name, Effect* field, int press) {
    const auto now = [model, press, field] { return DemoOfEffect(model, press, *field); };
    p.Demo(p.Headline(label), now);
    p.Demo(p.Wide(p.Tiles(true, label, name, [field] { return *field; }, [field](Effect e) {
      *field = e;
      Changed();
    }, press), 6, 12), now);
  };
  if (u.key == 0) {
    tiles(one ? hold : Tr(L"Hold lightly", L"Leicht halten"), L"light", &keys->light, demo::kLight);
    if (!one) tiles(Tr(L"Press hard", L"Fest drücken"), L"second", &keys->second, demo::kHard);
    if (!one && (!there || h->HasPressure(model))) {
      Segments* c = p.Choose(PressureNames(), Tr(L"Force needed", L"Nötiger Druck"), false, [&s] { return Clamp(s.pressure, 0, 3); }, [&s](int i) {
        s.pressure = i;
        Changed();
      }, h->HasPressure(model));
      p.Demo(p.Row(Tr(L"Force needed", L"Nötiger Druck"), Tr(L"for a hard press", L"für festes Drücken"), c, L"pressure"),
             [model, keys] { return DemoOfEffect(model, demo::kHard, keys->second); });
    }
    ActionRow(p, press, G_TAP, there);
    ActionRow(p, twice, G_TAP2, there);
    p.Hint(HighlightNote(*keys, one));
  } else if (u.key == 1) {
    p.Headline(Tr(L"Back", L"Zurück"));
    ActionRow(p, press, G_BACK, there);
    ActionRow(p, twice, G_BACK2, there);
    ActionRow(p, hold, G_BACK_HOLD, there);
    p.Headline(Tr(L"Next", L"Weiter"));
    ActionRow(p, press, G_NEXT, there);
    ActionRow(p, twice, G_NEXT2, there);
    ActionRow(p, hold, G_NEXT_HOLD, there);
    p.Hint(PagingNote(*keys));
  } else {
    const bool has = h->HasActionButton(SPOTLIGHT_2);
    ActionRow(p, press, G_ACTION, has);
    ActionRow(p, twice, G_ACTION2, has);
    QLabel* laser = p.dry ? nullptr : Label(Tr(L"Real laser", L"Echter Laser"), p.Body(), p.t.soft);
    const demo::What real = DemoOfEffect(model, demo::kLaserHold, Effect::None);
    QWidget* box = nullptr;
    if (laser) {
      laser->setFixedWidth(Px(kPopUp));
      PictureView* pic;
      std::tie(box, pic) = Page::WithPicture(laser);
      pic->Set(real);
    }
    RowView* row = p.Row(hold, L"", box, L"");
    if (laser) {  // nothing to set, but the keyboard has to get to the demo
      laser->setFocusPolicy(Qt::TabFocus);
      Page::Name(laser, hold + (L": " + laser->text().toStdWString()), demo::Says(real, s), L"laser");
      row->rings = laser;
      QObject::connect(qApp, &QApplication::focusChanged, row, [row] { row->update(); });
    }
    p.Demo(row, [real] { return real; });
    p.Hint(Tr(L"The remote does the laser itself. Never point it at eyes.",
              L"Den Laser schaltet der Spotlight selbst. Nie auf Augen richten."));
  }
  p.End();
  p.col = whole;
}

void EffectsPage(Page& p, bool single) {
  Ui& u = *g_ui;
  Settings& s = u.host->Prefs();
  const Effect fx = u.fx;
  p.Begin();
  p.Wide(p.Tiles(false, L"", L"fx", [] { return g_ui->fx; }, [](Effect e) {
    g_ui->fx = e;
    Refresh();
  }), 12, 12);
  p.End();
  p.Section(std::wstring(EffectName(fx)) + L" · " + EffectUse(s, fx, single ? int(u.model) : -1));
  p.Begin();
  if (const ColorOption c = EffectColors(fx); c.field) p.Swatches(c, L"color");
  if (const ChoiceOption c = EffectForms(fx); c.field)
    p.Row(c.label, L"", p.Choose(c.names, c.label, false, [&s, f = c.field] { return s.*f; }, [&s, f = c.field](int v) {
      s.*f = v;
      Changed();
    }), L"form");
  if (HasRatio(s, fx)) p.Slide(FormRatio(fx), true, L"ratio");
  int i = 0;
  for (const SliderOption& o : EffectSliders(fx)) p.Slide(o, true, L"slider." + std::to_wstring(i++));
  for (const ToggleOption& o : EffectToggles(fx))
    if (o.field != &Settings::liveLens || !u.host->LensAlwaysLive()) p.Toggle(o, L"toggle");
  p.Hint(EffectNote(s, fx));
  // What this desktop cannot do. That nothing can be shown at all is on the page General.
  const std::wstring lens = fx == Effect::Magnifier ? NoteAbout(Note::Lens) : L"";
  if (!lens.empty()) NoteRow(p, {Note::Lens, lens, true}, 100);
  if (fx == Effect::Draw) p.Hint(NoteAbout(Note::Drawing));
  p.End();
  const bool can = u.host->CanTry(fx);
  p.Note(can ? L"on" : L"off");
  QPushButton* show = p.Button(Tr(L"Show on screen", L"Auf dem Bildschirm zeigen"), [fx] { g_ui->host->TryEffect(fx); });
  QPushButton* reset = p.Button(Tr(L"Reset", L"Zurücksetzen"), [&s, fx] {
    ResetEffect(s, fx);
    Changed();
  });
  const wchar_t* cannot = can ? L"" : Tr(L"This effect cannot be shown here.", L"Dieser Effekt lässt sich hier nicht zeigen.");
  p.Note(cannot);
  if (p.dry) return;
  const wchar_t* end = u.host->EscEnds() ? Tr(L"Press again, or Esc, to end it", L"Nochmal drücken oder Esc beendet es")
                                         : Tr(L"Press again to end it", L"Nochmal drücken beendet es");
  Page::Name(show, Tr(L"Show on screen", L"Auf dem Bildschirm zeigen"), can ? end : cannot, L"try");
  show->setToolTip(show->accessibleDescription());
  show->setEnabled(can);
  Page::Name(reset, Tr(L"Reset", L"Zurücksetzen"), EffectName(fx), L"reseteffect");
  auto* row = new QHBoxLayout;
  row->setSpacing(Px(10));
  row->addWidget(show);
  row->addWidget(reset);
  row->addWidget(Label(cannot, Small(u.window), p.t.soft), 1);
  p.col->addLayout(row);
}

void PointerPage(Page& p) {
  QtUiHost* h = g_ui->host;
  p.Section(Tr(L"Movement", L"Bewegung"));
  p.Begin();
  const bool any = h->RemoteConnected(SPOTLIGHT_1) || h->RemoteConnected(SPOTLIGHT_2);
  if (!any || h->HasPointerSpeed()) p.Slide(SpeedSlider(), h->HasPointerSpeed(), L"speed");
  Settings& s = h->Prefs();
  p.Row(SteadyName(), SteadySub(), p.Choose(SteadyNames(), SteadyName(), false, [&s] { return s.steady; }, [&s](int v) {
    s.steady = v;
    Changed();
  }), L"steady");
  int i = 0;
  for (const ToggleOption& o : MovementToggles()) p.Toggle(o, L"movement." + std::to_wstring(i++));
  p.End();
  p.Section(Tr(L"While an effect is on", L"Während ein Effekt läuft"));
  p.Begin();
  i = 0;
  for (const ToggleOption& o : RunningToggles()) p.Toggle(o, L"running." + std::to_wstring(i++));
  p.End();
}

void TalkPage(Page& p) {
  QtUiHost* h = g_ui->host;
  Settings& s = h->Prefs();
  p.Section(Tr(L"Timer", L"Timer"));
  p.Begin();
  // Where nobody can tell whether a presentation is running, the first Next does not start it.
  const std::wstring byHand = NoteAbout(Note::Timer);
  ToggleOption first = TimerToggle();
  if (!byHand.empty()) first.sub = byHand.c_str();
  p.Toggle(first, L"timerOn", byHand.empty());
  int i = 0;
  for (const SliderOption& o : TimerSliders()) p.Slide(o, true, L"timer." + std::to_wstring(i++));
  QPushButton* start = p.Button(h->TimerRunning() ? Tr(L"Stop", L"Stoppen") : Tr(L"Start now", L"Jetzt starten"), [] {
    g_ui->host->ToggleTimer();
    if (g_ui) Refresh();
  });
  const auto line = [h, waits = byHand.empty()] { return waits || h->TimerRunning() ? h->TimerLine() : Tr(L"Not running", L"Läuft gerade nicht"); };
  QLabel* now = nullptr;
  p.Row(Tr(L"Vibrates twice as a reminder, four times at the end", L"Vibriert zweimal zur Erinnerung, viermal am Ende"), line(), start, L"timer", &now);
  if (now) {
    now->setFont(Digits(now->font()));
    start->setAccessibleName(Qs(Tr(L"Timer", L"Timer")) + ": " + start->text());
    auto show = [now, line, start] {
      const QString t = Qs(line());
      if (now->text() == t) return;
      now->setText(t);
      start->setAccessibleDescription(t);
    };
    p.live.push_back(show);
    p.sync.push_back(show);
  }
  p.Row(Tr(L"Show on your own screen", L"Auf deinem Bildschirm zeigen"),
        Tr(L"With two screens, never to the audience", L"Bei zwei Bildschirmen, nie auf der Leinwand"),
        p.Choose(OwnScreenNames(), Tr(L"Show on your own screen", L"Auf deinem Bildschirm zeigen"), false, [&s] { return s.ownScreen; }, [&s](int v) {
          s.ownScreen = v;
          Changed();
        }), L"ownScreen");
  p.End();

  p.Section(Tr(L"Take a breath", L"Durchatmen"));
  p.Begin();
  QPushButton* go = p.Button(h->BreathMs() >= 0 ? Tr(L"Stop", L"Stoppen") : Tr(L"Start", L"Starten"), [] {
    g_ui->host->ToggleBreath();
    if (g_ui) Refresh();
  });
  if (p.dry) return;
  auto* box = new QWidget;
  auto* row = new QHBoxLayout(box);
  row->setContentsMargins(0, 0, 0, 0);
  row->setSpacing(Px(18));
  auto* b = new BreathView;
  auto* texts = new QVBoxLayout;
  texts->setSpacing(Px(3));
  QLabel* what = Label(L"", p.Body(), p.t.text);
  texts->addStretch(1);
  texts->addWidget(what);
  texts->addWidget(Label(Tr(L"In, a little more, then out slowly. Four times, guided by vibration.", L"Einatmen, noch etwas mehr, lang ausatmen. Viermal, mit Vibration."),
                         Small(g_ui->window), p.t.soft));
  texts->addStretch(1);
  row->addWidget(b);
  row->addLayout(texts, 1);
  row->addWidget(go, 0, Qt::AlignVCenter);
  Page::Name(go, Tr(L"Take a breath", L"Durchatmen"), L"", L"breath");
  go->setAccessibleName(go->accessibleName() + ": " + go->text());
  p.Wide(box, 14, 14);
  auto breathe = [b, what, h, strong = Strong(g_ui->window), body = p.Body()] {
    const double ms = h->BreathMs();
    const Breath::Phase at = Breath::At(ms).phase;
    b->Set(ms);
    const QString text = at == Breath::Ready  ? Tr("Get ready…", "Gleich geht es los …")
                         : at == Breath::In   ? Tr("Breathe in", "Einatmen")
                         : at == Breath::More ? Tr("A little more", "Noch etwas mehr")
                         : at == Breath::Out  ? Tr("Breathe out", "Ausatmen")
                                              : Tr("Calm down before the talk", "Vor dem Vortrag zur Ruhe kommen");
    if (what->text() == text) return;
    what->setText(text);
    what->setFont(ms >= 0 ? strong : body);
  };
  breathe();
  p.live.push_back(breathe);
  p.sync.push_back(breathe);
  p.End();
}

// Our own sign: without the icons of a desktop Qt has a very coarse one.
QPixmap WarnSign() {
  const int size = Px(40);
  QPixmap sign(QSize(size, size) * g_ui->window->devicePixelRatioF());
  sign.setDevicePixelRatio(g_ui->window->devicePixelRatioF());
  sign.fill(Qt::transparent);
  QPainter p(&sign);
  p.setRenderHint(QPainter::Antialiasing);
  DrawSign(p, QRectF(0, 0, size, size), Sign::Warn, Tint(g_ui->window));
  return sign;
}

void AskForReset() {
  auto* a = new QMessageBox(QMessageBox::NoIcon, g_ui->window->windowTitle(), Tr("Go back to the factory settings?", "Auf Werkseinstellungen zurücksetzen?"),
                            QMessageBox::NoButton, g_ui->window);
  a->setInformativeText(Tr("Your buttons, effects, colours, timer and vibration are lost. This cannot be undone.",
                           "Deine Tasten, Effekte, Farben, der Timer und die Vibration gehen verloren. Das lässt sich nicht rückgängig machen."));
  a->setAttribute(Qt::WA_DeleteOnClose);
  a->setIconPixmap(WarnSign());
  QPushButton* reset = a->addButton(Tr("Reset", "Zurücksetzen"), QMessageBox::DestructiveRole);
  QPushButton* cancel = a->addButton(Tr("Cancel", "Abbrechen"), QMessageBox::RejectRole);
  reset->setObjectName("reset.yes");
  for (QPushButton* b : {reset, cancel}) b->setMinimumWidth(std::max(Px(80), b->sizeHint().width() + Px(12)));
  reset->setAutoDefault(false);  // Return must not do it
  a->setDefaultButton(cancel);
  a->setEscapeButton(cancel);
  QObject::connect(a, &QMessageBox::buttonClicked, a, [reset](QAbstractButton* b) {
    if (!g_ui || b != reset) return;
    g_ui->host->ResetSettings();
    if (g_ui) Refresh();
  });
  a->open();  // the app goes on: the remote keeps working
}

void Say(const FileMessage& m) {
  auto* a = new QMessageBox(QMessageBox::NoIcon, g_ui->window->windowTitle(), Qs(m.title), QMessageBox::NoButton, g_ui->window);
  a->setInformativeText(Qs(m.text));
  a->setAttribute(Qt::WA_DeleteOnClose);
  if (!m.good) a->setIconPixmap(WarnSign());
  QPushButton* ok = a->addButton("OK", QMessageBox::AcceptRole);
  ok->setMinimumWidth(std::max(Px(80), ok->sizeHint().width() + Px(12)));
  a->open();
}

void SaveOrLoad(bool save) {
  auto* d = new QFileDialog(g_ui->window, Qs(save ? FileSaveTitle() : FileLoadTitle()), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                            Qs(FileKind()) + " (*.ini);;" + Tr("All files", "Alle Dateien") + " (*)");
  d->setAttribute(Qt::WA_DeleteOnClose);
  d->setAcceptMode(save ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
  d->setFileMode(save ? QFileDialog::AnyFile : QFileDialog::ExistingFile);
  d->setDefaultSuffix("ini");
  if (save) d->selectFile(Qs(FileProposal()));
  QObject::connect(d, &QFileDialog::fileSelected, d, [save](const QString& file) {
    if (!g_ui || file.isEmpty()) return;
    Settings s = g_ui->host->Prefs();
    if (save) {
      if (!s.Export(file.toStdWString())) Say(FileNotSaved());
      return;
    }
    const bool ok = s.Import(file.toStdWString());
    if (ok) g_ui->host->ReplaceSettings(s);
    if (!g_ui) return;
    Refresh();
    Say(ok ? FileLoaded() : FileNotLoaded());
  });
  d->open();  // the app goes on here, too
}

void GeneralPage(Page& p, bool single) {
  QtUiHost* h = g_ui->host;
  Settings& s = h->Prefs();
  const bool one = g_ui->model == SPOTLIGHT_1;
  p.Section(Tr(L"Vibration in the remote", L"Vibration im Spotlight"));
  p.Begin();
  p.Row(Tr(L"Vibrate", L"Vibrieren"), L"", p.Choose(VibrateNames(), Tr(L"Vibrate", L"Vibrieren"), false, [&s] { return int(s.haptics); }, [&s](int i) {
    s.haptics = HapticMode(i);
    Changed();
  }), L"haptics");
  if (!single || one) p.Slide(StrengthSlider(), true, L"strength", single ? L"" : Tr(L"Spotlight 1 only", L"Nur Spotlight 1"));
  if (!single || !one)
    p.Row(Tr(L"Strength", L"Stärke"), StepSub(single), p.Choose(StepNames(), Tr(L"Strength", L"Stärke"), false, [&s] { return s.hapticStep; }, [&s](int i) {
      s.hapticStep = i;
      Changed();
    }), L"step");
  p.Slide({Tr(L"Alarm at a time of day", L"Alarm zu einer Uhrzeit"), 0, kAlarmSteps, &Settings::alarmAt, AlarmText, Effect::None, 1}, true, L"alarm",
          Tr(L"Vibrates four times, once", L"Vibriert viermal, danach wieder aus"), [&s] { return AlarmStep(s.alarmAt); },
          [&s](int v) { s.alarmAt = AlarmFromStep(v); });
  p.Toggle(BatteryToggle(), L"battery");
  p.End();

  p.Section(L"Freelight");
  p.Begin();
  p.Toggle(PauseToggle(), L"paused");
  p.Toggle(Tr(L"Start at login", L"Beim Anmelden starten"), Tr(L"Runs quietly in the background", L"Läuft unauffällig im Hintergrund"), L"autostart",
           [h] { return h->Autostart(); }, [h](bool on) {
             h->SetAutostartPref(on);
             if (g_ui) Refresh();
           });
  QPushButton *save = p.Button(FileSave(), [] { SaveOrLoad(true); }), *load = p.Button(FileLoad(), [] { SaveOrLoad(false); });
  QWidget* both = nullptr;
  if (!p.dry) {
    both = new QWidget;
    auto* row = new QHBoxLayout(both);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(Px(10));
    row->addWidget(save);
    row->addWidget(load);
  }
  p.Row(FileName(), FileSub(), both, L"");
  if (!p.dry) {
    Page::Name(save, FileSaveTitle(), L"", L"savefile");
    Page::Name(load, FileLoadTitle(), FileSub(), L"loadfile");
  }
  QPushButton* reset = p.Button(Tr(L"Reset…", L"Zurücksetzen …"), AskForReset);
  p.Row(Tr(L"Factory settings", L"Werkseinstellungen"),
        Tr(L"Puts buttons, effects and everything else back", L"Setzt Tasten, Effekte und alles andere zurück"), reset, L"reset");
  if (!h->HasTray())
    p.Row(Tr(L"Quit Freelight", L"Freelight beenden"),
          Tr(L"There is no icon in the panel here. To open this window, start Freelight again.",
             L"Hier gibt es kein Symbol in der Leiste. Dieses Fenster öffnest du, indem du Freelight noch einmal startest."),
          p.Button(Tr(L"Quit", L"Beenden"), [] { g_ui->host->Quit(); }), L"quit");
  p.End();
}

void HelpPage(Page& p) {
  const bool one = g_ui->model == SPOTLIGHT_1;
  p.Section(one ? Tr(L"With the Spotlight 1", L"Mit dem Spotlight 1") : Tr(L"With the Spotlight 2", L"Mit dem Spotlight 2"));
  p.Begin();
  for (const auto& line : ButtonList(g_ui->host->Prefs().keys[g_ui->model], one, LinuxActionText, g_ui->host->EscEnds())) p.Info(line.first, line.second, 250);
  p.End();
  p.Section(Tr(L"About Freelight", L"Über Freelight"));
  p.Begin();
  p.Info(Tr(L"Author", L"Autor"), L"Feierabend Software (naturian)", 250);
  // before: what stands in front of the address.
  const auto link = [&p](const std::wstring& label, const std::wstring& before, const QString& address, const char* name) {
    QLabel* l = p.Info(label, before + address.toStdWString(), 250);
    if (!l) return;
    l->setTextFormat(Qt::RichText);
    l->setText(Qs(before).toHtmlEscaped() + "<a href=\"https://" + address + "\">" + address + "</a>");
    l->setAccessibleName(Qs(before) + address);
    l->setObjectName(name);
    l->setTextInteractionFlags(Qt::TextBrowserInteraction);
    l->setOpenExternalLinks(true);
  };
  link(Tr(L"Project", L"Projekt"), L"", "github.com/naturian/freelight", "project");
  link(Tr(L"Based on", L"Baut auf"), Tr(L"Limelight by raganapa, ", L"Limelight von raganapa, "), "github.com/raganapa/limelight", "limelight");
  p.End();
}

Page BuildPage(bool dry) {
  Ui& u = *g_ui;
  Page p(dry);
  // Only one remote is there: show that one. The list is for both, or none yet.
  const bool has1 = u.host->RemoteConnected(SPOTLIGHT_1), has2 = u.host->RemoteConnected(SPOTLIGHT_2);
  const bool single = has1 != has2;
  if (single) u.model = has1 ? SPOTLIGHT_1 : SPOTLIGHT_2;
  if (u.model == SPOTLIGHT_1 && u.key == 2) u.key = 0;              // it has no action button
  if (u.capture >= 0 && u.captureModel != u.model) u.capture = -1;  // that remote has gone
  p.shape = std::to_wstring(u.pane) + L" " + std::to_wstring(u.model) + L" " + std::to_wstring(int(u.fx)) + L"\n";
  GeneralNotes(p, u.pane == PANE_GENERAL);
  switch (u.pane) {
    case PANE_BUTTONS: ButtonsPage(p, single); break;
    case PANE_EFFECTS: EffectsPage(p, single); break;
    case PANE_POINTER: PointerPage(p); break;
    case PANE_TALK: TalkPage(p); break;
    case PANE_GENERAL: GeneralPage(p, single); break;
    default: HelpPage(p); break;
  }
  if (!dry && u.pane != PANE_BUTTONS) p.col->addStretch(1);
  return p;
}

// ---------------------------------------------------------------- the window
void ShowStatus() {
  Ui& u = *g_ui;
  const int level = u.host->StatusLevel();
  u.dot->Set(level == 1 ? Sign::Good : level == 2 ? Sign::Warn : Sign::Search);
  const QString t = Qs(u.host->StatusLine());
  if (u.status->text() == t) return;
  u.status->setText(t);
  u.status->setToolTip(t);
}

void Take(Page& p) {
  Ui& u = *g_ui;
  QWidget* first = u.window->focusWidget();
  QString focus = first && u.page && u.page->isAncestorOf(first) ? first->objectName() : QString();
  if (focus.isEmpty() && first)  // a part of a choice
    if (auto* s = dynamic_cast<Segments*>(first->parentWidget())) focus = s->objectName();
  const int at = u.scroll->verticalScrollBar()->value();
  const bool same = p.shape.substr(0, p.shape.find(L' ')) == u.shape.substr(0, u.shape.find(L' '));
  if (QWidget* old = u.scroll->takeWidget()) old->hide(), old->deleteLater();  // later: a widget in it may be in the middle of telling us about a click
  u.page = p.view_;
  u.sync = std::move(p.sync);
  u.live = std::move(p.live);
  u.remote = p.remote;
  u.spots = std::move(p.spots);
  u.shape = std::move(p.shape);
  u.scroll->setWidget(u.page);
  u.page->show();
  if (same) u.page->layout()->activate(), u.scroll->verticalScrollBar()->setValue(at);
  if (u.capture >= 0) focus = "act." + QString::number(u.capture) + ".key";
  else if (focus.endsWith(".key")) focus.chop(4);  // back to its list
  if (QWidget* v = focus.isEmpty() ? nullptr : u.page->findChild<QWidget*>(focus)) {
    if (auto* s = dynamic_cast<Segments*>(v)) v = s->At(std::max(0, s->Chosen()));
    v->setFocus(Qt::OtherFocusReason);
  }
  DemoTick();
  DemoSoon();  // not everything may be in its place yet
}

void Refresh() {
  Ui& u = *g_ui;
  if (u.applying) return;
  ShowStatus();
  if (u.busy > 0) {
    u.stale = true;
  } else {
    u.stale = false;
    if (BuildPage(true).shape != u.shape) {
      Page p = BuildPage(false);
      return Take(p);
    }
  }
  for (const auto& f : u.sync) f();
  DemoTick();
}

void ShowPane(int pane) {
  Ui& u = *g_ui;
  u.pane = (pane + PANE_COUNT) % PANE_COUNT;
  u.capture = -1;
  u.busy = 0;
  NoDemo();
  EndPreview();
  u.tabs[size_t(u.pane)]->setChecked(true);
  Settings& s = u.host->Prefs();
  if (s.pane != u.pane) {
    s.pane = u.pane;
    Changed();
  } else {
    Refresh();
  }
}

// What a press on the remote types is meant for the slides, not for this window: neither what we send for it, which may be Esc or
// Ctrl+Q, nor the remote's own keys. Wayland and X11 do not tell from which keyboard a key comes, but we know when we send one,
// and what is pressed on the remote, and a moment longer.
bool FromRemote(const QKeyEvent& e) {
  if (g_ui->host->Typing()) return true;
  switch (e.key()) {
    case Qt::Key_Left: case Qt::Key_Right: case Qt::Key_PageUp: case Qt::Key_PageDown: break;
    default: return false;
  }
  const LPARAM now = g_ui->host->RemoteButtons(SPOTLIGHT_1) | g_ui->host->RemoteButtons(SPOTLIGHT_2);
  return now & (BTN_BACK | BTN_NEXT);
}
// The key that was just chosen as an own key, held on: it must not do anything else.
bool StillHeld(const QKeyEvent& e) {
  if (!g_ui->taken || e.nativeScanCode() != g_ui->taken) return false;
  if (e.isAutoRepeat()) return true;
  if (e.type() == QEvent::KeyPress) g_ui->taken = 0;
  return e.type() == QEvent::KeyRelease;
}

// So large that no page but the longest, Help, has to be scrolled, if the screen has room for it.
void FirstSize() {
  Ui& u = *g_ui;
  const int pane = u.pane, key = u.key;
  int w = Px(kWidth), h = 0;
  for (u.pane = 0; u.pane < PANE_HELP; ++u.pane)
    for (u.key = 0; u.key < (u.pane == PANE_BUTTONS ? 2 : 1); ++u.key) {
      Page p = BuildPage(false);
      p.view_->ensurePolished();
      // With room for the bar at the side, and for the choice of the remote once a second one comes.
      w = std::max(w, p.view_->minimumSizeHint().width() + u.window->style()->pixelMetric(QStyle::PM_ScrollBarExtent) + Px(20));
      h = std::max(h, p.view_->hasHeightForWidth() ? p.view_->heightForWidth(w) : p.view_->sizeHint().height());
      delete p.view_;
    }
  u.pane = pane;
  u.key = key;
  QSize want(w, h);
  want.rheight() += u.window->sizeHint().height() - u.scroll->sizeHint().height();
  if (const QScreen* s = u.window->screen()) want = want.boundedTo(s->availableSize() * 0.92);
  g_first = want;
  u.window->resize(g_size.isValid() ? g_size : want);
  u.window->setMinimumSize(QSize(Px(420), Px(320)).boundedTo(want));
}

void MakeWindow(QtUiHost* host) {
  FollowTheme();
  demo::KeyNames = LinuxChordName;
  g_ui = new Ui();
  Ui& u = *g_ui;
  u.host = host;
  u.pane = Clamp(host->Prefs().pane, 0, PANE_COUNT - 1);
  u.model = Model(Clamp(host->Prefs().model, 0, MODEL_COUNT - 1));  // the one shown last, unless only the other is there
  u.window = new Window;
  u.watch = new QTimer(u.window);
  QObject::connect(u.watch, &QTimer::timeout, u.window, [] {
    if (g_ui && !(QGuiApplication::mouseButtons() & Qt::LeftButton)) EndPreview();
  });
  u.beat = new QTimer(u.window);
  QObject::connect(u.beat, &QTimer::timeout, u.window, [] {
    if (g_ui) DemoTick();
  });

  auto* all = new QVBoxLayout(u.window);
  all->setContentsMargins(0, 0, 0, 0);
  all->setSpacing(0);
  auto* bar = new QWidget;
  auto* tabs = new QHBoxLayout(bar);
  tabs->setContentsMargins(Px(8), Px(8), Px(8), Px(8));
  tabs->setSpacing(Px(4));
  tabs->addStretch(1);
  for (int i = 0; i < PANE_COUNT; ++i) {
    auto* t = new PaneTab(i);
    t->setObjectName("pane." + QString::number(i));
    Page::Act(t, [i] {
      if (g_ui->pane != i) ShowPane(i);
    });
    tabs->addWidget(t);
    u.tabs.push_back(t);
  }
  tabs->addStretch(1);
  all->addWidget(bar);
  all->addWidget(new Line);

  u.scroll = new QScrollArea;
  u.scroll->setWidgetResizable(true);
  u.scroll->setFrameShape(QFrame::NoFrame);
  u.scroll->setFocusPolicy(Qt::NoFocus);
  QObject::connect(u.scroll->verticalScrollBar(), &QScrollBar::valueChanged, u.window, [] {
    if (g_ui) DemoSoon();
  });
  all->addWidget(u.scroll, 1);
  all->addWidget(new Line);

  const Tint t(u.window);
  auto* foot = new QHBoxLayout;
  foot->setContentsMargins(Px(kMargin), Px(8), Px(kMargin), Px(8));
  foot->setSpacing(Px(7));
  u.dot = new SignView(Px(16));
  u.status = new Elided;
  u.status->setObjectName("status");
  u.status->setTextFormat(Qt::PlainText);
  QLabel* saved = Label(std::wstring(Tr(L"Saved automatically", L"Wird sofort gespeichert")) + L" · " + Tr(L"Version ", L"Version ") + APP_VERSION,
                        Small(u.window), t.soft);
  saved->setObjectName("saved");
  saved->setWordWrap(false);
  foot->addWidget(u.dot);
  foot->addWidget(u.status, 1);
  foot->addSpacing(Px(10));
  foot->addWidget(saved);
  all->addLayout(foot);

  BuildPage(true);  // finds out which remote is shown
  if (const Effect light = host->Prefs().keys[u.model].light; light != Effect::None) u.fx = light;
  FirstSize();
  u.tabs[size_t(u.pane)]->setChecked(true);
  u.tabs[size_t(u.pane)]->setFocus();
  ShowStatus();
  Page p = BuildPage(false);
  Take(p);
}

Window::Window() {
  setWindowTitle(Tr("Freelight Settings", "Freelight – Einstellungen"));
  setAttribute(Qt::WA_DeleteOnClose);
  qApp->installEventFilter(this);
}

void Window::closeEvent(QCloseEvent* e) {
  e->accept();
  if (!g_ui || g_ui->window != this) return;
  if (size() != g_first && !isMaximized() && !isFullScreen()) g_size = size();
  EndPreview();
  // Without the window neither Esc nor its button could end the effect any more.
  if (!g_ui->host->EscEnds()) g_ui->host->Escape();
  qApp->removeEventFilter(this);
  delete std::exchange(g_ui, nullptr);  // the widgets go when they are no longer in the middle of something
}

void Window::changeEvent(QEvent* e) {
  QWidget::changeEvent(e);
  if (!g_ui || g_ui->window != this || !g_ui->page) return;
  switch (e->type()) {
    case QEvent::ActivationChange:  // another window has the keyboard: a key that is pressed there is not meant for us
      if (!isActiveWindow()) Later([] {
        if (!g_ui->window->isActiveWindow()) EndCapture();
      });
      break;
    case QEvent::PaletteChange:
    case QEvent::FontChange:
    case QEvent::StyleChange:
    case QEvent::ApplicationFontChange:
      // Colours and sizes are in every part of the window.
      Later([this] {
        if (g_ui->window != this || g_ui->shape.empty()) return;
        g_ui->shape.clear();
        if (QLabel* saved = findChild<QLabel*>("saved")) {
          saved->setFont(Small(this));
          QPalette p = palette();
          p.setColor(QPalette::WindowText, Tint(this).soft);
          saved->setPalette(p);
        }
        g_ui->dot->setFixedSize(Px(16), Px(16));
        for (PaneTab* t : g_ui->tabs) t->updateGeometry(), t->update();
        Refresh();
      });
      break;
    default: break;
  }
}

bool Window::eventFilter(QObject* o, QEvent* e) {
  if (!g_ui || g_ui->window != this) return false;
  const QEvent::Type t = e->type();
  switch (t) {
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
      if (o != windowHandle()) break;
      g_ui->mouse = static_cast<QMouseEvent*>(e)->position().toPoint();
      g_ui->keysLead = false;
      if (t == QEvent::MouseButtonPress && testAttribute(Qt::WA_KeyboardFocusChange)) {  // Qt leaves it on for good
        setAttribute(Qt::WA_KeyboardFocusChange, false);
        update();  // the ring goes
      }
      DemoSoon();
      break;
    case QEvent::Enter: case QEvent::Leave:
      if (o != windowHandle()) break;
      if (t == QEvent::Enter) g_ui->mouse = static_cast<QEnterEvent*>(e)->position().toPoint();
      else g_ui->mouse.reset();
      DemoSoon();
      break;
    case QEvent::FocusIn: case QEvent::FocusOut: case QEvent::WindowActivate: case QEvent::WindowDeactivate:
      DemoSoon();
      break;
    default: break;
  }
  if (t != QEvent::KeyPress && t != QEvent::KeyRelease && t != QEvent::ShortcutOverride) return false;
  QWidget* w = o->isWidgetType() ? static_cast<QWidget*>(o) : nullptr;
  const QWidget* top = w;  // also of an open list, and of the question before a reset
  while (top && top != this) top = top->parentWidget();
  if (!top) return false;
  const auto& k = *static_cast<QKeyEvent*>(e);
  if (FromRemote(k) || StillHeld(k)) return true;
  if (t != QEvent::KeyPress || g_ui->capture >= 0 || w->window() != this) return false;
  g_ui->keysLead = true;
  DemoSoon();
  // The next page. (Before anybody takes Tab for the next widget.)
  const bool ctrl = k.modifiers().testFlag(Qt::ControlModifier);
  const int by = ctrl && k.key() == Qt::Key_Tab ? 1 : ctrl && k.key() == Qt::Key_Backtab ? -1 : 0;
  const int page = ctrl && k.key() == Qt::Key_PageDown ? 1 : ctrl && k.key() == Qt::Key_PageUp ? -1 : by;
  if (page) ShowPane(g_ui->pane + page);
  return page != 0;
}

void Window::keyPressEvent(QKeyEvent* e) {
  if (!g_ui) return;
  const bool ctrl = e->modifiers() == Qt::ControlModifier;
  if (ctrl && e->key() == Qt::Key_W) {
    close();
  } else if (ctrl && e->key() == Qt::Key_Q) {
    g_ui->host->Quit();
  } else if (e->key() == Qt::Key_Escape) {  // ends an effect that was switched on here; the window stays
    g_ui->host->Escape();
  } else {
    QWidget::keyPressEvent(e);
  }
}

}  // namespace

// ---------------------------------------------------------------- outside
void ShowSettingsWindow(QtUiHost* host) {
  if (!g_ui) MakeWindow(host);
  else Refresh();
  QWidget* w = g_ui->window;
  if (w->isMinimized()) w->showNormal();
  w->show();
  w->raise();
  w->activateWindow();
}
void RefreshSettingsWindow() {
  if (g_ui) Refresh();
}
void RepaintSettingsWindow() {
  if (!g_ui) return;
  for (const auto& f : g_ui->live) f();
  DemoTick();
}
void SettingsWindowPressed(const demo::What& w) {
  if (!g_ui) return;
  Ui& u = *g_ui;
  if (!u.remote || w.model != u.model) {  // not on show, and not to turn up later either
    u.told = demo::What();
    return;
  }
  const double now = NowMs();
  u.told = u.demoNext = w;
  u.toldUntil = now + 3000;
  u.demoTold = true;
  u.still = Still();
  NewDemo(w, now);
  DemoTick();
}
void CloseSettingsWindow() {
  if (g_ui) g_ui->window->close();
}
bool SettingsWindowOpen() { return g_ui != nullptr; }
